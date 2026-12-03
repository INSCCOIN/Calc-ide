/* update.c - new firmware over Wi-Fi: `update`.
 *
 * {update_url}/latest.txt (made by tools/make_dist.sh) says which version
 * is newest and lists one file per build variant with its size and
 * SHA-256:
 *
 *   version 0.5
 *   file rp2350w calcide-0.5-rp2350w.bin 951296 9f86d0...
 *
 * `update` downloads the file for this variant to /bin/update/, checks the
 * size and SHA-256, then installs it:
 *   stand-alone (.uf2) builds: copied into flash, then CalcIDE restarts
 *     (hal_fw_install);
 *   SD boot launcher builds: the .bin replaces CalcIDE's .bin in the
 *     launcher's apps folder on the SD card.
 * `update file X.bin` installs a .bin from the SD card (any board).
 */
#include <stdint.h>
#include "netcmds.h"
#include "net.h"
#include "netcfg.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include "shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifndef CALCIDE_NO_TLS
#include "mbedtls/sha256.h"
#endif

#define UPD_DIR "/bin/update"

/* 1 if a is newer than b ("0.10" > "0.9" > "0.35"? numbers compare per part) */
int version_newer(const char *a, const char *b)
{
    while (*a || *b) {
        long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
        if (x != y) return x > y;
        if (*a == '.') a++;
        if (*b == '.') b++;
        if (!*a && !*b) break;
        if ((*a && !(*a >= '0' && *a <= '9')) || (*b && !(*b >= '0' && *b <= '9'))) return strcmp(a, b) > 0;
    }
    return 0;
}

static int ask_yes(const char *q)
{
    int k;
    con_printf("%s (y/n) ", q);
    con_flush();
    k = con_getkey();
    con_printf("%c\n", k >= 32 && k < 127 ? k : ' ');
    return k == 'y' || k == 'Y';
}

typedef struct { char version[16]; char name[96]; uint32_t size; char sha[65]; char notes[160]; } Latest;

static int read_latest(Latest *L, char *err, int errlen)
{
    char url[200], *txt, *line, *next;
    const char *var = hal_fw_variant();
    snprintf(url, sizeof url, "%s/latest.txt", g_net.update_url);
    if (!(txt = net_fetch_mem(url, 8192, 0, err, errlen))) return 0;
    memset(L, 0, sizeof *L);
    for (line = txt; line && *line; line = next) {
        char v[100], n[96], sha[65];
        unsigned long sz;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (sscanf(line, "version %15s", L->version) == 1) continue;
        if (!strncmp(line, "notes ", 6)) { snprintf(L->notes, sizeof L->notes, "%s", line + 6); continue; }
        if (sscanf(line, "file %99s %95s %lu %64s", v, n, &sz, sha) == 4 && !strcmp(v, var)) {
            snprintf(L->name, sizeof L->name, "%s", n);
            L->size = (uint32_t)sz;
            snprintf(L->sha, sizeof L->sha, "%s", sha);
        }
    }
    free(txt);
    if (!L->version[0]) { snprintf(err, (size_t)errlen, "%.100s is not an update list", url); return 0; }
    return 1;
}

static int check_file(const char *path, const Latest *L, char *err, int errlen)
{
    uint32_t sz = 0;
    if (!vfs_stat(path, 0, &sz) || sz != L->size) {
        snprintf(err, (size_t)errlen, "wrong size: %u bytes, expected %u", (unsigned)sz, (unsigned)L->size);
        return 0;
    }
#ifndef CALCIDE_NO_TLS
    {
        mbedtls_sha256_context c;
        unsigned char h[32], *buf = malloc(2048);
        char hex[65];
        vfile *f = vfs_open(path, "r");
        int n, i;
        if (!buf || !f) { free(buf); if (f) vfs_close(f); snprintf(err, (size_t)errlen, "cannot read %.100s", path); return 0; }
        mbedtls_sha256_init(&c);
        mbedtls_sha256_starts_ret(&c, 0);
        while ((n = vfs_read(f, buf, 2048)) > 0) mbedtls_sha256_update_ret(&c, buf, (size_t)n);
        mbedtls_sha256_finish_ret(&c, h);
        mbedtls_sha256_free(&c);
        vfs_close(f);
        free(buf);
        for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", h[i]);
        if (strcasecmp(hex, L->sha)) { snprintf(err, (size_t)errlen, "checksum does not match (download damaged?)"); return 0; }
    }
#endif
    return 1;
}

/* SD boot launcher: the apps folder that holds CalcIDE's .bin */
static int launcher_install(const char *path, const char *name)
{
    static const char *const dirs[] = {"/pico2-apps", "/pico1-apps", "/apps", "/"};
    char found[VFS_PATH] = "", dst[VFS_PATH];
    int i;
    for (i = 0; i < 4 && !found[0]; i++) {
        void *d = vfs_opendir(dirs[i]);
        vdirent e;
        if (!d) continue;
        while (vfs_readdir(d, &e) == 1)
            if (!e.isdir && !strncasecmp(e.name, "calcide", 7) && strlen(e.name) > 4 &&
                !strcasecmp(e.name + strlen(e.name) - 4, ".bin")) {
                snprintf(found, sizeof found, "%s/%s", strcmp(dirs[i], "/") ? dirs[i] : "", e.name);
                break;
            }
        vfs_closedir(d);
    }
    if (found[0]) {
        char dir[VFS_PATH];
        snprintf(dir, sizeof dir, "%s", found);
        *strrchr(dir, '/') = 0;
        snprintf(dst, sizeof dst, "%.*s/%.95s", (int)(sizeof dst) - 100, dir, name);
    } else {
        const char *dir = strncmp(hal_fw_variant(), "rp2040", 6) ? "/pico2-apps" : "/pico1-apps";
        vfs_mkdir(dir);
        snprintf(dst, sizeof dst, "%s/%s", dir, name);
    }
    if (strcmp(found, dst)) vfs_remove(dst);
    if (!vfs_copy(path, dst)) { con_printf("update: cannot write %s: %s\n", dst, vfs_error()); return 1; }
    if (found[0] && strcmp(found, dst)) vfs_remove(found);
    con_printf("Saved %s\n", dst);
    if (found[0] && strcmp(found, dst)) con_printf("(it replaces %s)\n", found);
    con_puts("Type 'exit' and pick it in the launcher menu.\n");
    return 0;
}

static int install(const char *path, int yes)
{
    char err[160];
    if (strstr(hal_fw_variant(), "-sdboot"))
        return launcher_install(path, vfs_basename(path));
    if (!yes && !ask_yes("Install it now? CalcIDE restarts when it is done.")) {
        con_printf("Not installed. Later: update file %s\n", path);
        return 0;
    }
    hal_fw_install(path, err, sizeof err);      /* returns only on failure */
    con_printf("update: %s\n", err);
    return 1;
}

int c_update(int argc, char **argv)
{
    char err[160], path[VFS_PATH];
    Latest L;
    int yes = 0, check = 0, i;
    const char *file = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-y")) yes = 1;
        else if (!strcmp(argv[i], "check")) check = 1;
        else if (!strcmp(argv[i], "file") && i + 1 < argc) file = argv[++i];
        else {
            con_puts("usage: update [check] [-y] | update file FIRMWARE.bin\n"
                     "  checks for new CalcIDE firmware, downloads and installs it\n");
            return 1;
        }
    }
    if (file) {
        if (!vfs_resolve(file, path) || !vfs_stat(path, 0, 0)) { con_printf("update: no such file: %s\n", file); return 1; }
        return install(path, yes);
    }
    if (!net_supported()) { con_printf("update: %s\n  (copy a .bin to the SD card and use: update file NAME.bin)\n", net_strerror(NET_ENOTSUP)); return 1; }
    con_printf("This is CalcIDE %s (%s). Checking %s...\n", CALCIDE_VERSION, hal_fw_variant(), g_net.update_url);
    con_flush();
    if (!read_latest(&L, err, sizeof err)) { con_printf("update: %s\n", err); return 1; }
    if (!version_newer(L.version, CALCIDE_VERSION)) {
        con_printf("You have the newest version (%s).\n", L.version);
        return 0;
    }
    con_printf("CalcIDE %s is available.\n", L.version);
    if (L.notes[0]) con_printf("  %s\n", L.notes);
    if (!L.name[0]) { con_printf("update: there is no %s build in the list\n", hal_fw_variant()); return 1; }
    if (check) return 0;
    if (!yes && !ask_yes("Download it?")) return 0;
    vfs_mkdir("/bin");
    vfs_mkdir(UPD_DIR);
    snprintf(path, sizeof path, UPD_DIR "/%s", L.name);
    {
        char url[300];
        snprintf(url, sizeof url, "%s/%s", g_net.update_url, L.name);
        con_printf("%s\n", url);
        if (net_fetch(url, path, 0, err, sizeof err)) { con_printf("update: %s\n", err); return 1; }
    }
    if (!check_file(path, &L, err, sizeof err)) { vfs_remove(path); con_printf("update: %s\n", err); return 1; }
    con_printf("Downloaded and checked %s.\n", path);
    return install(path, yes);
}

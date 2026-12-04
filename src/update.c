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
 *
 * Rollback: before installing, the running firmware is saved as
 * /bin/update/previous.bin. The new one then starts "on trial" (hal.h): if
 * it fails to reach the prompt three times (it hangs, crashes or the
 * watchdog restarts it), the fourth start puts previous.bin back.
 * `update rollback` does the same by hand. (SD boot launcher builds keep
 * the old .bin instead and have no automatic rollback.)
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

#define UPD_DIR  "/bin/update"
#define PREV_BIN UPD_DIR "/previous.bin"
#define PREV_TXT UPD_DIR "/previous.txt"
#define TRIES    3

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

typedef struct { char version[16]; char name[96]; uint32_t size; char sha[65]; char notes[160]; char *more; } Latest;
/* more: the "note" lines (0.66+), one per line, malloc'd; free_latest frees it */
static void free_latest(Latest *L) { free(L->more); L->more = 0; }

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
        if (!strncmp(line, "note ", 5) || !strcmp(line, "note")) {
            const char *t = line[4] ? line + 5 : "";
            size_t have = L->more ? strlen(L->more) : 0, add = strlen(t) + 2;
            char *m = (char *)realloc(L->more, have + add);
            if (m) { snprintf(m + have, add, "%s\n", t); L->more = m; }
            continue;
        }
        if (sscanf(line, "file %99s %95s %lu %64s", v, n, &sz, sha) == 4 && !strcmp(v, var)) {
            snprintf(L->name, sizeof L->name, "%s", n);
            L->size = (uint32_t)sz;
            snprintf(L->sha, sizeof L->sha, "%s", sha);
        }
    }
    free(txt);
    if (!L->version[0]) { free_latest(L); snprintf(err, (size_t)errlen, "%.100s is not an update list", url); return 0; }
    return 1;
}

/* the release notes, a screen at a time */
static void show_notes(const Latest *L)
{
    const char *p = L->more;
    int rows = 0;
    con_set_fg(14);
    con_printf("What's new in CalcIDE %s:\n", L->version);
    con_default_color();
    if (!p || !*p) { con_printf("  %s\n", L->notes[0] ? L->notes : "(no notes)"); return; }
    while (*p) {
        const char *e = strchr(p, '\n');
        int n = e ? (int)(e - p) : (int)strlen(p);
        con_printf("%.*s\n", n, p);
        p += n + (e ? 1 : 0);
        if (++rows >= con_rows() - 3 && *p) {
            int k;
            con_puts("-- more (any key, q stops) --");
            con_flush();
            k = con_getkey();
            con_puts("\r                             \r");
            if (k == 'q' || k == KEY_ESC) break;
            rows = 0;
        }
    }
}

/* version and board of a firmware file, from its CALCIDE-FW-ID tag
 * (images before 0.66 have none: 0) */
static int fw_file_id(const char *path, char *version, char *board)
{
    static const char tag[] = "CALCIDE-FW-ID:";
    vfile *f = vfs_open(path, "r");
    uint8_t *buf;
    int n, keep = 0, found = 0;
    version[0] = board[0] = 0;
    if (!f) return 0;
    if (!(buf = (uint8_t *)malloc(4096 + 64))) { vfs_close(f); return 0; }
    while (!found && (n = vfs_read(f, buf + keep, 4096)) > 0) {
        int i, tot = keep + n;
        for (i = 0; i + 14 + 40 <= tot || (i + 14 <= tot && n < 4096); i++) {
            if (buf[i] == 'C' && !memcmp(buf + i, tag, 14) && buf[i + 14] == 'v' && buf[i + 15] == '=') {
                char t[48];
                int j, m = tot - i - 16 < 47 ? tot - i - 16 : 47;
                for (j = 0; j < m && buf[i + 16 + j] >= 32 && buf[i + 16 + j] < 127; j++) t[j] = (char)buf[i + 16 + j];
                t[j] = 0;
                if (sscanf(t, "%15[^;];b=%31[^;]", version, board) >= 1) found = 1;
                break;
            }
        }
        keep = tot < 64 ? tot : 64;
        memmove(buf, buf + tot - keep, (size_t)keep);
    }
    vfs_close(f);
    free(buf);
    return found;
}

/* a board name without "-sdboot" */
static void base_board(const char *b, char *out)
{
    const char *d = strstr(b, "-sdboot");
    snprintf(out, 32, "%.*s", d ? (int)(d - b) : 31, b);
}

/* update file: say what the file is and ask before going back or sideways.
 * 1 = go ahead */
static int file_ok(const char *path, int yes, int older_ok)
{
    char v[16], b[32], mine[32], theirs[32];
    int known = fw_file_id(path, v, b);
    base_board(hal_fw_variant(), mine);
    if (!known) {
        con_puts("This firmware does not say its version (it is older than 0.66, or not CalcIDE).\n");
        if (older_ok) return 1;
        if (!ask_yes("It may be older than this one. Install it anyway?")) return 0;
        return 1;
    }
    base_board(b, theirs);
    con_printf("The file is CalcIDE %s for the %s. This is %s on the %s.\n", v, b, CALCIDE_VERSION, hal_fw_variant());
    if (strcmp(theirs, mine) && strcmp(mine, "pc")) {
        con_set_fg(12);
        con_printf("It is made for another board (%s, not %s).\n", theirs, mine);
        con_default_color();
        if (strncmp(theirs, mine, 6)) { con_puts("update: it cannot run on this chip; not installed\n"); return 0; }
        con_puts(strstr(mine, "w") ? "Without the W build, Wi-Fi does not work.\n" : "The W build needs a Pico 2 W.\n");
        if (!ask_yes("Install it anyway?")) return 0;
    }
    if (version_newer(CALCIDE_VERSION, v)) {
        con_set_fg(11);
        con_printf("%s is OLDER than this firmware (%s). Your files and settings stay,\n"
                   "but features added since %s are gone until you update again.\n", v, CALCIDE_VERSION, v);
        con_default_color();
        if (older_ok) return 1;
        return ask_yes("Go back to the older version?");      /* even with -y */
    }
    if (!version_newer(v, CALCIDE_VERSION)) {
        con_printf("That is the version you have.\n");
        return yes || ask_yes("Install it again?");
    }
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

/* SD boot launcher: the .bin of CalcIDE in its apps folder, or "" */
static void find_launcher_bin(char *found)
{
    static const char *const dirs[] = {"/pico2-apps", "/pico1-apps", "/apps", "/"};
    int i;
    found[0] = 0;
    for (i = 0; i < 4 && !found[0]; i++) {
        void *d = vfs_opendir(dirs[i]);
        vdirent e;
        if (!d) continue;
        while (vfs_readdir(d, &e) == 1)
            if (!e.isdir && !strncasecmp(e.name, "calcide", 7) && strlen(e.name) > 4 &&
                !strcasecmp(e.name + strlen(e.name) - 4, ".bin")) {
                snprintf(found, VFS_PATH, "%s/%s", strcmp(dirs[i], "/") ? dirs[i] : "", e.name);
                break;
            }
        vfs_closedir(d);
    }
}

static int launcher_install(const char *path, const char *name)
{
    char found[VFS_PATH], dst[VFS_PATH];
    find_launcher_bin(found);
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

static int sdboot(void) { return strstr(hal_fw_variant(), "-sdboot") != 0; }

/* the firmware running now, kept for `update rollback` */
static int save_previous(char *err, int errlen)
{
    char txt[200];
    int r;
    vfs_mkdirs(UPD_DIR);
    if (sdboot()) {
        char found[VFS_PATH];
        find_launcher_bin(found);
        if (!found[0]) { snprintf(err, (size_t)errlen, "no CalcIDE .bin in the launcher's folder"); return 1; }
        r = !vfs_copy(found, PREV_BIN);
        if (r) snprintf(err, (size_t)errlen, "cannot copy %.100s: %s", found, vfs_error());
        snprintf(txt, sizeof txt, "version %s\nvariant %s\nname %s\n", CALCIDE_VERSION, hal_fw_variant(), vfs_basename(found));
    } else {
        con_puts("keeping this firmware for rollback...");
        con_flush();
        r = hal_fw_save_current(PREV_BIN, err, errlen);
        con_puts(r ? "\n" : " done\n");
        snprintf(txt, sizeof txt, "version %s\nvariant %s\nname calcide-%s-%s.bin\n", CALCIDE_VERSION,
                 hal_fw_variant(), CALCIDE_VERSION, hal_fw_variant());
    }
    if (!r) vfs_save(PREV_TXT, txt, (int)strlen(txt));
    return r;
}

static void prev_info(char *version, char *name)
{
    char *t = vfs_load(PREV_TXT, 0, 0), *p;
    strcpy(version, "?");
    name[0] = 0;
    if (!t) return;
    if ((p = strstr(t, "version "))) sscanf(p + 8, "%15s", version);
    if ((p = strstr(t, "name "))) sscanf(p + 5, "%95s", name);
    free(t);
}

static int install(const char *path, int yes)
{
    char err[160];
    if (!yes && !ask_yes(sdboot() ? "Install it now?" : "Install it now? CalcIDE restarts when it is done.")) {
        con_printf("Not installed. Later: update file %s\n", path);
        return 0;
    }
    if (save_previous(err, sizeof err)) {
        con_printf("update: no rollback copy: %s\n", err);
        if (!yes && !ask_yes("Install anyway, without a way back?")) return 1;
    }
    if (sdboot()) return launcher_install(path, vfs_basename(path));
    hal_trial_arm();                            /* the new one starts on trial */
    hal_fw_install(path, err, sizeof err);      /* returns only on failure */
    hal_trial_end();
    con_printf("update: %s\n", err);
    return 1;
}

/* update rollback: the saved firmware back (and this one saved instead) */
static int rollback(int yes)
{
    char err[160], version[16], name[96], tmp[] = UPD_DIR "/rollback.bin";
    if (!vfs_stat(PREV_BIN, 0, 0)) {
        con_puts("update: there is no earlier firmware to go back to\n"
                 "  (it is kept in " PREV_BIN " when update installs a new one)\n");
        return 1;
    }
    prev_info(version, name);
    con_printf("Go back from CalcIDE %s to %s?\n", CALCIDE_VERSION, version);
    if (!yes && !ask_yes("Roll back now?")) return 0;
    vfs_remove(tmp);
    if (!vfs_rename(PREV_BIN, tmp)) { con_printf("update: %s\n", vfs_error()); return 1; }
    if (save_previous(err, sizeof err)) con_printf("update: (this version is not kept: %s)\n", err);
    if (sdboot()) {
        int r = launcher_install(tmp, name[0] ? name : "calcide-previous.bin");
        vfs_remove(tmp);
        return r;
    }
    hal_trial_end();                            /* an older firmware knows no trials */
    hal_fw_install(tmp, err, sizeof err);
    con_printf("update: %s\n", err);
    vfs_rename(tmp, PREV_BIN);
    return 1;
}

/* boot_update: a short check at power-on; it never installs anything */
void update_boot_notice(void)
{
    char err[160];
    Latest L;
    if (!read_latest(&L, err, sizeof err)) return;
    free_latest(&L);
    if (!version_newer(L.version, CALCIDE_VERSION) || !L.name[0]) return;
    con_set_fg(11);
    con_printf("CalcIDE %s is available. Type 'update' to install it.\n", L.version);
    con_default_color();
}

/* at boot, before anything that could hang: count a trial start, and
 * roll back after TRIES failed ones */
static int trial_boots;

void update_boot_check(void)
{
    char err[160], version[16], name[96];
    trial_boots = hal_trial_boot();
    if (!trial_boots) return;
    if (trial_boots <= TRIES) {
        con_set_fg(11);
        con_printf("New firmware: start %d of %d on trial\n", trial_boots, TRIES);
        con_default_color();
        con_flush();
#ifndef PICO_BUILD
        if (getenv("CALCIDE_FAIL_BOOT")) { con_flush(); exit(3); }   /* tests: a firmware that never starts */
#endif
        return;
    }
    hal_trial_end();
    con_set_fg(9);
    con_printf("The new firmware did not start %d times.\n", TRIES);
    con_default_color();
    if (!vfs_mounted() || !vfs_stat(PREV_BIN, 0, 0)) {
        con_puts("There is no saved firmware to go back to (" PREV_BIN ").\n");
        trial_boots = 0;
        return;
    }
    prev_info(version, name);
    con_printf("Going back to CalcIDE %s...\n", version);
    con_flush();
    hal_sleep_ms(1500);
    hal_fw_install(PREV_BIN, err, sizeof err);  /* returns only on failure */
    con_printf("rollback failed: %s\n", err);
    trial_boots = 0;
}

/* the prompt is near: the new firmware works */
void update_boot_ok(void)
{
    if (!trial_boots) return;
    hal_trial_end();
    trial_boots = 0;
    con_set_fg(10);
    con_puts("New firmware started fine. (update rollback goes back)\n\n");
    con_default_color();
}

int c_update(int argc, char **argv)
{
    char err[160], path[VFS_PATH];
    Latest L;
    int yes = 0, check = 0, back = 0, notes = 0, older = 0, i;
    const char *file = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-y")) yes = 1;
        else if (!strcmp(argv[i], "check")) check = 1;
        else if (!strcmp(argv[i], "notes")) notes = 1;
        else if (!strcmp(argv[i], "--older")) older = 1;
        else if (!strcmp(argv[i], "file") && i + 1 < argc) file = argv[++i];
        else if (!strcmp(argv[i], "rollback") || !strcmp(argv[i], "--rollback")) back = 1;
        else {
            con_puts("usage: update [check|notes] [-y] | update file FIRMWARE.bin [--older] | update rollback\n"
                     "  checks for new CalcIDE firmware, shows what is new, downloads and installs it;\n"
                     "  file installs a .bin from the SD card (an older one only after asking);\n"
                     "  rollback goes back to the firmware before the last update\n");
            return 1;
        }
    }
    if (back) {
        if (!vfs_mounted()) { con_puts("update: no SD card\n"); return 1; }
        return rollback(yes);
    }
    if (file) {
        if (!vfs_resolve(file, path) || !vfs_stat(path, 0, 0)) { con_printf("update: no such file: %s\n", file); return 1; }
        if (!file_ok(path, yes, older)) { con_puts("Not installed.\n"); return 0; }
        return install(path, yes);
    }
    if (!net_supported()) { con_printf("update: %s\n  (copy a .bin to the SD card and use: update file NAME.bin)\n", net_strerror(NET_ENOTSUP)); return 1; }
    con_printf("This is CalcIDE %s (%s). Checking %s...\n", CALCIDE_VERSION, hal_fw_variant(), g_net.update_url);
    con_flush();
    if (!read_latest(&L, err, sizeof err)) { con_printf("update: %s\n", err); return 1; }
    if (notes) { show_notes(&L); free_latest(&L); return 0; }
    if (!version_newer(L.version, CALCIDE_VERSION)) {
        con_printf("You have the newest version (%s).\n", L.version);
        if (version_newer(CALCIDE_VERSION, L.version))
            con_printf("(The server offers %s, which is older; to go back use: update file NAME.bin)\n", L.version);
        free_latest(&L);
        return 0;
    }
    con_printf("CalcIDE %s is available.\n", L.version);
    if (check) { if (L.notes[0]) con_printf("  %s\n", L.notes); con_puts("(update notes: what's new)\n"); free_latest(&L); return 0; }
    show_notes(&L);
    free_latest(&L);
    if (!L.name[0]) { con_printf("update: there is no %s build in the list\n", hal_fw_variant()); return 1; }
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

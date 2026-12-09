/* lock.c - the PIN lock and package settings, the parts of the old settings
 * app that stay in the core. The settings app itself is a package
 * (pkg install settings).
 *
 *   lock                      lock the screen (set lock_pin PIN first)
 *   setting PKG KEY [VALUE]   a package's setting, for scripts and programs
 */
#include "settings.h"
#include "config.h"
#include "console.h"
#include "hal.h"
#include "shell.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* KEY VALUE lines; 1 if found */
int pkgcfg_get(const char *file, const char *key, char *out, int cap)
{
    char *t = vfs_load(file, 0, 0), *line, *next;
    size_t kl = strlen(key);
    int found = 0;
    if (!t) return 0;
    for (line = t; line && *line && !found; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (!strncmp(line, key, kl) && (line[kl] == ' ' || line[kl] == '\t' || line[kl] == 0 || line[kl] == '\r')) {
            char *v = line + kl, *e;
            while (*v == ' ' || *v == '\t') v++;
            e = v + strlen(v);
            while (e > v && (e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
            snprintf(out, (size_t)cap, "%s", v);
            found = 1;
        }
    }
    free(t);
    return found;
}

int pkgcfg_set(const char *file, const char *key, const char *val)
{
    char *t = vfs_load(file, 0, 0), *line, *next, *buf;
    size_t kl = strlen(key), cap = (t ? strlen(t) : 0) + strlen(key) + strlen(val) + 8, n = 0;
    int done = 0, ok;
    if (!(buf = (char *)malloc(cap))) { free(t); return 0; }
    for (line = t; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (!strncmp(line, key, kl) && (line[kl] == ' ' || line[kl] == '\t' || line[kl] == 0 || line[kl] == '\r')) {
            if (done) continue;
            n += (size_t)snprintf(buf + n, cap - n, "%s %s\n", key, val);
            done = 1;
        } else n += (size_t)snprintf(buf + n, cap - n, "%s\n", line);
    }
    if (!done) n += (size_t)snprintf(buf + n, cap - n, "%s %s\n", key, val);
    vfs_mkdirs(CONF_DIR);
    ok = vfs_save(file, buf, (int)n);
    free(buf);
    free(t);
    return ok;
}

/* the default from /bin/pkg/NAME/settings.txt:  label | key | type | default | help */
static int pkg_default(const char *name, const char *key, char *out, int cap)
{
    char path[VFS_PATH], *t, *line, *next;
    int found = 0;
    snprintf(path, sizeof path, PKG_DIR "/%.40s/settings.txt", name);
    if (!(t = vfs_load(path, 0, 0))) return 0;
    for (line = t; line && *line && !found; line = next) {
        char *f[5], *p = line;
        int k;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (*line == '#' || !strchr(line, '|')) continue;
        for (k = 0; k < 5; k++) {
            char *e;
            while (*p == ' ' || *p == '\t') p++;
            f[k] = p;
            if ((e = strchr(p, '|')) != 0 && k < 4) { *e = 0; p = e + 1; } else p += strlen(p);
            e = f[k] + strlen(f[k]);
            while (e > f[k] && (e[-1] == ' ' || e[-1] == '\r' || e[-1] == '\t')) *--e = 0;
        }
        if (!strcmp(f[1], key)) { snprintf(out, (size_t)cap, "%s", f[3]); found = 1; }
    }
    free(t);
    return found;
}

void lock_screen(void)
{
    char pin[20];
    int n, k, tries = 0;
    if (!g_conf.lock_hash[0]) return;
    for (;;) {
        con_clear();
        con_set_color(15, 1);
        con_gotoxy(0, 0);
        con_printf("%-*s", con_cols(), " CalcIDE is locked");
        con_set_color(7, 0);
        con_gotoxy(2, 4);
        if (tries) { con_set_fg(9); con_printf("Wrong PIN (%d)", tries); con_set_color(7, 0); }
        con_gotoxy(2, 6);
        con_puts("PIN: ");
        con_flush();
        n = 0;
        for (;;) {
            k = con_getkey();
            if (k == '\n' || k == '\r') break;
            if ((k == '\b' || k == 127) && n) { n--; con_puts("\b \b"); }
            else if (k >= 32 && k < 127 && n < (int)sizeof pin - 1) { pin[n++] = (char)k; con_putc('*'); }
            con_flush();
        }
        pin[n] = 0;
        if (conf_pin_ok(pin)) break;
        if (++tries % 3 == 0) {          /* slow down guessing */
            int s;
            for (s = 10 * (tries / 3); s > 0; s--) {
                con_gotoxy(2, 8);
                con_printf("wait %d s  ", s);
                con_flush();
                hal_sleep_ms(1000);
            }
        }
    }
    memset(pin, 0, sizeof pin);
    con_default_color();
    con_clear();
}

int c_lock(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (!g_conf.lock_hash[0]) {
        con_puts("lock: no PIN is set (set lock_pin PIN)\n");
        return 1;
    }
    lock_screen();
    return 0;
}

int c_setting(int argc, char **argv)
{
    char file[VFS_PATH], v[160];
    if (argc < 3 || argc > 4 || strchr(argv[1], '/') || strchr(argv[1], '.')) {
        con_puts("usage: setting PACKAGE KEY [VALUE]\n  a package's setting (" CONF_DIR "/PACKAGE.cfg)\n");
        return 1;
    }
    snprintf(file, sizeof file, CONF_DIR "/%.40s.cfg", argv[1]);
    if (argc == 4) return pkgcfg_set(file, argv[2], argv[3]) ? 0 : 1;
    if (!pkgcfg_get(file, argv[2], v, sizeof v) && !pkg_default(argv[1], argv[2], v, sizeof v)) return 1;
    con_printf("%s\n", v);
    return 0;
}

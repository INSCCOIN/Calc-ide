/* settings.c - the settings app: `settings`.
 *
 * A full-screen menu over every setting: CalcIDE's own (saved in
 * /bin/settings/settings.conf) and the wireless ones (/bin/wireless/net.cfg).
 * Up/Down choose, Left/Right change a value, Enter edits text (or toggles),
 * Esc goes back. Every change is applied and saved at once.
 *
 *   settings             the menu
 *   settings PAGE        straight to a page (display, editor, colours,
 *                        sound, system, screen, wireless, clock, packages)
 */
#include "settings.h"
#include "config.h"
#include "console.h"
#include "lineedit.h"
#include "netcfg.h"
#include "shell.h"
#include "hal.h"
#include "vfs.h"
#include "mcmd/mcmd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { T_BOOL, T_INT, T_COLOR, T_CHOICE, T_TEXT, T_THEME, T_ACTION, T_PIN, T_INFO, T_FOLDER };
enum { S_CONF, S_NET, S_PKG };

typedef struct {
    const char *label;
    const char *key;        /* the setting's name for conf_set / netcfg_set */
    int src, type;
    int lo, hi, step;       /* T_INT */
    const char *choices;    /* T_CHOICE: "a|b|c" */
    const char *help;
    const char *file;       /* S_PKG: /bin/settings/NAME.cfg */
    const char *def;        /* S_PKG: the value when the file has none */
} Item;

typedef struct { const char *name; const char *title; const Item *items; } Page;

static const Item display[] = {
    {"Theme", "theme", S_CONF, T_THEME, 0, 0, 0, 0, "colours for the shell and the editor", 0, 0},
    {"Columns", "width", S_CONF, T_CHOICE, 0, 0, 0, "40|64", "40 (8x10 font) or 64 (5x10 font)", 0, 0},
    {"Text colour", "fg", S_CONF, T_COLOR, 0, 0, 0, 0, "the shell's text", 0, 0},
    {"Background", "bg", S_CONF, T_COLOR, 0, 0, 0, 0, "the shell's background", 0, 0},
    {"Screen light", "backlight", S_CONF, T_INT, 0, 255, 16, 0, "0-255", 0, 0},
    {"Keyboard light", "kbd_backlight", S_CONF, T_INT, 0, 255, 16, 0, "0-255", 0, 0},
    {"Cursor", "cursor", S_CONF, T_BOOL, 0, 0, 0, 0, "show the text cursor", 0, 0},
    {"Cursor shape", "cursor_style", S_CONF, T_CHOICE, 0, 0, 0, "0|1", "0 = underline, 1 = block", 0, 0},
    {"Boot screen", "splash", S_CONF, T_BOOL, 0, 0, 0, 0, "the logo at power-on", 0, 0},
    {"Boot screen ms", "splash_ms", S_CONF, T_INT, 0, 30000, 500, 0, "how long it stays", 0, 0},
    {"Boot picture", "splash_image", S_CONF, T_TEXT, 0, 0, 0, 0, "a .bmp file instead of the logo (empty = logo)", 0, 0},
    {0}
};

static const Item editor[] = {
    {"Syntax colours", "syntax", S_CONF, T_BOOL, 0, 0, 0, 0, "colour C keywords, strings, comments", 0, 0},
    {"Line numbers", "line_numbers", S_CONF, T_BOOL, 0, 0, 0, 0, "the number gutter", 0, 0},
    {"Tab size", "tabsize", S_CONF, T_INT, 1, 8, 1, 0, "spaces per Tab", 0, 0},
    {"Auto indent", "autoindent", S_CONF, T_BOOL, 0, 0, 0, 0, "new lines keep the indent", 0, 0},
    {"Auto close", "auto_close", S_CONF, T_BOOL, 0, 0, 0, 0, "type ( [ { \" and get the closing one", 0, 0},
    {"Format on save", "fmt_save", S_CONF, T_BOOL, 0, 0, 0, 0, "tidy .c and .h files when saving (F8 any time)", 0, 0},
    {"Files open", "max_files", S_CONF, T_INT, 1, 8, 1, 0, "tabs in the editor at once", 0, 0},
    {0}
};

static const Item colours[] = {
    {"Text", "editor_fg", S_CONF, T_COLOR, 0, 0, 0, 0, "editor text", 0, 0},
    {"Background", "editor_bg", S_CONF, T_COLOR, 0, 0, 0, 0, "editor background", 0, 0},
    {"Keywords", "keyword_color", S_CONF, T_COLOR, 0, 0, 0, 0, "if, while, return...", 0, 0},
    {"Types", "type_color", S_CONF, T_COLOR, 0, 0, 0, 0, "int, char, struct...", 0, 0},
    {"Strings", "string_color", S_CONF, T_COLOR, 0, 0, 0, 0, "\"text\" and 'c'", 0, 0},
    {"Comments", "comment_color", S_CONF, T_COLOR, 0, 0, 0, 0, "// and /* */", 0, 0},
    {"Numbers", "number_color", S_CONF, T_COLOR, 0, 0, 0, 0, "42, 0x2A, 3.14", 0, 0},
    {"#include etc.", "preproc_color", S_CONF, T_COLOR, 0, 0, 0, 0, "preprocessor lines", 0, 0},
    {"Line numbers", "linenum_color", S_CONF, T_COLOR, 0, 0, 0, 0, "the gutter", 0, 0},
    {"Status text", "status_fg", S_CONF, T_COLOR, 0, 0, 0, 0, "the top line", 0, 0},
    {"Status bar", "status_bg", S_CONF, T_COLOR, 0, 0, 0, 0, "the top line", 0, 0},
    {"Find match", "match_color", S_CONF, T_COLOR, 0, 0, 0, 0, "search highlight", 0, 0},
    {0}
};

static const Item sound[] = {
    {"Mute", "mute", S_CONF, T_BOOL, 0, 0, 0, 0, "no system sounds", 0, 0},
    {"Volume", "volume", S_CONF, T_INT, 0, 100, 10, 0, "0-100", 0, 0},
    {"Key click", "key_click", S_CONF, T_BOOL, 0, 0, 0, 0, "a click on every key", 0, 0},
    {"Click pitch Hz", "key_click_hz", S_CONF, T_INT, 200, 8000, 200, 0, "higher is a sharper tick", 0, 0},
    {"Click length ms", "key_click_ms", S_CONF, T_INT, 1, 20, 1, 0, "longer is louder", 0, 0},
    {"Repeat after ms", "key_repeat_delay", S_CONF, T_INT, 0, 2000, 50, 0, "hold a key this long to repeat it (0 = off)", 0, 0},
    {"Repeats a second", "key_repeat_rate", S_CONF, T_INT, 1, 40, 1, 0, "how fast a held key repeats", 0, 0},
    {"Break key", "break_key", S_CONF, T_CHOICE, 0, 0, 0, "both|ctrlc|brk|esc", "what stops a program", 0, 0},
    {0}
};

static const Item sys_items[] = {
    {"CPU MHz", "cpu_mhz", S_CONF, T_INT, 0, 300, 25, 0, "0 = the default clock", 0, 0},
    {"MHz at prompt", "cpu_mhz_idle", S_CONF, T_INT, 0, 300, 25, 0, "slower saves battery (0 = CPU MHz)", 0, 0},
    {"MHz running", "cpu_mhz_run", S_CONF, T_INT, 0, 300, 25, 0, "while compiling and running (0 = CPU MHz)", 0, 0},
    {"Program KB", "vm_mem_kb", S_CONF, T_INT, 0, 480, 16, 0, "memory for programs, 0 = all free", 0, 0},
    {"Stack KB", "vm_stack_kb", S_CONF, T_INT, 4, 128, 4, 0, "programs' stack", 0, 0},
    {"History lines", "history", S_CONF, T_INT, 4, 200, 4, 0, "commands remembered", 0, 0},
    {"Save history", "history_save", S_CONF, T_BOOL, 0, 0, 0, 0, "keep it on the SD card", 0, 0},
    {"Program stats", "show_stats", S_CONF, T_BOOL, 0, 0, 0, 0, "time and memory after each run", 0, 0},
    {"Prompt", "prompt", S_CONF, T_TEXT, 0, 0, 0, 0, "$p = the current folder", 0, 0},
    {"Home folder", "home", S_CONF, T_TEXT, 0, 0, 0, 0, "where the shell starts", 0, 0},
    {"At boot run", "autoexec", S_CONF, T_TEXT, 0, 0, 0, 0, "a command or script run at power-on", 0, 0},
    {"Script folders", "script_path", S_CONF, T_TEXT, 0, 0, 0, 0, "where NAME runs NAME.sh, e.g. /bin:/scripts", 0, 0},
    {"Lock PIN", "lock_pin", S_CONF, T_PIN, 0, 0, 0, 0, "asked at power-on, 4-16 characters (empty = off)", 0, 0},
    {0}
};

static const Item screen[] = {
    {"Colour bits", "lcd_bits", S_CONF, T_CHOICE, 0, 0, 0, "16|18", "16 or 18 bits a pixel (after a restart)", 0, 0},
    {"Orientation", "lcd_madctl", S_CONF, T_INT, 0, 255, 8, 0, "panel register (0x48 normal)", 0, 0},
    {"Invert colours", "lcd_invert", S_CONF, T_BOOL, 0, 0, 0, 0, "for panels that show negatives", 0, 0},
    {"Swap lights", "bl_swap", S_CONF, T_BOOL, 0, 0, 0, 0, "screen and keyboard lights swapped", 0, 0},
    {0}
};

static const Item wireless[] = {
    {"Join saved Wi-Fi", "autojoin", S_NET, T_BOOL, 0, 0, 0, 0, "join a saved network when needed", 0, 0},
    {"Join at boot", "boot_join", S_NET, T_BOOL, 0, 0, 0, 0, "connect to a saved network at power-on", 0, 0},
    {"Web IDE PIN", "httpd_pin", S_NET, T_TEXT, 0, 0, 0, 0, "4-7 digits that stay the same (empty = new each time)", 0, 0},
    {"Device name", "hostname", S_NET, T_TEXT, 0, 0, 0, 0, "shown to the router", 0, 0},
    {"Server timeout", "timeout", S_NET, T_INT, 1, 120, 1, 0, "seconds", 0, 0},
    {"Join timeout", "join_timeout", S_NET, T_INT, 5, 120, 5, 0, "seconds to wait for Wi-Fi", 0, 0},
    {"Download KB/s", "download_limit", S_NET, T_INT, 0, 8192, 256, 0, "wget speed limit, 0 = none", 0, 0},
    {"Check HTTPS", "tls_verify", S_NET, T_BOOL, 0, 0, 0, 0, "verify certificates (keep on)", 0, 0},
    {"Pings", "ping_count", S_NET, T_INT, 1, 100, 1, 0, "sent by ping HOST", 0, 0},
    {"Web port", "httpd_port", S_NET, T_INT, 1, 65535, 1, 0, "httpd (web files and IDE)", 0, 0},
    {"Xfer port", "xfer_port", S_NET, T_INT, 1, 65535, 1, 0, "xfer wifi", 0, 0},
    {"Share port", "share_port", S_NET, T_INT, 1, 65535, 1, 0, "share (UDP and TCP)", 0, 0},
    {"GitHub branch", "github_branch", S_NET, T_TEXT, 0, 0, 0, 0, "for gh: addresses (HEAD = default)", 0, 0},
    {0}
};

static const Item clock_items[] = {
    {"Network time", "ntp", S_NET, T_BOOL, 0, 0, 0, 0, "set the clock after joining Wi-Fi", 0, 0},
    {"Sync at boot", "boot_clock", S_NET, T_BOOL, 0, 0, 0, 0, "join Wi-Fi and set the clock at power-on", 0, 0},
    {"Time server", "ntp_server", S_NET, T_TEXT, 0, 0, 0, 0, "host or host:port", 0, 0},
    {"Time zone", "timezone", S_NET, T_TEXT, 0, 0, 0, 0, "hours from UTC: -5, +1, +5:30", 0, 0},
    {"Summer time", "dst", S_NET, T_CHOICE, 0, 0, 0, "none|us|eu", "daylight saving rules", 0, 0},
    {0}
};

static const Item packages[] = {
    {"Packages from", "pkg_repo", S_NET, T_TEXT, 0, 0, 0, 0, "where pkg finds packages", 0, 0},
    {"Updates from", "update_url", S_NET, T_TEXT, 0, 0, 0, 0, "where update finds firmware", 0, 0},
    {"Check at boot", "boot_update", S_NET, T_BOOL, 0, 0, 0, 0, "say at power-on when a new version is out (never installs)", 0, 0},
    {"Reset everything", "defaults", S_CONF, T_ACTION, 0, 0, 0, 0, "all CalcIDE settings back to the start", 0, 0},
    {0}
};

static const Page builtin_pages[] = {
    {"display", "Display", display},
    {"editor", "Editor", editor},
    {"colours", "Editor colours", colours},
    {"sound", "Sound and keys", sound},
    {"system", "System", sys_items},
    {"screen", "Screen hardware", screen},
    {"wireless", "Wireless", wireless},
    {"clock", "Clock", clock_items},
    {"packages", "Packages, updates, reset", packages},
    {0, 0, 0}
};

/* the pages: the built-in ones, then one for every installed package that
 * has a settings.txt (see pkg/README.md) */
#define MAX_PAGES 26
static Page pages[MAX_PAGES + 1];

/* package settings files: "key value" lines, the value is the rest */
static int pkgcfg_get(const char *file, const char *key, char *out, int cap)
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

static int pkgcfg_set(const char *file, const char *key, const char *val)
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

static char *sdup(const char *s)
{
    char *d = (char *)malloc(strlen(s) + 1);
    if (d) strcpy(d, s);
    return d ? d : (char *)"";
}

/* live values and buttons that a package's native part provides
 * (only MCMD has one so far) */
static int pkg_info(const char *pkg, const char *key, char *out, int cap)
{
    if (!strcmp(pkg, "mcmd")) return mcmd_info(key, out, cap);
    snprintf(out, (size_t)cap, "-");
    return 0;
}

static int pkg_action(const char *pkg, const char *key, char *msg, int cap)
{
    if (!strcmp(pkg, "mcmd")) return mcmd_action(key, msg, cap);
    snprintf(msg, (size_t)cap, "nothing to do");
    return 0;
}

/* settings.txt: one setting a line,  label | key | type | default | help
 * type is text, secret, bool, int LO..HI, choice a,b,c, step 1,2,4 (a
 * choice of numbers), folder (picked from the SD card), info (a live
 * value from the package, read only) or action (a button: Enter) */
static Page *pkg_page(const char *name)
{
    char path[VFS_PATH], *t, *line, *next;
    Item *items;
    Page *pg;
    int n = 0;
    snprintf(path, sizeof path, "/pkg/%.40s/settings.txt", name);
    if (!(t = vfs_load(path, 0, 0))) return 0;
    items = (Item *)calloc(17, sizeof(Item));
    pg = (Page *)calloc(1, sizeof(Page));
    if (!items || !pg) { free(items); free(pg); free(t); return 0; }
    snprintf(path, sizeof path, CONF_DIR "/%.40s.cfg", name);
    for (line = t; line && *line && n < 16; line = next) {
        char *f[5], *p = line;
        int k;
        Item *it = &items[n];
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
        if (!f[1][0]) continue;
        it->label = sdup(f[0]);
        it->key = sdup(f[1]);
        it->src = S_PKG;
        it->type = T_TEXT;
        if (!strcmp(f[2], "bool")) it->type = T_BOOL;
        else if (!strcmp(f[2], "secret")) it->step = 1;      /* a text shown as **** */
        else if (!strncmp(f[2], "int", 3)) {
            int lo = 0, hi = 1000000;
            sscanf(f[2] + 3, " %d..%d", &lo, &hi);
            it->type = T_INT; it->lo = lo; it->hi = hi;
            it->step = hi - lo > 1000 ? (hi - lo) / 100 : 1;
        } else if (!strcmp(f[2], "folder")) it->type = T_FOLDER;
        else if (!strcmp(f[2], "info")) it->type = T_INFO;
        else if (!strcmp(f[2], "action")) it->type = T_ACTION;
        else if (!strncmp(f[2], "choice", 6) || !strncmp(f[2], "step", 4)) {
            char *c, *q, *src = f[2] + (f[2][0] == 'c' ? 6 : 4);
            while (*src == ' ') src++;
            c = sdup(src);
            for (q = c; *q; q++) if (*q == ',') *q = '|';
            it->type = T_CHOICE; it->choices = c;
        }
        it->def = sdup(f[3]);
        it->help = sdup(f[4]);
        it->file = sdup(path);
        n++;
    }
    free(t);
    if (!n) { free(items); free(pg); return 0; }
    pg->name = sdup(name);
    snprintf(path, sizeof path, "Package: %.40s", name);
    pg->title = sdup(path);
    pg->items = items;
    return pg;
}

static void free_page(Page *pg)
{
    Item *it;
    for (it = (Item *)pg->items; it->label; it++) {
        free((void *)it->label); free((void *)it->key); free((void *)it->help);
        free((void *)it->file); free((void *)it->def);
        if (it->choices) free((void *)it->choices);
    }
    free((void *)pg->items); free((void *)pg->name); free((void *)pg->title);
}

static void load_pages(void)
{
    int n = 0;
    void *d;
    vdirent e;
    while (pages[n].name) {                     /* packages may have changed */
        if (pages[n].items[0].src == S_PKG) free_page(&pages[n]);
        pages[n].name = 0;
        n++;
    }
    n = 0;
    while (builtin_pages[n].name && n < MAX_PAGES) { pages[n] = builtin_pages[n]; n++; }
    if (vfs_mounted() && (d = vfs_opendir("/pkg")) != 0) {
        while (n < MAX_PAGES && vfs_readdir(d, &e) == 1) {
            Page *pg;
            if (e.name[0] == '.') continue;
            if ((pg = pkg_page(e.name)) != 0) { pages[n++] = *pg; free(pg); }
        }
        vfs_closedir(d);
    }
}

/* the built-in themes and /bin/themes/NAME.theme */
#define MAX_THEMES 32
static const char *theme_names[MAX_THEMES + 1] = {"dos", "classic", "turbo", "green", "amber", "paper", "matrix", "night", 0};
static int theme_idx;

static void load_themes(void)
{
    int n = 0;
    void *d;
    vdirent e;
    while (theme_names[n]) n++;
    if (n > 8 || !vfs_mounted() || !(d = vfs_opendir("/bin/themes"))) return;
    while (n < MAX_THEMES && vfs_readdir(d, &e) == 1) {
        size_t l = strlen(e.name);
        if (l > 6 && !strcasecmp(e.name + l - 6, ".theme")) {
            char *s = sdup(e.name);
            s[l - 6] = 0;
            theme_names[n++] = s;
        }
    }
    vfs_closedir(d);
}

static int nitems(const Item *it) { int n = 0; while (it[n].label) n++; return n; }

static const char *cur_pkg = "";     /* the package whose page is open */

static void get(const Item *it, char *out, int cap)
{
    out[0] = 0;
    if (it->type == T_THEME) { snprintf(out, (size_t)cap, "%s", theme_names[theme_idx]); return; }
    if (it->type == T_ACTION) { snprintf(out, (size_t)cap, "[ Enter ]"); return; }
    if (it->type == T_INFO) { pkg_info(cur_pkg, it->key, out, cap); return; }
    if (it->src == S_PKG) { if (!pkgcfg_get(it->file, it->key, out, cap)) snprintf(out, (size_t)cap, "%s", it->def ? it->def : ""); }
    else if (it->src == S_NET) netcfg_get(it->key, out, cap);
    else conf_get(it->key, out, cap);
}

static int put(const Item *it, const char *val)
{
    int r;
    if (it->src == S_PKG) {
        if (it->type == T_INT) {
            char *e;
            long v = strtol(val, &e, 0);
            if (e == val || v < it->lo || v > it->hi) return -1;
        }
        return pkgcfg_set(it->file, it->key, val) ? 1 : 0;
    }
    if (it->src == S_NET) {
        r = netcfg_set(it->key, val);
        if (r > 0) netcfg_save();
        return r;
    }
    r = conf_set(it->key, val);
    if (r <= 0) return r;
    con_set_width(g_conf.width);
    hal_backlight(g_conf.backlight);
    hal_kbdlight(g_conf.kbd_light);
    con_cursor(g_conf.cursor);
    con_default_color();
    if (!strncmp(it->key, "lcd_", 4) || !strcmp(it->key, "bl_swap")) hal_reconfigure();
    conf_save();
    return r;
}

/* the value shown in the list */
static void show_value(const Item *it, int sel, int width)
{
    char v[64];
    get(it, v, sizeof v);
    if (it->type == T_BOOL) snprintf(v, sizeof v, "%s", atoi(v) ? "on" : "off");
    if (it->type == T_COLOR) {
        int c = conf_color(v);
        con_set_color(c == 0 ? 8 : c, sel ? 1 : 0);
        con_printf("%c%c", 0xDB, 0xDB);
        con_set_color(sel ? 15 : 7, sel ? 1 : 0);
        con_printf(" %-*.*s", width - 3, width - 3, v);
        return;
    }
    if (it->type == T_TEXT && it->step == 1 && v[0]) snprintf(v, sizeof v, "****");
    if ((it->type == T_TEXT || it->type == T_PIN) && !v[0]) snprintf(v, sizeof v, it->type == T_PIN ? "off" : "(none)");
    con_printf("%-*.*s", width, width, v);
}

static void bar(int y, const char *text, int fg, int bg)
{
    con_gotoxy(0, y);
    con_set_color(fg, bg);
    con_printf(" %-*.*s", con_cols() - 2, con_cols() - 2, text);
}

static void draw_page(const Page *pg, int sel, int top, const char *msg)
{
    int i, n = nitems(pg->items), rows = con_rows() - 5, cols = con_cols();
    int lw = cols >= 64 ? 22 : 17, vw = cols - lw - 4;
    char title[80];
    snprintf(title, sizeof title, "SETTINGS > %s", pg->title);
    bar(0, title, 0, 11);
    for (i = 0; i < rows; i++) {
        int k = top + i;
        con_gotoxy(0, 2 + i);
        con_set_color(7, 0);
        if (k >= n) { con_printf("%*s", cols - 1, ""); continue; }
        con_set_color(k == sel ? 15 : 7, k == sel ? 1 : 0);
        con_printf(" %c%-*.*s ", k == sel ? '>' : ' ', lw, lw, pg->items[k].label);
        con_set_color(k == sel ? 14 : 10, k == sel ? 1 : 0);
        show_value(&pg->items[k], k == sel, vw);
        con_set_color(7, 0);
    }
    con_set_color(8, 0);
    con_gotoxy(0, con_rows() - 3);
    con_printf(" %-*.*s", cols - 2, cols - 2, msg ? msg : pg->items[sel].help);
    con_gotoxy(0, con_rows() - 2);
    con_set_color(msg ? 11 : 8, 0);
    if (msg) con_printf(" %-*s", cols - 2, "");
    else if (pg->items[sel].src == S_PKG) con_printf(" saved in %-*.*s", cols - 11, cols - 11, pg->items[sel].file);
    else con_printf(" %-*.*s", cols - 2, cols - 2, pg->items[sel].src == S_NET ? "saved in " NET_CFG : "saved in " CONF_PATH);
    bar(con_rows() - 1, cols >= 64 ? "Up/Down choose  Left/Right change  Enter edit  Esc back"
                                   : "<- -> change  Enter edit  Esc back", 0, 7);
    con_default_color();
    con_flush();
}

/* Left/Right on a value: -1 or +1 */
static int step(const Item *it, int dir, char *msg)
{
    char v[64], nv[64];
    get(it, v, sizeof v);
    switch (it->type) {
    case T_BOOL: snprintf(nv, sizeof nv, "%d", !atoi(v)); break;
    case T_INT: {
        long x = strtol(v, 0, 0) + (long)dir * it->step;
        if (x < it->lo) x = it->lo;
        if (x > it->hi) x = it->hi;
        snprintf(nv, sizeof nv, "%ld", x);
        break;
    }
    case T_COLOR: snprintf(nv, sizeof nv, "%d", (conf_color(v) + dir + 16) % 16); break;
    case T_CHOICE: {
        char list[64], *opt[8], *p;
        int n = 0, i, cur = 0;
        snprintf(list, sizeof list, "%s", it->choices);
        for (p = strtok(list, "|"); p && n < 8; p = strtok(0, "|")) opt[n++] = p;
        for (i = 0; i < n; i++) if (!strcasecmp(opt[i], v)) cur = i;
        snprintf(nv, sizeof nv, "%s", opt[(cur + dir + n) % n]);
        break;
    }
    case T_THEME: {
        char cmd[32];
        int n = 0;
        while (theme_names[n]) n++;
        theme_idx = (theme_idx + dir + n) % n;
        snprintf(cmd, sizeof cmd, "theme %s", theme_names[theme_idx]);
        shell_exec(cmd);
        con_clear();
        return 1;
    }
    default: return 0;
    }
    if (put(it, nv) <= 0) { snprintf(msg, 80, "cannot set that"); return 0; }
    if (!strcmp(it->key, "width")) con_clear();
    return 1;
}

static void edit_text(const Item *it, char *msg)
{
    char v[160];
    get(it, v, sizeof v);
    if (it->type == T_PIN || (it->type == T_TEXT && it->step == 1)) v[0] = 0;       /* type a new one; empty turns it off */
    bar(con_rows() - 1, "Enter keeps it, Esc cancels", 0, 11);
    con_gotoxy(0, con_rows() - 3);
    con_set_color(15, 0);
    con_printf(" %-*s", con_cols() - 2, it->label);
    con_gotoxy(1, con_rows() - 2);
    con_printf("%*s", con_cols() - 2, "");
    con_gotoxy(1, con_rows() - 2);
    con_set_color(14, 1);
    con_cursor(1);
    le_keep_text = 1;
    if (le_readline(v, sizeof v, "", 0) >= 0) {
        int r = put(it, v);
        snprintf(msg, 80, r > 0 ? "saved" : "not a valid value: %.60s", v);
    }
    con_cursor(0);
    con_default_color();
}

/* choose a folder on the SD card: Up/Down, Enter opens, Left goes up,
 * Space picks the folder shown at the top; 1 if one was picked */
static int pick_folder(char *path, int cap)
{
    char cur[VFS_PATH], names[64][48];
    int n, sel = 0, top = 0, k, i, rows = con_rows() - 6;
    snprintf(cur, sizeof cur, "%s", path[0] == '/' ? path : "/");
    { int isdir = 0; if (!vfs_stat(cur, &isdir, 0) || !isdir) snprintf(cur, sizeof cur, "/"); }
    for (;;) {
        void *d = vfs_opendir(cur);
        vdirent e;
        n = 0;
        while (d && n < 64 && vfs_readdir(d, &e) == 1)
            if (e.isdir && e.name[0] != '.' && strlen(e.name) < 48) snprintf(names[n++], 48, "%s", e.name);
        if (d) vfs_closedir(d);
        if (sel >= n) sel = n ? n - 1 : 0;
        for (;;) {
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
            con_clear();
            bar(0, "Choose a folder", 0, 11);
            con_gotoxy(1, 1);
            con_set_color(14, 0);
            con_printf("%.*s", con_cols() - 2, cur);
            for (i = 0; i < rows && top + i < n; i++) {
                con_gotoxy(0, 2 + i);
                con_set_color(top + i == sel ? 15 : 7, top + i == sel ? 1 : 0);
                con_printf(" %c%-*.*s", top + i == sel ? '>' : ' ', con_cols() - 4, con_cols() - 4, names[top + i]);
            }
            if (!n) { con_gotoxy(2, 3); con_set_color(8, 0); con_puts("(no folders here)"); }
            bar(con_rows() - 1, con_cols() >= 64 ? "Enter open  Left up  Space choose this one  Esc cancel"
                                               : "Enter open <- up Spc pick", 0, 7);
            con_default_color();
            con_flush();
            k = con_getkey();
            if (k == KEY_ESC) return 0;
            if (k == ' ' || k == 's') { snprintf(path, (size_t)cap, "%s", cur); return 1; }
            if (k == KEY_UP && sel > 0) sel--;
            else if (k == KEY_DOWN && sel + 1 < n) sel++;
            else if ((k == '\n' || k == '\r' || k == KEY_RIGHT) && n) {
                size_t l = strlen(cur);
                if (l + strlen(names[sel]) + 2 < sizeof cur) {
                    snprintf(cur + l, sizeof cur - l, "%s%s", l > 1 ? "/" : "", names[sel]);
                    sel = top = 0;
                    break;
                }
            } else if ((k == KEY_LEFT || k == '\b') && strcmp(cur, "/")) {
                char *sl = strrchr(cur, '/');
                if (sl == cur) cur[1] = 0; else *sl = 0;
                sel = top = 0;
                break;
            }
        }
    }
}

static int confirm(const char *q)
{
    int k;
    bar(con_rows() - 1, q, 15, 4);
    con_flush();
    k = con_getkey();
    return k == 'y' || k == 'Y';
}

/* returns 0 when the user leaves with Esc */
static int page(const Page *pg)
{
    int sel = 0, top = 0, k, n = nitems(pg->items), rows = con_rows() - 5;
    char msg[80];
    cur_pkg = pg->items[0].src == S_PKG ? pg->name : "";
    msg[0] = 0;
    con_clear();
    for (;;) {
        const Item *it;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        draw_page(pg, sel, top, msg[0] ? msg : 0);
        msg[0] = 0;
        k = con_getkey();
        it = &pg->items[sel];
        if (k == KEY_ESC || k == 'q') return 1;
        if (k == KEY_UP) sel = (sel + n - 1) % n;
        else if (k == KEY_DOWN) sel = (sel + 1) % n;
        else if (k == KEY_LEFT) step(it, -1, msg);
        else if (k == KEY_RIGHT || k == ' ') step(it, 1, msg);
        else if (k == '\n' || k == '\r') {
            if (it->type == T_TEXT || it->type == T_PIN) edit_text(it, msg);
            else if (it->type == T_INFO) snprintf(msg, sizeof msg, "a live value: it cannot be changed here");
            else if (it->type == T_FOLDER) {
                char v[VFS_PATH];
                get(it, v, sizeof v);
                if (pick_folder(v, sizeof v)) snprintf(msg, sizeof msg, put(it, v) > 0 ? "saved" : "cannot set that");
                con_clear();
            } else if (it->type == T_ACTION && it->src == S_PKG) {
                char q[80];
                snprintf(q, sizeof q, "%.60s? (y/n)", it->label);
                if (confirm(q)) {
                    bar(con_rows() - 1, "working...", 15, 4);
                    con_flush();
                    pkg_action(pg->name, it->key, msg, sizeof msg);
                }
            } else if (it->type == T_ACTION) {
                if (confirm("Reset all CalcIDE settings? (y/n)")) {
                    conf_defaults();
                    con_set_width(g_conf.width);
                    con_default_color();
                    conf_save();
                    con_clear();
                    snprintf(msg, sizeof msg, "all settings are back to the start");
                }
            } else step(it, 1, msg);
        }
        rows = con_rows() - 5;             /* the width may have changed */
    }
}

static void draw_menu(int sel)
{
    int i, cols = con_cols();
    bar(0, "SETTINGS", 0, 11);
    con_set_color(7, 0);
    con_gotoxy(0, 1);
    con_printf("%*s", cols - 1, "");
    for (i = 0; pages[i].name; i++) {
        con_gotoxy(0, 2 + i);
        con_set_color(i == sel ? 15 : 7, i == sel ? 1 : 0);
        con_printf(" %c %-*.*s", i == sel ? '>' : ' ', cols - 5, cols - 5, pages[i].title);
    }
    con_set_color(8, 0);
    for (i = 2 + i; i < con_rows() - 3; i++) { con_gotoxy(0, i); con_printf("%*s", cols - 1, ""); }
    con_gotoxy(0, con_rows() - 3);
    con_printf(" %-*.*s", cols - 2, cols - 2, "Every change is saved at once.");
    con_gotoxy(0, con_rows() - 2);
    con_printf(" %-*.*s", cols - 2, cols - 2, "Files: " CONF_DIR ", " NET_DIR);
    bar(con_rows() - 1, "Up/Down choose  Enter open  Esc quit", 0, 7);
    con_default_color();
    con_flush();
}

int c_settings(int argc, char **argv)
{
    int sel = 0, k, n = 0, i, cur = con_cursor_on();
    load_pages();
    load_themes();
    while (pages[n].name) n++;
    theme_idx = 0;
    {   /* which theme is on now */
        static const int fg[] = {7, 15, 14, 10, 11, 0, 2, 12}, bg[] = {0, 4, 4, 0, 0, 15, 0, 0};
        for (i = 0; theme_names[i]; i++) if (g_conf.fg == fg[i] && g_conf.bg == bg[i]) { theme_idx = i; break; }
    }
    if (argc > 1) {
        for (i = 0; pages[i].name; i++) if (!strncasecmp(argv[1], pages[i].name, strlen(argv[1]))) break;
        if (!pages[i].name || !argv[1][0]) {
            con_puts("usage: settings [PAGE]\n  pages:");
            for (i = 0; pages[i].name; i++) con_printf(" %s", pages[i].name);
            con_puts("\n");
            return 1;
        }
        con_cursor(0);
        page(&pages[i]);
        con_cursor(cur);
        con_default_color();
        con_clear();
        return 0;
    }
    con_cursor(0);
    con_clear();
    for (;;) {
        draw_menu(sel);
        k = con_getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_UP) sel = (sel + n - 1) % n;
        else if (k == KEY_DOWN) sel = (sel + 1) % n;
        else if (k >= '1' && k <= '9' && k - '1' < n) { sel = k - '1'; page(&pages[sel]); con_clear(); }
        else if (k == '\n' || k == '\r' || k == KEY_RIGHT) { page(&pages[sel]); con_clear(); }
    }
    con_cursor(cur);
    con_default_color();
    con_clear();
    return 0;
}

/* the lock screen: at power-on when a lock PIN is set, and `lock` */
void lock_screen(void)
{
    char pin[20];
    int n, k, tries = 0;
    if (!g_conf.lock_hash[0]) return;
    for (;;) {
        con_clear();
        bar(0, "CalcIDE is locked", 0, 11);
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
        con_puts("lock: no PIN is set (settings system, or: set lock_pin PIN)\n");
        return 1;
    }
    lock_screen();
    return 0;
}

/* setting PKG KEY [VALUE]: a package's setting, for scripts:
 *   dest=$(setting toolbox dest) */
int c_setting(int argc, char **argv)
{
    char file[VFS_PATH], v[160];
    if (argc < 3 || argc > 4 || strchr(argv[1], '/') || strchr(argv[1], '.')) {
        con_puts("usage: setting PACKAGE KEY [VALUE]\n  a package's setting (" CONF_DIR "/PACKAGE.cfg)\n");
        return 1;
    }
    snprintf(file, sizeof file, CONF_DIR "/%.40s.cfg", argv[1]);
    if (argc == 4) return pkgcfg_set(file, argv[2], argv[3]) ? 0 : 1;
    if (!pkgcfg_get(file, argv[2], v, sizeof v)) {
        /* not set yet: the default from the package's settings.txt */
        Page *pg = pkg_page(argv[1]);
        const Item *it;
        int found = 0;
        if (pg) {
            for (it = pg->items; it->label; it++)
                if (!strcmp(it->key, argv[2])) { snprintf(v, sizeof v, "%s", it->def); found = 1; }
            free_page(pg);
            free(pg);
        }
        if (!found) return 1;
    }
    con_printf("%s\n", v);
    return 0;
}

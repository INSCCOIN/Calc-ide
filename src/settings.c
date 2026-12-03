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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { T_BOOL, T_INT, T_COLOR, T_CHOICE, T_TEXT, T_THEME, T_ACTION, T_PIN };
enum { S_CONF, S_NET };

typedef struct {
    const char *label;
    const char *key;        /* the setting's name for conf_set / netcfg_set */
    int src, type;
    int lo, hi, step;       /* T_INT */
    const char *choices;    /* T_CHOICE: "a|b|c" */
    const char *help;
} Item;

typedef struct { const char *name; const char *title; const Item *items; } Page;

static const Item display[] = {
    {"Theme", "theme", S_CONF, T_THEME, 0, 0, 0, 0, "colours for the shell and the editor"},
    {"Columns", "width", S_CONF, T_CHOICE, 0, 0, 0, "40|64", "40 (8x10 font) or 64 (5x10 font)"},
    {"Text colour", "fg", S_CONF, T_COLOR, 0, 0, 0, 0, "the shell's text"},
    {"Background", "bg", S_CONF, T_COLOR, 0, 0, 0, 0, "the shell's background"},
    {"Screen light", "backlight", S_CONF, T_INT, 0, 255, 16, 0, "0-255"},
    {"Keyboard light", "kbd_backlight", S_CONF, T_INT, 0, 255, 16, 0, "0-255"},
    {"Cursor", "cursor", S_CONF, T_BOOL, 0, 0, 0, 0, "show the text cursor"},
    {"Cursor shape", "cursor_style", S_CONF, T_CHOICE, 0, 0, 0, "0|1", "0 = underline, 1 = block"},
    {"Boot screen", "splash", S_CONF, T_BOOL, 0, 0, 0, 0, "the logo at power-on"},
    {"Boot screen ms", "splash_ms", S_CONF, T_INT, 0, 30000, 500, 0, "how long it stays"},
    {"Boot picture", "splash_image", S_CONF, T_TEXT, 0, 0, 0, 0, "a .bmp file instead of the logo (empty = logo)"},
    {0}
};

static const Item editor[] = {
    {"Syntax colours", "syntax", S_CONF, T_BOOL, 0, 0, 0, 0, "colour C keywords, strings, comments"},
    {"Line numbers", "line_numbers", S_CONF, T_BOOL, 0, 0, 0, 0, "the number gutter"},
    {"Tab size", "tabsize", S_CONF, T_INT, 1, 8, 1, 0, "spaces per Tab"},
    {"Auto indent", "autoindent", S_CONF, T_BOOL, 0, 0, 0, 0, "new lines keep the indent"},
    {"Auto close", "auto_close", S_CONF, T_BOOL, 0, 0, 0, 0, "type ( [ { \" and get the closing one"},
    {"Files open", "max_files", S_CONF, T_INT, 1, 8, 1, 0, "tabs in the editor at once"},
    {0}
};

static const Item colours[] = {
    {"Text", "editor_fg", S_CONF, T_COLOR, 0, 0, 0, 0, "editor text"},
    {"Background", "editor_bg", S_CONF, T_COLOR, 0, 0, 0, 0, "editor background"},
    {"Keywords", "keyword_color", S_CONF, T_COLOR, 0, 0, 0, 0, "if, while, return..."},
    {"Types", "type_color", S_CONF, T_COLOR, 0, 0, 0, 0, "int, char, struct..."},
    {"Strings", "string_color", S_CONF, T_COLOR, 0, 0, 0, 0, "\"text\" and 'c'"},
    {"Comments", "comment_color", S_CONF, T_COLOR, 0, 0, 0, 0, "// and /* */"},
    {"Numbers", "number_color", S_CONF, T_COLOR, 0, 0, 0, 0, "42, 0x2A, 3.14"},
    {"#include etc.", "preproc_color", S_CONF, T_COLOR, 0, 0, 0, 0, "preprocessor lines"},
    {"Line numbers", "linenum_color", S_CONF, T_COLOR, 0, 0, 0, 0, "the gutter"},
    {"Status text", "status_fg", S_CONF, T_COLOR, 0, 0, 0, 0, "the top line"},
    {"Status bar", "status_bg", S_CONF, T_COLOR, 0, 0, 0, 0, "the top line"},
    {"Find match", "match_color", S_CONF, T_COLOR, 0, 0, 0, 0, "search highlight"},
    {0}
};

static const Item sound[] = {
    {"Mute", "mute", S_CONF, T_BOOL, 0, 0, 0, 0, "no system sounds"},
    {"Volume", "volume", S_CONF, T_INT, 0, 100, 10, 0, "0-100"},
    {"Key click", "key_click", S_CONF, T_BOOL, 0, 0, 0, 0, "a click on every key"},
    {"Click pitch Hz", "key_click_hz", S_CONF, T_INT, 200, 8000, 200, 0, "higher is a sharper tick"},
    {"Click length ms", "key_click_ms", S_CONF, T_INT, 1, 20, 1, 0, "longer is louder"},
    {"Repeat after ms", "key_repeat_delay", S_CONF, T_INT, 0, 2000, 50, 0, "hold a key this long to repeat it (0 = off)"},
    {"Repeats a second", "key_repeat_rate", S_CONF, T_INT, 1, 40, 1, 0, "how fast a held key repeats"},
    {"Break key", "break_key", S_CONF, T_CHOICE, 0, 0, 0, "both|ctrlc|brk|esc", "what stops a program"},
    {0}
};

static const Item sys_items[] = {
    {"CPU MHz", "cpu_mhz", S_CONF, T_INT, 0, 300, 25, 0, "0 = the default clock"},
    {"MHz at prompt", "cpu_mhz_idle", S_CONF, T_INT, 0, 300, 25, 0, "slower saves battery (0 = CPU MHz)"},
    {"MHz running", "cpu_mhz_run", S_CONF, T_INT, 0, 300, 25, 0, "while compiling and running (0 = CPU MHz)"},
    {"Program KB", "vm_mem_kb", S_CONF, T_INT, 0, 480, 16, 0, "memory for programs, 0 = all free"},
    {"Stack KB", "vm_stack_kb", S_CONF, T_INT, 4, 128, 4, 0, "programs' stack"},
    {"History lines", "history", S_CONF, T_INT, 4, 200, 4, 0, "commands remembered"},
    {"Save history", "history_save", S_CONF, T_BOOL, 0, 0, 0, 0, "keep it on the SD card"},
    {"Program stats", "show_stats", S_CONF, T_BOOL, 0, 0, 0, 0, "time and memory after each run"},
    {"Prompt", "prompt", S_CONF, T_TEXT, 0, 0, 0, 0, "$p = the current folder"},
    {"Home folder", "home", S_CONF, T_TEXT, 0, 0, 0, 0, "where the shell starts"},
    {"At boot run", "autoexec", S_CONF, T_TEXT, 0, 0, 0, 0, "a command or script run at power-on"},
    {"Script folders", "script_path", S_CONF, T_TEXT, 0, 0, 0, 0, "where NAME runs NAME.sh, e.g. /bin:/scripts"},
    {"Lock PIN", "lock_pin", S_CONF, T_PIN, 0, 0, 0, 0, "asked at power-on, 4-16 characters (empty = off)"},
    {0}
};

static const Item screen[] = {
    {"Colour bits", "lcd_bits", S_CONF, T_CHOICE, 0, 0, 0, "16|18", "16 or 18 bits a pixel (after a restart)"},
    {"Orientation", "lcd_madctl", S_CONF, T_INT, 0, 255, 8, 0, "panel register (0x48 normal)"},
    {"Invert colours", "lcd_invert", S_CONF, T_BOOL, 0, 0, 0, 0, "for panels that show negatives"},
    {"Swap lights", "bl_swap", S_CONF, T_BOOL, 0, 0, 0, 0, "screen and keyboard lights swapped"},
    {0}
};

static const Item wireless[] = {
    {"Join saved Wi-Fi", "autojoin", S_NET, T_BOOL, 0, 0, 0, 0, "join a saved network when needed"},
    {"Join at boot", "boot_join", S_NET, T_BOOL, 0, 0, 0, 0, "connect to a saved network at power-on"},
    {"Web IDE PIN", "httpd_pin", S_NET, T_TEXT, 0, 0, 0, 0, "4-7 digits that stay the same (empty = new each time)"},
    {"Device name", "hostname", S_NET, T_TEXT, 0, 0, 0, 0, "shown to the router"},
    {"Server timeout", "timeout", S_NET, T_INT, 1, 120, 1, 0, "seconds"},
    {"Join timeout", "join_timeout", S_NET, T_INT, 5, 120, 5, 0, "seconds to wait for Wi-Fi"},
    {"Download KB/s", "download_limit", S_NET, T_INT, 0, 8192, 256, 0, "wget speed limit, 0 = none"},
    {"Check HTTPS", "tls_verify", S_NET, T_BOOL, 0, 0, 0, 0, "verify certificates (keep on)"},
    {"Pings", "ping_count", S_NET, T_INT, 1, 100, 1, 0, "sent by ping HOST"},
    {"Web port", "httpd_port", S_NET, T_INT, 1, 65535, 1, 0, "httpd (web files and IDE)"},
    {"Xfer port", "xfer_port", S_NET, T_INT, 1, 65535, 1, 0, "xfer wifi"},
    {"GitHub branch", "github_branch", S_NET, T_TEXT, 0, 0, 0, 0, "for gh: addresses (HEAD = default)"},
    {0}
};

static const Item clock_items[] = {
    {"Network time", "ntp", S_NET, T_BOOL, 0, 0, 0, 0, "set the clock after joining Wi-Fi"},
    {"Sync at boot", "boot_clock", S_NET, T_BOOL, 0, 0, 0, 0, "join Wi-Fi and set the clock at power-on"},
    {"Time server", "ntp_server", S_NET, T_TEXT, 0, 0, 0, 0, "host or host:port"},
    {"Time zone", "timezone", S_NET, T_TEXT, 0, 0, 0, 0, "hours from UTC: -5, +1, +5:30"},
    {"Summer time", "dst", S_NET, T_CHOICE, 0, 0, 0, "none|us|eu", "daylight saving rules"},
    {0}
};

static const Item packages[] = {
    {"Packages from", "pkg_repo", S_NET, T_TEXT, 0, 0, 0, 0, "where pkg finds packages"},
    {"Updates from", "update_url", S_NET, T_TEXT, 0, 0, 0, 0, "where update finds firmware"},
    {"Check at boot", "boot_update", S_NET, T_BOOL, 0, 0, 0, 0, "say at power-on when a new version is out (never installs)"},
    {"Reset everything", "defaults", S_CONF, T_ACTION, 0, 0, 0, 0, "all CalcIDE settings back to the start"},
    {0}
};

static const Page pages[] = {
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

static const char *theme_names[] = {"dos", "classic", "turbo", "green", "amber", "paper", "matrix", "night", 0};
static int theme_idx;

static int nitems(const Item *it) { int n = 0; while (it[n].label) n++; return n; }

static void get(const Item *it, char *out, int cap)
{
    out[0] = 0;
    if (it->type == T_THEME) { snprintf(out, (size_t)cap, "%s", theme_names[theme_idx]); return; }
    if (it->type == T_ACTION) { snprintf(out, (size_t)cap, "Enter"); return; }
    if (it->src == S_NET) netcfg_get(it->key, out, cap);
    else conf_get(it->key, out, cap);
}

static int put(const Item *it, const char *val)
{
    int r;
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
    con_printf(" %-*.*s", cols - 2, cols - 2, msg ? "" : pg->items[sel].src == S_NET ? "saved in " NET_CFG : "saved in " CONF_PATH);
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
    if (it->type == T_PIN) v[0] = 0;       /* type a new one; empty turns it off */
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
            else if (it->type == T_ACTION) {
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

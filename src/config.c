/* config.c - /bin/settings/settings.conf: "key = value" lines, '#' or ';'
 * comments. (Before 0.6 it was /CalcIDE.conf; conf_load moves it.)
 *
 * The file is read at boot and rewritten whenever a setting changes from
 * the shell (color, width, font, cursor, mute, alias, set ...). Unknown keys
 * are ignored so a newer file still boots an older firmware.
 */
#include <stdint.h>
#include "config.h"
#include "vfs.h"
#include "console.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <stdarg.h>
#include <strings.h>

Config g_conf;

static const char *cnames[16] = {
    "black", "red", "green", "brown", "blue", "magenta", "cyan", "lightgray",
    "darkgray", "lightred", "lightgreen", "yellow", "lightblue", "lightmagenta", "lightcyan", "white"
};

const char *conf_color_name(int c) { return (c >= 0 && c < 16) ? cnames[c] : "?"; }

int conf_is_break(int k)
{
    switch (g_conf.break_key) {
    case BREAK_CTRLC: return k == KEY_CTRL('c');
    case BREAK_BRK: return k == KEY_BREAK;
    case BREAK_ESC: return k == KEY_ESC;
    default: return k == KEY_CTRL('c') || k == KEY_BREAK;
    }
}

const char *conf_break_name(int b)
{
    static const char *bk[] = {"both", "ctrlc", "brk", "esc"};
    return (b >= 0 && b < 4) ? bk[b] : "both";
}

int conf_color(const char *s)
{
    int i;
    char *e;
    long v;
    if (!s || !*s) return -1;
    for (i = 0; i < 16; i++) if (strcasecmp(s, cnames[i]) == 0) return i;
    if (strcasecmp(s, "gray") == 0 || strcasecmp(s, "grey") == 0) return 7;
    if (strcasecmp(s, "yellowdark") == 0 || strcasecmp(s, "darkyellow") == 0) return 3;
    if (strcasecmp(s, "darkgrey") == 0) return 8;
    v = strtol(s, &e, 0);
    if (*e == 0 && v >= 0 && v < 16) return (int)v;
    return -1;
}

void conf_defaults(void)
{
    memset(&g_conf, 0, sizeof g_conf);
    g_conf.width = 40;
    g_conf.font = 0;
    g_conf.fg = 7;  g_conf.bg = 0;           /* DOS: light gray on black */
    g_conf.ed_fg = 15; g_conf.ed_bg = 4;     /* white on blue, like Turbo C */
    g_conf.ed_kw = 11;                       /* yellow */
    g_conf.ed_type = 14;                     /* light cyan */
    g_conf.ed_str = 10;                      /* light green */
    g_conf.ed_com = 7;                       /* light gray */
    g_conf.ed_num = 13;                      /* light magenta */
    g_conf.ed_pre = 9;                       /* light red */
    g_conf.ed_lnum = 6;                      /* cyan */
    g_conf.ed_status_fg = 0;
    g_conf.ed_status_bg = 6;
    g_conf.ed_sel = 3;
    g_conf.syntax = 1;
    g_conf.line_numbers = 1;
    g_conf.tabsize = 4;
    g_conf.autoindent = 1;
    g_conf.cursor = 1;
    g_conf.cursor_style = 0;
    g_conf.mute = 0;
    g_conf.volume = 100;
    g_conf.backlight = 200;
    g_conf.kbd_light = 64;
    g_conf.cpu_mhz = 0;
    g_conf.vm_mem_kb = 0;                    /* 0 = auto: all free memory */
    g_conf.vm_stack_kb = 32;
    g_conf.wifi_reserve_kb = 96;
    g_conf.wifi_off_reserve_kb = 16;
    g_conf.code_cache_kb = 256;
    g_conf.history = 32;
    g_conf.click = 0;
    g_conf.lcd_bits = 16;
    g_conf.lcd_madctl = 0x48;
    g_conf.lcd_invert = 1;
    g_conf.bl_swap = 0;
    g_conf.cpu_mhz_idle = 0;
    g_conf.cpu_mhz_run = 0;
    g_conf.splash = 1;
    g_conf.splash_ms = 3000;
    g_conf.break_key = BREAK_BOTH;
    g_conf.show_stats = 0;
    g_conf.auto_close = 1;
    g_conf.live_check = 1;
    g_conf.i2c_sda = 4;
    g_conf.i2c_scl = 5;
    g_conf.i2c_khz = 100;
    g_conf.fmt_save = 0;
    g_conf.max_files = 4;
    g_conf.history_save = 1;
    g_conf.click_hz = 2000;
    g_conf.click_ms = 2;
    g_conf.repeat_delay = 500;
    g_conf.repeat_rate = 12;
    strcpy(g_conf.script_path, "/bin");
    g_conf.splash_image[0] = 0;
    strcpy(g_conf.prompt, "$p> ");
    strcpy(g_conf.home, "/");
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

typedef struct { const char *key; int *ip; int lo, hi; int color; } IntKey;

static IntKey ikeys[] = {
    {"width", &g_conf.width, 40, 64, 0},
    {"font", &g_conf.font, 0, 1, 0},
    {"fg", &g_conf.fg, 0, 15, 1},
    {"bg", &g_conf.bg, 0, 15, 1},
    {"editor_fg", &g_conf.ed_fg, 0, 15, 1},
    {"editor_bg", &g_conf.ed_bg, 0, 15, 1},
    {"keyword_color", &g_conf.ed_kw, 0, 15, 1},
    {"type_color", &g_conf.ed_type, 0, 15, 1},
    {"string_color", &g_conf.ed_str, 0, 15, 1},
    {"comment_color", &g_conf.ed_com, 0, 15, 1},
    {"number_color", &g_conf.ed_num, 0, 15, 1},
    {"preproc_color", &g_conf.ed_pre, 0, 15, 1},
    {"linenum_color", &g_conf.ed_lnum, 0, 15, 1},
    {"status_fg", &g_conf.ed_status_fg, 0, 15, 1},
    {"status_bg", &g_conf.ed_status_bg, 0, 15, 1},
    {"match_color", &g_conf.ed_sel, 0, 15, 1},
    {"syntax", &g_conf.syntax, 0, 1, 0},
    {"line_numbers", &g_conf.line_numbers, 0, 1, 0},
    {"tabsize", &g_conf.tabsize, 1, 8, 0},
    {"autoindent", &g_conf.autoindent, 0, 1, 0},
    {"cursor", &g_conf.cursor, 0, 1, 0},
    {"cursor_style", &g_conf.cursor_style, 0, 1, 0},
    {"mute", &g_conf.mute, 0, 1, 0},
    {"volume", &g_conf.volume, 0, 100, 0},
    {"backlight", &g_conf.backlight, 0, 255, 0},
    {"kbd_backlight", &g_conf.kbd_light, 0, 255, 0},
    {"cpu_mhz", &g_conf.cpu_mhz, 0, 300, 0},
    {"vm_mem_kb", &g_conf.vm_mem_kb, 0, 480, 0},
    {"vm_stack_kb", &g_conf.vm_stack_kb, 4, 128, 0},
    {"wifi_reserve_kb", &g_conf.wifi_reserve_kb, 16, 256, 0},
    {"wifi_off_reserve_kb", &g_conf.wifi_off_reserve_kb, 8, 256, 0},
    {"code_cache_kb", &g_conf.code_cache_kb, 0, 1024, 0},
    {"history", &g_conf.history, 4, 200, 0},
    {"key_click", &g_conf.click, 0, 1, 0},
    {"lcd_bits", &g_conf.lcd_bits, 16, 18, 0},
    {"lcd_madctl", &g_conf.lcd_madctl, 0, 255, 0},
    {"lcd_invert", &g_conf.lcd_invert, 0, 1, 0},
    {"bl_swap", &g_conf.bl_swap, 0, 1, 0},
    {"cpu_mhz_idle", &g_conf.cpu_mhz_idle, 0, 300, 0},
    {"cpu_mhz_run", &g_conf.cpu_mhz_run, 0, 300, 0},
    {"splash", &g_conf.splash, 0, 1, 0},
    {"splash_ms", &g_conf.splash_ms, 0, 30000, 0},
    {"show_stats", &g_conf.show_stats, 0, 1, 0},
    {"auto_close", &g_conf.auto_close, 0, 1, 0},
    {"live_check", &g_conf.live_check, 0, 1, 0},
    {"i2c_sda", &g_conf.i2c_sda, 0, 28, 0},
    {"i2c_scl", &g_conf.i2c_scl, 1, 29, 0},
    {"i2c_khz", &g_conf.i2c_khz, 10, 1000, 0},
    {"fmt_save", &g_conf.fmt_save, 0, 1, 0},
    {"max_files", &g_conf.max_files, 1, 8, 0},
    {"history_save", &g_conf.history_save, 0, 1, 0},
    {"key_click_hz", &g_conf.click_hz, 200, 8000, 0},
    {"key_click_ms", &g_conf.click_ms, 1, 20, 0},
    {"key_repeat_delay", &g_conf.repeat_delay, 0, 2000, 0},
    {"key_repeat_rate", &g_conf.repeat_rate, 1, 40, 0},
    {0, 0, 0, 0, 0}
};

static int parse_bool(const char *v, int *out)
{
    if (!strcasecmp(v, "on") || !strcasecmp(v, "yes") || !strcasecmp(v, "true")) { *out = 1; return 1; }
    if (!strcasecmp(v, "off") || !strcasecmp(v, "no") || !strcasecmp(v, "false")) { *out = 0; return 1; }
    return 0;
}

/* the lock PIN is kept as a hash, so the file does not show it */
static void pin_hash(const char *pin, char *out)
{
    uint32_t h = 2166136261u;
    int round;
    const char *p;
    for (round = 0; round < 2000; round++) {
        for (p = "calcide-lock:"; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
        for (p = pin; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
        h ^= h >> 15;
    }
    snprintf(out, 12, "%08lx", (unsigned long)h);
}

int conf_pin_ok(const char *pin)
{
    char h[12];
    if (!g_conf.lock_hash[0]) return 1;
    pin_hash(pin, h);
    return !strcmp(h, g_conf.lock_hash);
}

int conf_set(const char *key, const char *val)
{
    int i, v;
    char *e;
    if (strncasecmp(key, "alias.", 6) == 0) return alias_set(key + 6, val) >= 0;
    if (!strcasecmp(key, "prompt")) { snprintf(g_conf.prompt, sizeof g_conf.prompt, "%s", val); return 1; }
    if (!strcasecmp(key, "autoexec")) { snprintf(g_conf.autoexec, sizeof g_conf.autoexec, "%s", val); return 1; }
    if (!strcasecmp(key, "home")) { snprintf(g_conf.home, sizeof g_conf.home, "%s", val); return 1; }
    if (!strcasecmp(key, "splash_image")) { snprintf(g_conf.splash_image, sizeof g_conf.splash_image, "%s", val); return 1; }
    if (!strcasecmp(key, "script_path")) { snprintf(g_conf.script_path, sizeof g_conf.script_path, "%s", val); return 1; }
    if (!strcasecmp(key, "lock_hash")) { snprintf(g_conf.lock_hash, sizeof g_conf.lock_hash, "%s", val); return 1; }
    if (!strcasecmp(key, "lock_pin")) {
        if (!*val || !strcasecmp(val, "off")) { g_conf.lock_hash[0] = 0; return 1; }
        if (strlen(val) < 4 || strlen(val) > 16) return -1;
        pin_hash(val, g_conf.lock_hash);
        return 1;
    }
    if (!strcasecmp(key, "break_key")) {
        static const char *bk[] = {"both", "ctrlc", "brk", "esc"};
        for (i = 0; i < 4; i++) if (!strcasecmp(val, bk[i])) { g_conf.break_key = i; return 1; }
        return -1;
    }
    for (i = 0; ikeys[i].key; i++) {
        if (strcasecmp(key, ikeys[i].key) != 0) continue;
        if (ikeys[i].color && (v = conf_color(val)) >= 0) { *ikeys[i].ip = v; return 1; }
        if (parse_bool(val, &v)) { *ikeys[i].ip = clamp(v, ikeys[i].lo, ikeys[i].hi); return 1; }
        v = (int)strtol(val, &e, 0);
        if (e == val) return -1;
        if (ikeys[i].ip == &g_conf.width) v = (v >= 64) ? 64 : 40;
        *ikeys[i].ip = clamp(v, ikeys[i].lo, ikeys[i].hi);
        return 1;
    }
    return 0;
}

static char *trim(char *s)
{
    char *e;
    while (isspace((unsigned char)*s)) s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

int conf_load(void)
{
    int len, moved = 0;
    char *txt = vfs_load(CONF_PATH, &len, 0);
    char *line, *next;
    if (!txt && (txt = vfs_load(CONF_OLD, &len, 0)) != 0) moved = 1;   /* 0.5 and older */
    if (!txt) return 0;
    for (line = txt; line && *line; line = next) {
        char *eq, *k, *v;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        line = trim(line);
        if (!*line || *line == '#' || *line == ';' || *line == '[') continue;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        k = trim(line);
        v = trim(eq + 1);
        if (*v == '"' && v[strlen(v) - 1] == '"' && strlen(v) >= 2) { v[strlen(v) - 1] = 0; v++; }
        conf_set(k, v);
    }
    free(txt);
    g_conf.font = g_conf.width == 64 ? 1 : 0;
    if (moved && conf_save()) vfs_remove(CONF_OLD);
    return 1;
}

int conf_get(const char *key, char *out, int cap)
{
    int i;
    if (!strcasecmp(key, "prompt")) { snprintf(out, (size_t)cap, "%s", g_conf.prompt); return 1; }
    if (!strcasecmp(key, "autoexec")) { snprintf(out, (size_t)cap, "%s", g_conf.autoexec); return 1; }
    if (!strcasecmp(key, "home")) { snprintf(out, (size_t)cap, "%s", g_conf.home); return 1; }
    if (!strcasecmp(key, "splash_image")) { snprintf(out, (size_t)cap, "%s", g_conf.splash_image); return 1; }
    if (!strcasecmp(key, "script_path")) { snprintf(out, (size_t)cap, "%s", g_conf.script_path); return 1; }
    if (!strcasecmp(key, "lock_pin")) { snprintf(out, (size_t)cap, "%s", g_conf.lock_hash[0] ? "on" : ""); return 1; }
    if (!strcasecmp(key, "break_key")) { snprintf(out, (size_t)cap, "%s", conf_break_name(g_conf.break_key)); return 1; }
    for (i = 0; ikeys[i].key; i++) {
        if (strcasecmp(key, ikeys[i].key)) continue;
        if (ikeys[i].color) snprintf(out, (size_t)cap, "%s", conf_color_name(*ikeys[i].ip));
        else snprintf(out, (size_t)cap, "%d", *ikeys[i].ip);
        return 1;
    }
    return 0;
}

/* the i-th setting as "KEY<TAB>VALUE<TAB>KIND" for the settings package;
 * KIND is "int LO HI", "color" or "text". 0 past the last one. */
/* the i-th setting as "key<TAB>value<TAB>kind<TAB>default" */
int conf_key(int i, char *out, int cap)
{
    static const char *const texts[] = {"prompt", "home", "autoexec", "splash_image", "break_key", "script_path", "lock_pin", 0};
    char v[100], d[100];
    int n, r = 1;
    Config *keep;
    for (n = 0; ikeys[n].key; n++) ;
    if (i < 0) return 0;
    if (i >= n && !texts[i - n]) return 0;
    if (!(keep = (Config *)malloc(sizeof(Config)))) return 0;
    if (i < n) {
        int cur = *ikeys[i].ip, def;
        *keep = g_conf;
        conf_defaults();
        def = *ikeys[i].ip;
        g_conf = *keep;
        if (ikeys[i].color) {
            snprintf(d, sizeof d, "%s", conf_color_name(def));
            snprintf(out, (size_t)cap, "%s\t%s\tcolor\t%s", ikeys[i].key, conf_color_name(cur), d);
        } else snprintf(out, (size_t)cap, "%s\t%d\tint %d %d\t%d", ikeys[i].key, cur, ikeys[i].lo, ikeys[i].hi, def);
    } else {
        const char *k = texts[i - n];
        conf_get(k, v, sizeof v);
        *keep = g_conf;
        conf_defaults();
        if (!conf_get(k, d, sizeof d)) d[0] = 0;
        g_conf = *keep;
        if (!strcmp(k, "lock_pin")) d[0] = 0;
        snprintf(out, (size_t)cap, "%s\t%s\ttext\t%s", k, v, d);
    }
    free(keep);
    return r;
}

static void emit(char **p, char *end, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(*p, (size_t)(end - *p), fmt, ap);
    va_end(ap);
    if (n > 0) *p += (n < end - *p) ? n : (end - *p - 1);
}

int conf_save(void)
{
    char *buf, *p, *end;
    int i, ok;
    if (!vfs_mounted()) return 0;
    vfs_mkdirs(CONF_DIR);
    buf = (char *)malloc(6144);
    if (!buf) return 0;
    p = buf;
    end = buf + 6144;
    emit(&p, end, "# CalcIDE settings - change them with the 'settings' app, or 'set KEY VALUE'\n");
    emit(&p, end, "# Written by CalcIDE; you may also edit it. Colours: 0-15 or names\n");
    emit(&p, end, "# (black red green brown blue magenta cyan lightgray darkgray\n");
    emit(&p, end, "#  lightred lightgreen yellow lightblue lightmagenta lightcyan white)\n\n");
    for (i = 0; ikeys[i].key; i++) {
        if (ikeys[i].color) emit(&p, end, "%s = %s\n", ikeys[i].key, conf_color_name(*ikeys[i].ip));
        else if (ikeys[i].ip == &g_conf.lcd_madctl) emit(&p, end, "%s = 0x%02X\n", ikeys[i].key, *ikeys[i].ip);
        else emit(&p, end, "%s = %d\n", ikeys[i].key, *ikeys[i].ip);
    }
    emit(&p, end, "prompt = \"%s\"\n", g_conf.prompt);
    emit(&p, end, "home = %s\n", g_conf.home);
    emit(&p, end, "autoexec = %s\n", g_conf.autoexec);
    emit(&p, end, "splash_image = %s\n", g_conf.splash_image);
    emit(&p, end, "break_key = %s\n", conf_break_name(g_conf.break_key));
    emit(&p, end, "script_path = %s\n", g_conf.script_path);
    if (g_conf.lock_hash[0]) emit(&p, end, "lock_hash = %s\n", g_conf.lock_hash);
    for (i = 0; i < CONF_MAX_ALIAS; i++)
        if (g_conf.alias_name[i][0]) emit(&p, end, "alias.%s = %s\n", g_conf.alias_name[i], g_conf.alias_cmd[i]);
    ok = vfs_save(CONF_PATH, buf, (int)(p - buf));
    free(buf);
    return ok;
}

void conf_print(void)
{
    int i;
    for (i = 0; ikeys[i].key; i++) {
        if (ikeys[i].color) con_printf("%-14s %s\n", ikeys[i].key, conf_color_name(*ikeys[i].ip));
        else con_printf("%-14s %d\n", ikeys[i].key, *ikeys[i].ip);
    }
    con_printf("%-14s \"%s\"\n", "prompt", g_conf.prompt);
    con_printf("%-14s %s\n", "home", g_conf.home);
    con_printf("%-14s %s\n", "autoexec", g_conf.autoexec);
    con_printf("%-14s %s\n", "splash_image", g_conf.splash_image[0] ? g_conf.splash_image : "(logo)");
    con_printf("%-14s %s\n", "break_key", conf_break_name(g_conf.break_key));
    con_printf("%-14s %s\n", "script_path", g_conf.script_path);
    con_printf("%-14s %s\n", "lock_pin", g_conf.lock_hash[0] ? "on" : "off");
}

const char *alias_find(const char *name)
{
    int i;
    for (i = 0; i < CONF_MAX_ALIAS; i++)
        if (g_conf.alias_name[i][0] && strcasecmp(g_conf.alias_name[i], name) == 0) return g_conf.alias_cmd[i];
    return 0;
}

int alias_set(const char *name, const char *cmd)
{
    int i, fr = -1;
    if (!name[0] || strlen(name) >= sizeof g_conf.alias_name[0]) return -1;
    for (i = 0; i < CONF_MAX_ALIAS; i++) {
        if (g_conf.alias_name[i][0] && strcasecmp(g_conf.alias_name[i], name) == 0) {
            if (!cmd || !cmd[0]) { g_conf.alias_name[i][0] = 0; return 0; }
            snprintf(g_conf.alias_cmd[i], sizeof g_conf.alias_cmd[i], "%s", cmd);
            return i;
        }
        if (!g_conf.alias_name[i][0] && fr < 0) fr = i;
    }
    if (!cmd || !cmd[0]) return 0;
    if (fr < 0) return -1;
    snprintf(g_conf.alias_name[fr], sizeof g_conf.alias_name[fr], "%s", name);
    snprintf(g_conf.alias_cmd[fr], sizeof g_conf.alias_cmd[fr], "%s", cmd);
    return fr;
}

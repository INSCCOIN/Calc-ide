/* mcmd.c - `mcmd`: the DOS environment (package mcmd).
 *
 *   mcmd             start DOS (FreeDOS kernel + FreeCOM) on drive C:
 *   mcmd status      PSRAM, memory, drive and display settings
 *   mcmd setup       copy the FreeDOS system files into the C: folder again
 *   mcmd test        test the PSRAM
 *   mcmd reset       the package's settings back to their defaults
 *
 * Only on the RP2350 (and the PC build); the module stays inert until the
 * package is installed. While it runs it owns the screen and keyboard;
 * Ctrl+Esc (or MCMD EXIT in DOS) saves C: back to its folder and returns.
 */
#include "mcmd.h"
#include "hal.h"
#include "console.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

McmdCfg mc_cfg;

#if !MCMD_ENABLED

int c_mcmd(int argc, char **argv)
{
    (void)argc; (void)argv;
    con_printf("mcmd: MCMD needs an RP2350 (Pico 2 or Pico 2 W) and its PSRAM;\n"
               "  this is an %s, so the DOS environment is not available.\n", hal_chip());
    return 1;
}
void mcmd_status(void (*out)(const char *, void *), void *ctx) { out("MCMD needs an RP2350", ctx); }
int mcmd_info(const char *key, char *out, int cap) { (void)key; snprintf(out, (size_t)cap, "needs an RP2350"); return 1; }
int mcmd_action(const char *key, char *msg, int cap) { (void)key; snprintf(msg, (size_t)cap, "MCMD needs an RP2350"); return 0; }

#else

#ifndef PICO_BUILD
int hal_input_done(void);           /* hal_posix.c: scripted input used up */
void hal_end_wait(void);
#endif

static int installed(void)
{
    int isdir = 0;
    return vfs_mounted() && vfs_stat(MCMD_PKG, &isdir, 0) && isdir;
}

static uint32_t last_dos_free;      /* paragraphs, as MCMD.COM last saw them */
static int running;

/* ---- settings: /bin/settings/mcmd.cfg, "key value" lines ---- */
static int cfg_get(const char *key, char *out, int cap)
{
    char *t = vfs_load(MCMD_CFG, 0, 0), *line, *next;
    size_t kl = strlen(key);
    int found = 0;
    if (!t) return 0;
    for (line = t; line && *line && !found; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (!strncmp(line, key, kl) && (line[kl] == ' ' || line[kl] == '\t')) {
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

void mcmd_load_cfg(void)
{
    char v[128];
    memset(&mc_cfg, 0, sizeof mc_cfg);
    mc_cfg.psram_kb = 256;
    mc_cfg.cache_kb = 64;
    snprintf(mc_cfg.folder, sizeof mc_cfg.folder, "/dos");
    if (cfg_get("psram_kb", v, sizeof v)) mc_cfg.psram_kb = atoi(v);
    if (mc_cfg.psram_kb < 128) mc_cfg.psram_kb = 128;
    if (mc_cfg.psram_kb > 512) mc_cfg.psram_kb = 512;
    mc_cfg.psram_kb = (mc_cfg.psram_kb + 63) / 64 * 64;
    if (cfg_get("cache_kb", v, sizeof v)) mc_cfg.cache_kb = atoi(v);
    if (mc_cfg.cache_kb < 0) mc_cfg.cache_kb = 0;
    if (mc_cfg.cache_kb > 256) mc_cfg.cache_kb = 256;
    if (cfg_get("folder", v, sizeof v) && v[0] == '/') {
        size_t l = strlen(v);
        while (l > 1 && v[l - 1] == '/') v[--l] = 0;
        snprintf(mc_cfg.folder, sizeof mc_cfg.folder, "%s", v);
    }
    if (cfg_get("wide", v, sizeof v)) mc_cfg.wide = !strcasecmp(v, "pan");
    if (cfg_get("speed", v, sizeof v)) mc_cfg.speed = (int)(atof(v) * 1000);
}

/* ---- the key map ---- */
#define K_EXIT 0xFFFF
#define K_PANL 0xFFFE
#define K_PANR 0xFFFD
typedef struct { uint16_t key; uint16_t code; } KeyMap;     /* code: scan << 8 | ascii */
static KeyMap kmap[64];
static int nkmap;

static const char *const kmap_names[] = {
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10",
    "ESC", "UP", "DOWN", "LEFT", "RIGHT", "HOME", "END", "PGUP", "PGDN", "INS", "DEL",
    "BREAK", "TAB", "ENTER", "BKSP", "SPACE", "SUP", "SDOWN", "SLEFT", "SRIGHT", 0
};
static const uint16_t kmap_codes[] = {
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
    KEY_ESC, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN, KEY_INS, KEY_DEL,
    KEY_BREAK, '\t', '\r', '\b', ' ', KEY_SUP, KEY_SDOWN, KEY_SLEFT, KEY_SRIGHT
};

/* scan codes of the US layout for ASCII 32..126 (unshifted / shifted share one) */
static const uint8_t ascii_scan[95] = {
    0x39, 0x02, 0x28, 0x04, 0x05, 0x06, 0x08, 0x28, 0x0A, 0x0B, 0x09, 0x0D, 0x33, 0x0C, 0x34, 0x35, /*  !"#$%&'()*+,-./ */
    0x0B, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x27, 0x27, 0x33, 0x0D, 0x34, 0x35, /* 0-9:;<=>? */
    0x03, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, /* @A-O */
    0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x1A, 0x2B, 0x1B, 0x07, 0x0C, /* P-Z[\]^_ */
    0x29, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, /* `a-o */
    0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x1A, 0x2B, 0x1B, 0x29        /* p-z{|}~ */
};

/* the built-in mapping: a PicoCalc key to scan << 8 | ascii, 0 = none */
static uint16_t default_key(int k, int mods)
{
    int alt = (mods & 4) != 0;
    if (k >= 32 && k < 127) {
        uint8_t sc = ascii_scan[k - 32];
        if (alt && isalnum(k)) return (uint16_t)(isdigit(k) ? (sc + 0x76) << 8 : sc << 8);
        return (uint16_t)(sc << 8 | k);
    }
    if (k >= 1 && k <= 26 && k != '\t' && k != '\r' && k != '\n' && k != '\b')
        return (uint16_t)(ascii_scan['a' + k - 1 - 32] << 8 | k);
    switch (k) {
    case '\r': case '\n': return 0x1C0D;
    case '\b': case 127: return 0x0E08;
    case '\t': return 0x0F09;
    case KEY_ESC: return 0x011B;
    case KEY_UP: case KEY_SUP: return 0x4800;
    case KEY_DOWN: case KEY_SDOWN: return 0x5000;
    case KEY_LEFT: return 0x4B00;
    case KEY_RIGHT: return 0x4D00;
    case KEY_SLEFT: return mc_cfg.wide ? K_PANL : 0x4B00;
    case KEY_SRIGHT: return mc_cfg.wide ? K_PANR : 0x4D00;
    case KEY_HOME: case KEY_CHOME: return 0x4700;
    case KEY_END: case KEY_CEND: return 0x4F00;
    case KEY_PGUP: return 0x4900;
    case KEY_PGDN: return 0x5100;
    case KEY_INS: return 0x5200;
    case KEY_DEL: return 0x5300;
    case KEY_BREAK: return 0x4600;                   /* Ctrl+Break */
    }
    if (k >= KEY_F1 && k <= KEY_F10) {
        int n = k - KEY_F1;
        if (alt) return (uint16_t)((0x68 + n) << 8);
        if (mods & 8) return (uint16_t)((0x5E + n) << 8);
        if (mods & 3) return (uint16_t)((0x54 + n) << 8);
        return (uint16_t)((0x3B + n) << 8);
    }
    return 0;
}

/* /bin/settings/mcmd.keys: "KEY SCAN ASCII" (hex), or "KEY exit|panleft|panright" */
static void load_keymap(void)
{
    char *t = vfs_load(MCMD_KEYMAP, 0, 0), *line, *next;
    nkmap = 0;
    if (!t) return;
    for (line = t; line && *line && nkmap < 64; line = next) {
        char a[16], b[16], c[16];
        int n, key = -1, i;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        if (*line == '#' || !*line) continue;
        n = sscanf(line, "%15s %15s %15s", a, b, c);
        if (n < 2) continue;
        if (strlen(a) == 1) key = (unsigned char)a[0];
        else if (!strncasecmp(a, "0x", 2)) key = (int)strtol(a, 0, 16);
        else for (i = 0; kmap_names[i]; i++) if (!strcasecmp(a, kmap_names[i])) key = kmap_codes[i];
        if (key < 0) continue;
        kmap[nkmap].key = (uint16_t)key;
        if (!strcasecmp(b, "exit")) kmap[nkmap].code = K_EXIT;
        else if (!strcasecmp(b, "panleft")) kmap[nkmap].code = K_PANL;
        else if (!strcasecmp(b, "panright")) kmap[nkmap].code = K_PANR;
        else if (n == 3) kmap[nkmap].code = (uint16_t)(strtol(b, 0, 16) << 8 | (strtol(c, 0, 16) & 0xFF));
        else continue;
        nkmap++;
    }
    free(t);
}

static int exit_after;     /* an exit key typed after keys DOS has not read yet */

static void key_in(int k)
{
    int mods = hal_modifiers(), i;
    uint16_t code = 0;
    if (k == KEY_ESC && (mods & 8)) { mc_quit = 1; return; }        /* Ctrl+Esc */
    for (i = 0; i < nkmap; i++) if (kmap[i].key == k) { code = kmap[i].code; break; }
    if (!code) code = default_key(k, mods);
    if (code == K_EXIT) { if (mc_keys_waiting) exit_after = 1; else mc_quit = 1; return; }
    if (code == K_PANL || code == K_PANR) { video_pan(code == K_PANL ? -1 : 1); return; }
    if (code) bios_key(code >> 8, code & 0xFF);
}

/* ---- status ---- */
static void put_line(void (*out)(const char *, void *), void *ctx, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
#include <stdarg.h>
static void put_line(void (*out)(const char *, void *), void *ctx, const char *fmt, ...)
{
    char b[120];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    out(b, ctx);
}

void mcmd_status(void (*out)(const char *, void *), void *ctx)
{
    char err[100], d[160];
    int ok;
    if (!running) mcmd_load_cfg();
    ok = running || psram_init(err, sizeof err);
    put_line(out, ctx, "MCMD %s - DOS environment (FreeDOS kernel + FreeCOM)", MCMD_VERSION);
    if (ok) put_line(out, ctx, "PSRAM      %lu KB found (%s)", (unsigned long)(psram_size() / 1024), psram_kind());
    else put_line(out, ctx, "PSRAM      not found: %s", err);
    put_line(out, ctx, "Guest RAM  %d KB of PSRAM claimed (setting: 128-512 KB)", running ? (int)(gmem_ram / 1024) : mc_cfg.psram_kb);
    if (running) put_line(out, ctx, "Disk maps  %lu KB of PSRAM (FAT, root, names)", (unsigned long)(vdisk_meta_bytes() / 1024));
    if (mc_cfg.cache_kb) {
        if (running && gmem_hits + gmem_misses)
            put_line(out, ctx, "Cache      %d KB SRAM, %lu%% hits", mc_cfg.cache_kb,
                     (unsigned long)((uint64_t)gmem_hits * 100 / (gmem_hits + gmem_misses)));
        else put_line(out, ctx, "Cache      %d KB SRAM", mc_cfg.cache_kb);
    } else put_line(out, ctx, "Cache      off: every access goes to the PSRAM");
    if (last_dos_free) put_line(out, ctx, "DOS free   %lu KB conventional%s", (unsigned long)(last_dos_free * 16 / 1024), running ? "" : " (last seen)");
    else put_line(out, ctx, "DOS free   (shown once DOS has run MCMD.COM)");
    if (running) { vdisk_info(d, sizeof d); put_line(out, ctx, "%s", d); }
    else put_line(out, ctx, "C:         %s", mc_cfg.folder);
    put_line(out, ctx, "Display    80 columns: %s; 40 columns: 8px font", mc_cfg.wide ? "40-column window that pans" : "narrow 4px font");
    if (mc_cfg.speed) put_line(out, ctx, "Speed      held to about %d.%02d MHz", mc_cfg.speed / 1000, mc_cfg.speed % 1000 / 10);
    else put_line(out, ctx, "Speed      full");
}

static void out_con(const char *s, void *ctx) { (void)ctx; con_printf("%s\n", s); }

typedef struct { uint32_t addr; int left; } GuestBuf;
static void out_guest(const char *s, void *ctx)
{
    GuestBuf *g = (GuestBuf *)ctx;
    int n = (int)strlen(s);
    if (g->left < n + 3) return;
    gmem_write(g->addr, s, n);
    gmem_write(g->addr + (uint32_t)n, "\r\n", 2);
    g->addr += (uint32_t)n + 2;
    g->left -= n + 2;
}

/* INT E0h from MCMD.COM: AH=0 check (AX='MC'), AH=1 status text to ES:DI
 * (CX bytes, ends with '$'; BX = DOS's free paragraphs), AH=2 leave,
 * AH=4 AL=0/1 the 80-column display (narrow / pan) */
void mcmd_guest_call(void)
{
    switch (AH_) {
    case 0: cpu.r[AX] = 0x4D43; cpu.r[BX] = 0x0100; break;
    case 1: {
        GuestBuf g;
        g.addr = ((uint32_t)cpu.s[ES] << 4) + cpu.r[DI];
        g.left = cpu.r[CX];
        last_dos_free = cpu.r[BX];
        mcmd_status(out_guest, &g);
        if (g.left > 0) gmem_wb(g.addr, '$');
        break;
    }
    case 2: mc_quit = 1; break;
    case 4: mc_cfg.wide = AL_ & 1; video_mode(bios_mode()); video_refresh(1); break;
    }
}

/* ---- setup: the FreeDOS files into the C: folder ---- */
static int copy_in(const char *from, const char *to, int keep)
{
    char a[VFS_PATH], b[VFS_PATH];
    snprintf(a, sizeof a, MCMD_PKG "/dos/%s", from);
    snprintf(b, sizeof b, "%s/%s", mc_cfg.folder, to);
    if (keep && vfs_stat(b, 0, 0)) return 1;
    if (!vfs_stat(a, 0, 0)) return 0;
    return vfs_copy(a, b);
}

static int setup(int force, char *msg, int cap)
{
    char p[VFS_PATH];
    static const char *const sys[][2] = {
        {"KERNL86.SYS", "KERNEL.SYS"}, {"COMMAND.COM", "COMMAND.COM"},
        {"MCMD.COM", "MCMD/MCMD.COM"}, {"MCMD.ASM", "MCMD/MCMD.ASM"},
        {"COPYING", "MCMD/COPYING"}, {"SOURCES.TXT", "MCMD/SOURCES.TXT"}, {0, 0}
    };
    int i, bad = 0;
    snprintf(p, sizeof p, "%s/KERNEL.SYS", mc_cfg.folder);
    if (!force && vfs_stat(p, 0, 0)) return 1;
    if (!vfs_mkdirs(mc_cfg.folder)) { snprintf(msg, (size_t)cap, "cannot make %s: %s", mc_cfg.folder, vfs_error()); return 0; }
    snprintf(p, sizeof p, "%s/MCMD", mc_cfg.folder);
    vfs_mkdirs(p);
    for (i = 0; sys[i][0]; i++) if (!copy_in(sys[i][0], sys[i][1], 0)) bad++;
    copy_in("FDCONFIG.SYS", "FDCONFIG.SYS", 1);           /* the user's own stay */
    copy_in("AUTOEXEC.BAT", "AUTOEXEC.BAT", 1);
    if (!vfs_stat(MCMD_KEYMAP, 0, 0)) { vfs_mkdirs("/bin/settings"); vfs_copy(MCMD_PKG "/mcmd.keys", MCMD_KEYMAP); }
    if (bad) snprintf(msg, (size_t)cap, "%d system files are missing from " MCMD_PKG "/dos (pkg install mcmd again)", bad);
    else snprintf(msg, (size_t)cap, "FreeDOS system files copied to %s", mc_cfg.folder);
    return bad == 0;
}

/* ---- the run loop ---- */
static int run(void)
{
    char err[160];
    uint32_t meta_kb;
    uint64_t t0, last_poll = 0, last_draw = 0, idle_since = 0;
    int rc = 0;
    mcmd_load_cfg();
    load_keymap();
    if (!psram_init(err, sizeof err)) { con_printf("mcmd: %s\n", err); return 1; }
    if (!setup(0, err, sizeof err)) { con_printf("mcmd: %s\n", err); return 1; }
    if (!gmem_init((uint32_t)mc_cfg.psram_kb * 1024u, mc_cfg.cache_kb, err, sizeof err)) { con_printf("mcmd: %s\n", err); return 1; }
    gmem_xms_base = gmem_ram; gmem_xms_size = 0;
    gmem_meta_base = gmem_ram;
    con_printf("mcmd: reading %s ...\n", mc_cfg.folder);
    con_flush();
    if (!vdisk_mount(mc_cfg.folder, err, sizeof err)) { con_printf("mcmd: %s\n", err); gmem_done(); return 1; }
    meta_kb = vdisk_meta_bytes() / 1024;
    (void)meta_kb;
    running = 1;
    mc_quit = 0;
    exit_after = 0;
    video_init();
    bios_init();
    if (bios_boot(err, sizeof err)) {
        running = 0;
        vdisk_unmount(); gmem_done(); video_done();
        con_invalidate(); con_clear();
        con_printf("mcmd: %s\n", err);
        return 1;
    }
    t0 = hal_micros();
    {
        uint64_t ips = mc_cfg.speed ? (uint64_t)mc_cfg.speed * 1000u / 12u : 0;    /* ~12 clocks an instruction */
        uint32_t icount0 = cpu.icount;
        while (!mc_quit) {
            uint64_t now;
            int k;
            if (cpu.halted) {
                int v = (cpu.flags & F_IF) ? bios_irq_pending() : -1;
                if (v >= 0) cpu_irq(v);
                else hal_sleep_ms(1);
            } else cpu_run(2000);
            bios_poll();
            now = hal_micros();
            if (now - last_poll >= 10000 || cpu.halted) {
                last_poll = now;
                if (exit_after) { if (!mc_keys_waiting) mc_quit = 1; }
                else while (!exit_after && bios_key_room() >= 4 && (k = hal_key()) >= 0) key_in(k);
            }
            if (now - last_draw >= 40000) { last_draw = now; video_refresh(0); }
            if (mc_idle_polls > 200) {                 /* DOS waits for a key: rest */
                hal_sleep_ms(1);
                mc_idle_polls = 100;
            }
            if (ips && !cpu.halted) {                  /* the speed setting */
                uint64_t want = (now - t0) * ips / 1000000u;
                if (cpu.icount - icount0 > want + 2000) hal_sleep_ms(1);
            }
#ifndef PICO_BUILD
            /* scripted runs (tests): stop once the keys are used up and DOS waits */
            if (hal_batch() && hal_input_done() && (cpu.halted || mc_idle_polls >= 100) && !mc_keys_waiting) {
                if (!idle_since) idle_since = now;
                else if (now - idle_since > 1500000) mc_quit = 1;
            } else idle_since = 0;
#else
            (void)idle_since;
#endif
        }
    }
    video_refresh(1);
#ifndef PICO_BUILD
    {   /* MCMD_SCREEN=FILE: the last text screen, for tests */
        const char *f = getenv("MCMD_SCREEN");
        if (f) {
            char *buf = (char *)malloc(4200);
            FILE *o = fopen(f, "w");
            if (buf && o) { video_text_dump(buf, 4200); fputs(buf, o); }
            if (o) fclose(o);
            free(buf);
        }
    }
#endif
    gmem_flush();
    rc = vdisk_sync(err, sizeof err);
    running = 0;
    vdisk_unmount();
    gmem_done();
    video_done();
    con_invalidate();
    con_default_color();
    con_clear();
    con_printf("mcmd: back in Calc-IDE. %s\n", err);
#ifndef PICO_BUILD
    if (hal_batch() && hal_input_done()) hal_end_wait();    /* a test: nothing more will come */
#endif
    return rc;
}

/* ---- settings page hooks ---- */
int mcmd_info(const char *key, char *out, int cap)
{
    char err[80];
    mcmd_load_cfg();
    if (!strcmp(key, "psram")) {
        if (psram_init(err, sizeof err)) snprintf(out, (size_t)cap, "%lu KB, using %d KB", (unsigned long)(psram_size() / 1024), mc_cfg.psram_kb);
        else snprintf(out, (size_t)cap, "not found");
        return 1;
    }
    if (!strcmp(key, "dosfree")) {
        if (last_dos_free) snprintf(out, (size_t)cap, "%lu KB free", (unsigned long)(last_dos_free * 16 / 1024));
        else snprintf(out, (size_t)cap, "run MCMD in DOS");
        return 1;
    }
    if (!strcmp(key, "drive")) { snprintf(out, (size_t)cap, "%s", mc_cfg.folder); return 1; }
    return 0;
}

int mcmd_action(const char *key, char *msg, int cap)
{
    mcmd_load_cfg();
    if (!strcmp(key, "test")) {
        uint32_t from = (uint32_t)mc_cfg.psram_kb * 1024u;
        if (running) { snprintf(msg, (size_t)cap, "not while DOS runs"); return 0; }
        return psram_test(0, from, msg, cap);
    }
    if (!strcmp(key, "reset")) {
        vfs_remove(MCMD_CFG);
        snprintf(msg, (size_t)cap, "MCMD settings are back to the defaults");
        return 1;
    }
    if (!strcmp(key, "rebuild")) return setup(1, msg, cap);
    snprintf(msg, (size_t)cap, "unknown action %s", key);
    return 0;
}

int c_mcmd(int argc, char **argv)
{
    char msg[160];
    const char *sub = argc > 1 ? argv[1] : "";
    if (strcmp(hal_chip(), "RP2350") && strcmp(hal_chip(), "host")) {
        con_printf("mcmd: MCMD needs an RP2350; this is an %s.\n", hal_chip());
        return 1;
    }
    if (!installed()) {
        con_puts("mcmd: the mcmd package is not installed (pkg install mcmd)\n");
        return 1;
    }
    if (!strcmp(sub, "status")) { mcmd_status(out_con, 0); return 0; }
    if (!strcmp(sub, "setup")) { mcmd_load_cfg(); int ok = setup(1, msg, sizeof msg); con_printf("%s\n", msg); return !ok; }
    if (!strcmp(sub, "test") || !strcmp(sub, "reset")) {
        int ok = mcmd_action(sub, msg, sizeof msg);
        con_printf("%s\n", msg);
        return !ok;
    }
    if (*sub && strcmp(sub, "run")) {
        con_puts("usage: mcmd [status|setup|test|reset]\n"
                 "  mcmd         start DOS on drive C: (Ctrl+Esc comes back)\n"
                 "  mcmd status  PSRAM, memory, drive and display\n"
                 "  mcmd setup   copy the FreeDOS system files to the C: folder again\n"
                 "  mcmd test    test the PSRAM\n"
                 "  mcmd reset   the settings back to their defaults\n"
                 "  settings: settings mcmd\n");
        return 1;
    }
    return run();
}
#endif

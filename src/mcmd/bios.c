/* bios.c - the PC around the CPU: a BIOS written in C, the 8259 interrupt
 * controller, the 8253 timer, the keyboard controller, the CGA's ports,
 * and booting the FreeDOS kernel.
 *
 * Every BIOS vector points at a stub in the ROM at F000 that starts with
 * the private opcode 0F FF nn; cpu.c hands that to bios_trap(nn), which
 * does the work on the CPU's registers. A stub that must wait (INT 16h
 * with no key) steps IP back over the opcode and halts until the next
 * interrupt, so the timer and keyboard keep running.
 */
#include "mcmd.h"
#if MCMD_ENABLED
#include "hal.h"
#include "vfs.h"
#include "wallclock.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char font_8x10[256][10];

volatile int mc_quit;
int mc_keys_waiting;
int mc_idle_polls;                  /* INT 16h polls in a row that found no key */
static int kbd_open;                /* keys flow once DOS first asks for one */

/* ---- BIOS data area ---- */
#define BDA 0x400
static inline uint8_t bda8(int o) { return gmem_rb(BDA + (uint32_t)o); }
static inline uint16_t bda16(int o) { return gmem_rw(BDA + (uint32_t)o); }
static inline void sbda8(int o, uint8_t v) { gmem_wb(BDA + (uint32_t)o, v); }
static inline void sbda16(int o, uint16_t v) { gmem_ww(BDA + (uint32_t)o, v); }

/* ---- 8259 ---- */
static uint8_t pic_imr = 0xBC, pic_irr, pic_isr, pic_icw;   /* timer, keyboard on */
static volatile int pic_flag;                                /* irr & ~imr != 0 */

static void pic_raise(int irq) { pic_irr |= (uint8_t)(1 << irq); pic_flag = (pic_irr & ~pic_imr) != 0; }

int bios_irq_pending(void)
{
    int i;
    if (!pic_flag) return -1;
    for (i = 0; i < 8; i++) {
        if (pic_isr & (1 << i)) return -1;               /* a higher one is being served */
        if ((pic_irr & ~pic_imr) & (1 << i)) {
            pic_irr &= (uint8_t)~(1 << i);
            pic_isr |= (uint8_t)(1 << i);
            pic_flag = (pic_irr & ~pic_imr) != 0;
            return 8 + i;
        }
    }
    return -1;
}

static void pic_eoi(void)
{
    int i;
    for (i = 0; i < 8; i++) if (pic_isr & (1 << i)) { pic_isr &= (uint8_t)~(1 << i); break; }
    pic_flag = (pic_irr & ~pic_imr) != 0;
}

/* ---- 8253 ---- */
static uint16_t pit_reload[3] = {0, 0, 0}, pit_latch[3];
static uint8_t pit_mode[3] = {0x36, 0x36, 0xB6}, pit_wlo[3], pit_rlo[3], pit_latched[3];
static uint64_t pit_start, next_tick;
static uint32_t tick_us = 54925;

static uint32_t pit_period(int ch) { return pit_reload[ch] ? pit_reload[ch] : 65536u; }

static uint16_t pit_count(int ch)
{
    uint64_t t = (hal_micros() - pit_start) * 1193182ull / 1000000ull;
    uint32_t p = pit_period(ch);
    return (uint16_t)(p - (uint32_t)(t % p));
}

static void pit_set_rate(void)
{
    tick_us = (uint32_t)((uint64_t)pit_period(0) * 1000000ull / 1193182ull);
    if (tick_us < 500) tick_us = 500;            /* at most 2000 interrupts a second */
    next_tick = hal_micros() + tick_us;
}

void bios_tick(void)
{
    uint64_t now = hal_micros();
    if (now >= next_tick) {
        pic_raise(0);
        next_tick += tick_us;
        if (now > next_tick + 10ull * tick_us) next_tick = now + tick_us;   /* fell behind: skip */
    }
}

/* ---- keyboard ---- */
#define KQ 64
static uint16_t kq_scan[KQ], kq_ascii[KQ];
static int kq_head, kq_tail;
static uint8_t kbd_data, kbd_full, kbd_ascii, kbd_has_ascii;

void bios_key(int scan, int ascii)
{
    int n = (kq_tail + 1) % KQ;
    if (n == kq_head || (n + 1) % KQ == kq_head) return;      /* full: dropped */
    kq_scan[kq_tail] = (uint16_t)scan; kq_ascii[kq_tail] = (uint16_t)ascii; kq_tail = n;
    n = (kq_tail + 1) % KQ;
    kq_scan[kq_tail] = (uint16_t)(scan | 0x80); kq_ascii[kq_tail] = 0xFFFF; kq_tail = n;
    mc_keys_waiting++;
}

int bios_key_room(void) { return (kq_head - kq_tail - 1 + KQ) % KQ / 2; }

/* the next scan code to the controller once the last one was taken */
static void kbd_feed(void)
{
    int pending = 0, i;
    if (!kbd_open || kbd_full || (pic_isr & 2) || (pic_irr & 2) || kq_head == kq_tail) goto count;
    /* keep the BIOS buffer from overflowing: wait while it has 14 keys */
    if (((bda16(0x1C) - bda16(0x1A) + 32) % 32) / 2 >= 14 && kq_ascii[kq_head] != 0xFFFF) goto count;
    kbd_data = (uint8_t)kq_scan[kq_head];
    kbd_has_ascii = kq_ascii[kq_head] != 0xFFFF;
    kbd_ascii = (uint8_t)kq_ascii[kq_head];
    kq_head = (kq_head + 1) % KQ;
    kbd_full = 1;
    pic_raise(1);
count:
    for (i = kq_head; i != kq_tail; i = (i + 1) % KQ) if (kq_ascii[i] != 0xFFFF) pending++;
    mc_keys_waiting = pending + ((bda16(0x1C) - bda16(0x1A) + 32) % 32) / 2;
}

void bios_poll(void) { bios_tick(); kbd_feed(); }

static int kbuf_put(uint16_t v)
{
    uint16_t t = bda16(0x1C), n = (uint16_t)(t + 2);
    if (n >= bda16(0x82)) n = bda16(0x80);
    if (n == bda16(0x1A)) return 0;
    gmem_ww(BDA + t, v);
    sbda16(0x1C, n);
    return 1;
}

/* INT 9: the scan code at port 60h into the BIOS buffer */
static void int9(void)
{
    uint8_t sc = kbd_data, f = bda8(0x17), make = !(sc & 0x80), k = sc & 0x7F;
    int brk = 0;
    kbd_full = 0;
    switch (k) {
    case 0x2A: f = (uint8_t)(make ? f | 2 : f & ~2); break;
    case 0x36: f = (uint8_t)(make ? f | 1 : f & ~1); break;
    case 0x1D: f = (uint8_t)(make ? f | 4 : f & ~4); break;
    case 0x38: f = (uint8_t)(make ? f | 8 : f & ~8); break;
    default:
        if (!make) break;
        if (k == 0x46 && kbd_has_ascii && kbd_ascii == 0) {   /* Ctrl+Break */
            sbda8(0x71, 0x80);
            sbda16(0x1A, bda16(0x80)); sbda16(0x1C, bda16(0x80));
            kbuf_put(0);
            brk = 1;
            break;
        }
        if (kbd_has_ascii) kbuf_put((uint16_t)(k << 8 | kbd_ascii));
        break;
    }
    sbda8(0x17, f);
    cpu.flags = (uint16_t)(brk ? cpu.flags | F_CF : cpu.flags & ~F_CF);
}

/* ---- CGA ---- */
static uint8_t crtc_idx, crtc[18], cga_mode = 0x29, cga_color;

uint8_t port_in(uint16_t p)
{
    switch (p) {
    case 0x20: return pic_isr;
    case 0x21: return pic_imr;
    case 0x40: case 0x41: case 0x42: {
        int ch = p - 0x40;
        uint16_t v = pit_latched[ch] ? pit_latch[ch] : pit_count(ch);
        int acc = (pit_mode[ch] >> 4) & 3;
        if (acc == 1) { pit_latched[ch] = 0; return (uint8_t)v; }
        if (acc == 2) { pit_latched[ch] = 0; return (uint8_t)(v >> 8); }
        if (!pit_rlo[ch]) { pit_rlo[ch] = 1; return (uint8_t)v; }
        pit_rlo[ch] = 0; pit_latched[ch] = 0;
        return (uint8_t)(v >> 8);
    }
    case 0x60: kbd_full = 0; return kbd_data;
    case 0x61: return 0x20;
    case 0x64: return (uint8_t)(0x14 | kbd_full);
    case 0x3D5: return crtc_idx < 18 ? crtc[crtc_idx] : 0;
    case 0x3DA: {                       /* status: retrace bits toggle */
        static uint8_t t;
        t ^= 9;
        return t;
    }
    case 0x3D8: return cga_mode;
    case 0x3D9: return cga_color;
    }
    return 0xFF;
}

void port_out(uint16_t p, uint8_t v)
{
    switch (p) {
    case 0x20:
        if (v & 0x10) { pic_icw = 1; break; }            /* ICW1: re-initialised */
        if ((v & 0xE0) == 0x20 || (v & 0xE0) == 0x60) pic_eoi();
        break;
    case 0x21:
        if (pic_icw) { if (++pic_icw > 3) pic_icw = 0; break; }
        pic_imr = v; pic_flag = (pic_irr & ~pic_imr) != 0;
        break;
    case 0x40: case 0x41: case 0x42: {
        int ch = p - 0x40, acc = (pit_mode[ch] >> 4) & 3;
        if (acc == 1) pit_reload[ch] = v;
        else if (acc == 2) pit_reload[ch] = (uint16_t)(v << 8);
        else if (!pit_wlo[ch]) { pit_wlo[ch] = 1; pit_reload[ch] = (uint16_t)((pit_reload[ch] & 0xFF00) | v); break; }
        else { pit_wlo[ch] = 0; pit_reload[ch] = (uint16_t)((pit_reload[ch] & 0xFF) | v << 8); }
        if (ch == 0) pit_set_rate();
        break;
    }
    case 0x43: {
        int ch = v >> 6;
        if (ch == 3) break;
        if (((v >> 4) & 3) == 0) { pit_latch[ch] = pit_count(ch); pit_latched[ch] = 1; pit_rlo[ch] = 0; break; }
        pit_mode[ch] = v; pit_wlo[ch] = 0; pit_rlo[ch] = 0;
        break;
    }
    case 0x3D4: crtc_idx = v & 31; break;
    case 0x3D5: if (crtc_idx < 18) { crtc[crtc_idx] = v; gmem_vram_dirty = 1; } break;
    case 0x3D8: cga_mode = v; gmem_vram_dirty = 1; break;
    case 0x3D9: cga_color = v; gmem_vram_dirty = 1; break;
    }
}

/* for video.c */
int bios_cursor_addr(void) { return crtc[14] << 8 | crtc[15]; }
int bios_start_addr(void) { return crtc[12] << 8 | crtc[13]; }
int bios_cursor_shape(void) { return crtc[10] << 8 | crtc[11]; }
int bios_cga_color(void) { return cga_color; }
int bios_mode(void) { return bda8(0x49); }

/* ---- INT 10h ---- */
static int vmode(void) { return bda8(0x49); }
static int is_text(void) { int m = vmode(); return m <= 3 || m == 7; }
static int cols(void) { return bda16(0x4A); }
static int page_size(void) { return bda16(0x4C); }

static void set_crtc_cursor(void)
{
    int pg = bda8(0x62), pos = bda16(0x50 + pg * 2);
    int a = bda16(0x4E) / 2 + (pos >> 8) * cols() + (pos & 0xFF);
    crtc[14] = (uint8_t)(a >> 8); crtc[15] = (uint8_t)a;
    gmem_vram_dirty = 1;
}

static uint32_t cell(int pg, int row, int col)
{
    return MEM_VRAM + (uint32_t)(pg * page_size() + (row * cols() + col) * 2);
}

/* graphics: one 8x8 character from the ROM font at a text position */
static void gfx_char(int row, int col, int ch, int color)
{
    int y, x, m = vmode();
    const uint8_t *g = &gmem_rom[0x800 + (ch & 0x7F) * 8];
    for (y = 0; y < 8; y++) {
        int py = row * 8 + y;
        uint32_t base = (uint32_t)((py & 1) * 0x2000 + (py >> 1) * 80);
        uint8_t bits = ch < 128 ? g[y] : 0;
        if (m == 6) {
            uint8_t v = (color & 0x80) ? (uint8_t)(gmem_vram[base + col] ^ bits) : bits;
            gmem_vram[base + col] = v;
        } else {
            uint16_t w = 0;
            for (x = 0; x < 8; x++) if (bits & (0x80 >> x)) w |= (uint16_t)((color & 3) << (14 - 2 * x));
            if (color & 0x80) { w ^= (uint16_t)(gmem_vram[base + col * 2] << 8 | gmem_vram[base + col * 2 + 1]); }
            gmem_vram[base + col * 2] = (uint8_t)(w >> 8);
            gmem_vram[base + col * 2 + 1] = (uint8_t)w;
        }
    }
    gmem_vram_dirty = 1;
}

static void put_cell(int pg, int row, int col, int ch, int attr, int use_attr)
{
    if (is_text()) {
        uint32_t a = cell(pg, row, col);
        gmem_wb(a, (uint8_t)ch);
        if (use_attr) gmem_wb(a + 1, (uint8_t)attr);
    } else gfx_char(row, col, ch, attr);
}

static void scroll(int up, int n, int attr, int r0, int c0, int r1, int c1)
{
    int r, c, pg = bda8(0x62), rows = bda8(0x84) + 1, w = cols();
    if (r1 >= rows) r1 = rows - 1;
    if (c1 >= w) c1 = w - 1;
    if (r0 > r1 || c0 > c1) return;
    if (n <= 0 || n > r1 - r0) n = r1 - r0 + 1;
    if (is_text()) {
        for (r = 0; r <= r1 - r0; r++) {
            int dst = up ? r0 + r : r1 - r, src = up ? dst + n : dst - n;
            for (c = c0; c <= c1; c++) {
                uint16_t v = (src >= r0 && src <= r1) ? gmem_rw(cell(pg, src, c)) : (uint16_t)(attr << 8 | ' ');
                gmem_ww(cell(pg, dst, c), v);
            }
        }
    } else {                            /* graphics: rows of 8 scan lines */
        int bpc = vmode() == 6 ? 1 : 2, y;
        for (r = 0; r <= r1 - r0; r++) {
            int dst = up ? r0 + r : r1 - r, src = up ? dst + n : dst - n;
            for (y = 0; y < 8; y++) {
                int dy = dst * 8 + y, sy = src * 8 + y;
                uint32_t db = (uint32_t)((dy & 1) * 0x2000 + (dy >> 1) * 80 + c0 * bpc);
                uint32_t sb = (uint32_t)((sy & 1) * 0x2000 + (sy >> 1) * 80 + c0 * bpc);
                int len = (c1 - c0 + 1) * bpc;
                if (src >= r0 && src <= r1) memmove(&gmem_vram[db], &gmem_vram[sb], (size_t)len);
                else memset(&gmem_vram[db], bpc == 1 ? (attr ? 0xFF : 0) : (uint8_t)((attr & 3) * 0x55), (size_t)len);
            }
        }
        gmem_vram_dirty = 1;
    }
}

#ifndef PICO_BUILD
static int dbg = -1;
#define DBG (dbg < 0 ? (dbg = getenv("MCMD_DEBUG") != 0) : dbg)
#else
#define DBG 0
#endif

static void teletype2(int ch, int attr, int use_attr)
{
#ifndef PICO_BUILD
    if (DBG && ch >= 0) fputc(ch, stderr);
#endif
    int pg = bda8(0x62), pos = bda16(0x50 + pg * 2), row = pos >> 8, col = pos & 0xFF;
    int rows = bda8(0x84) + 1, w = cols();
    switch (ch) {
    case 7: return;
    case 8: if (col > 0) col--; break;
    case 10: row++; break;
    case 13: col = 0; break;
    default:
        put_cell(pg, row, col, ch, attr, use_attr || !is_text());
        if (++col >= w) { col = 0; row++; }
    }
    if (row >= rows) {
        int a = is_text() ? gmem_rb(cell(pg, rows - 1, col) + 1) : 0;
        scroll(1, 1, a, 0, 0, rows - 1, w - 1);
        row = rows - 1;
    }
    sbda16(0x50 + pg * 2, (uint16_t)(row << 8 | col));
    set_crtc_cursor();
}

static void teletype(int ch, int attr) { teletype2(ch, attr, 0); }

void bios_set_mode(int m)
{
    int clear = !(m & 0x80);
    m &= 0x7F;
    if (m > 7 || m == 7) m = 3;
    sbda8(0x49, (uint8_t)m);
    sbda16(0x4A, (uint16_t)(m <= 1 || m == 4 || m == 5 ? 40 : 80));
    sbda16(0x4C, (uint16_t)(m <= 1 ? 0x800 : m <= 3 ? 0x1000 : 0x4000));
    sbda16(0x4E, 0);
    sbda8(0x62, 0);
    { int i; for (i = 0; i < 8; i++) sbda16(0x50 + i * 2, 0); }
    sbda16(0x60, 0x0607);
    sbda8(0x84, 24);
    sbda8(0x85, 8);
    cga_mode = (uint8_t)(m <= 1 ? 0x28 : m <= 3 ? 0x29 : m == 6 ? 0x1E : 0x2A);
    cga_color = m == 6 ? 0x0F : 0x30;
    sbda8(0x65, cga_mode);
    sbda8(0x66, cga_color);
    crtc[10] = 6; crtc[11] = 7; crtc[12] = crtc[13] = 0;
    if (clear) {
        int i;
        if (m <= 3) for (i = 0; i < 0x4000; i += 2) { gmem_vram[i] = ' '; gmem_vram[i + 1] = 7; }
        else memset(gmem_vram, 0, MEM_VRAM_SIZE);
    }
    set_crtc_cursor();
    video_mode(m);
    gmem_vram_dirty = 1;
}

static void int10(void)
{
    int ah = AH_, al = AL_, pg, pos, i;
    switch (ah) {
    case 0x00: bios_set_mode(al); break;
    case 0x01:
        sbda16(0x60, (uint16_t)cpu.r[CX]);
        crtc[10] = (uint8_t)(cpu.r[CX] >> 8); crtc[11] = (uint8_t)cpu.r[CX];
        gmem_vram_dirty = 1;
        break;
    case 0x02:
        pg = (cpu.r[BX] >> 8) & 7;
        sbda16(0x50 + pg * 2, cpu.r[DX]);
        if (pg == bda8(0x62)) set_crtc_cursor();
        break;
    case 0x03:
        pg = (cpu.r[BX] >> 8) & 7;
        cpu.r[DX] = bda16(0x50 + pg * 2);
        cpu.r[CX] = bda16(0x60);
        break;
    case 0x04: cpu.r[AX] &= 0x00FF; break;                     /* no light pen */
    case 0x05:
        if (al < 8 && is_text()) {
            sbda8(0x62, (uint8_t)al);
            sbda16(0x4E, (uint16_t)(al * page_size()));
            crtc[12] = (uint8_t)((al * page_size() / 2) >> 8); crtc[13] = (uint8_t)(al * page_size() / 2);
            set_crtc_cursor();
        }
        break;
    case 0x06: case 0x07:
        scroll(ah == 6, al, cpu.r[BX] >> 8, cpu.r[CX] >> 8, cpu.r[CX] & 0xFF, cpu.r[DX] >> 8, cpu.r[DX] & 0xFF);
        break;
    case 0x08:
        pg = (cpu.r[BX] >> 8) & 7;
        pos = bda16(0x50 + pg * 2);
        if (is_text()) cpu.r[AX] = gmem_rw(cell(pg, pos >> 8, pos & 0xFF));
        else cpu.r[AX] = 0;
        break;
    case 0x09: case 0x0A: {
        int n = cpu.r[CX], row, col, w = cols(), attr = cpu.r[BX] & 0xFF;
        pg = (cpu.r[BX] >> 8) & 7;
        pos = bda16(0x50 + pg * 2);
        row = pos >> 8; col = pos & 0xFF;
        if (n > 4000) n = 4000;
        for (i = 0; i < n; i++) {
            put_cell(pg, row, col, al, attr, ah == 9 || !is_text());
            if (++col >= w) { col = 0; if (++row > bda8(0x84)) break; }
        }
        break;
    }
    case 0x0B:
        if ((cpu.r[BX] >> 8) == 0) cga_color = (uint8_t)((cga_color & 0xF0) | (cpu.r[BX] & 0x1F));
        else cga_color = (uint8_t)((cga_color & ~0x20) | ((cpu.r[BX] & 1) << 5));
        sbda8(0x66, cga_color);
        gmem_vram_dirty = 1;
        break;
    case 0x0C: case 0x0D: {
        int x = cpu.r[CX], y = cpu.r[DX] & 0xFF, m = vmode();
        uint32_t off = (uint32_t)((y & 1) * 0x2000 + (y >> 1) * 80);
        if (m == 6 && x < 640 && y < 200) {
            uint8_t mask = (uint8_t)(0x80 >> (x & 7)), *b = &gmem_vram[off + (uint32_t)(x >> 3)];
            if (ah == 0x0D) { SETLO(AX, (*b & mask) ? 1 : 0); break; }
            if (al & 0x80) *b ^= (uint8_t)((al & 1) ? mask : 0);
            else *b = (uint8_t)((al & 1) ? *b | mask : *b & ~mask);
        } else if ((m == 4 || m == 5) && x < 320 && y < 200) {
            int sh = 6 - 2 * (x & 3);
            uint8_t *b = &gmem_vram[off + (uint32_t)(x >> 2)];
            if (ah == 0x0D) { SETLO(AX, (*b >> sh) & 3); break; }
            if (al & 0x80) *b ^= (uint8_t)((al & 3) << sh);
            else *b = (uint8_t)((*b & ~(3 << sh)) | (al & 3) << sh);
        }
        gmem_vram_dirty = 1;
        break;
    }
    case 0x0E: teletype(al, cpu.r[BX] & 0xFF); break;
    case 0x0F:
        cpu.r[AX] = (uint16_t)(cols() << 8 | vmode());
        SETHI(BX, bda8(0x62));
        break;
    case 0x11:
        if (al == 0x30) {                                      /* font information */
            cpu.r[CX] = 8;
            SETLO(DX, 24);
            cpu.s[ES] = 0xF000;
            cpu.r[BP] = 0x800;
        }
        break;
    case 0x12:                                                 /* not an EGA: BL stays 10h */
        break;
    case 0x13: {
        int n = cpu.r[CX], attr = cpu.r[BX] & 0xFF, save;
        uint16_t off = cpu.r[BP];
        pg = (cpu.r[BX] >> 8) & 7;
        save = bda16(0x50 + pg * 2);
        sbda16(0x50 + pg * 2, cpu.r[DX]);
        for (i = 0; i < n; i++) {
            int ch = gmem_rb(((uint32_t)cpu.s[ES] << 4) + off++);
            if (al & 2) attr = gmem_rb(((uint32_t)cpu.s[ES] << 4) + off++);
            teletype2(ch, attr, 1);
        }
        if (!(al & 1)) sbda16(0x50 + pg * 2, (uint16_t)save);
        set_crtc_cursor();
        break;
    }
    default: break;
    }
}

/* ---- INT 13h ---- */
static uint8_t disk_status;

static void disk_ret(int st)
{
    disk_status = (uint8_t)st;
    SETHI(AX, st);
    cpu.flags = (uint16_t)(st ? cpu.flags | F_CF : cpu.flags & ~F_CF);
}

static void int13(void)
{
    int ah = AH_, dl = cpu.r[DX] & 0xFF;
    uint32_t total = vdisk_sectors();
    uint32_t heads = 16, spt = 63, cyls = total / (heads * spt);
    if (cyls > 1024) cyls = 1024;
    if (dl != 0x80) {                                          /* no floppies, one hard disk */
        if (ah == 0x15) { SETHI(AX, 0); cpu.flags &= ~F_CF; return; }
        if (ah == 0x08 && dl < 0x80) { cpu.r[AX] = 0; cpu.r[BX] = 0; cpu.r[CX] = 0; cpu.r[DX] = 0; cpu.flags &= ~F_CF; return; }
        disk_ret(ah == 0 ? 0 : dl < 0x80 ? 0x80 : 0x01);
        return;
    }
    switch (ah) {
    case 0x00: disk_ret(0); break;
    case 0x01: SETHI(AX, disk_status); cpu.flags &= ~F_CF; break;
    case 0x02: case 0x03: case 0x04: {
        int n = AL_, cyl = (cpu.r[CX] >> 8) | ((cpu.r[CX] & 0xC0) << 2), sec = cpu.r[CX] & 0x3F, head = cpu.r[DX] >> 8;
        uint32_t lba = ((uint32_t)cyl * heads + (uint32_t)head) * spt + (uint32_t)sec - 1;
        uint32_t buf = ((uint32_t)cpu.s[ES] << 4) + cpu.r[BX];
        int err = 0;
        if (sec == 0 || lba + (uint32_t)n > total) { disk_ret(0x04); SETLO(AX, 0); break; }
        if (ah == 2) err = vdisk_read(lba, n, buf);
        else if (ah == 3) err = vdisk_write(lba, n, buf);
        disk_ret(err ? 0x04 : 0);
        if (err) SETLO(AX, 0);
        break;
    }
    case 0x08:
        cpu.r[AX] = 0;
        cpu.r[BX] = 0;
        cpu.r[CX] = (uint16_t)(((cyls - 1) & 0xFF) << 8 | ((cyls - 1) >> 2 & 0xC0) | spt);
        cpu.r[DX] = (uint16_t)((heads - 1) << 8 | 1);
        cpu.flags &= ~F_CF;
        break;
    case 0x0C: case 0x0D: case 0x10: case 0x11: case 0x14: disk_ret(0); break;
    case 0x15:
        SETHI(AX, 3);
        cpu.r[CX] = (uint16_t)(total >> 16); cpu.r[DX] = (uint16_t)total;
        cpu.flags &= ~F_CF;
        break;
    case 0x41:
        if (cpu.r[BX] != 0x55AA) { disk_ret(1); break; }
        cpu.r[BX] = 0xAA55; cpu.r[AX] = 0x3000; cpu.r[CX] = 1;
        cpu.flags &= ~F_CF;
        break;
    case 0x42: case 0x43: case 0x44: {
        uint32_t dap = ((uint32_t)cpu.s[DS] << 4) + cpu.r[SI];
        int n = gmem_rw(dap + 2), err = 0;
        uint32_t buf = ((uint32_t)gmem_rw(dap + 6) << 4) + gmem_rw(dap + 4);
        uint32_t lba = gmem_rw(dap + 8) | (uint32_t)gmem_rw(dap + 10) << 16;
        if (gmem_rw(dap + 12) || gmem_rw(dap + 14) || lba + (uint32_t)n > total) { disk_ret(0x04); break; }
        if (ah == 0x42) err = vdisk_read(lba, n, buf);
        else if (ah == 0x43) err = vdisk_write(lba, n, buf);
        disk_ret(err ? 0x04 : 0);
        break;
    }
    case 0x48: {
        uint32_t p = ((uint32_t)cpu.s[DS] << 4) + cpu.r[SI];
        static const uint8_t zero[26];
        gmem_write(p + 2, zero, 24);
        gmem_ww(p, 0x1A);
        gmem_ww(p + 2, 2);                       /* CHS valid */
        gmem_ww(p + 4, (uint16_t)cyls);
        gmem_ww(p + 8, (uint16_t)heads);
        gmem_ww(p + 12, (uint16_t)spt);
        gmem_ww(p + 16, (uint16_t)total); gmem_ww(p + 18, (uint16_t)(total >> 16));
        gmem_ww(p + 24, 512);
        disk_ret(0);
        break;
    }
    default: disk_ret(1); break;
    }
}

/* ---- INT 16h ---- */
static int int16(void)
{
    int ah = AH_;
    uint16_t h = bda16(0x1A), t = bda16(0x1C);
    if ((ah & 0xEF) <= 1 && !kbd_open) {
        /* the kernel's and FreeCOM's start-up checks (F5/F8) would eat
         * keys typed ahead: hold them until the command line is up */
        static int polls;
        if (ah & 1) { if (++polls > 400) kbd_open = 1; }
        else kbd_open = 1;
    }
    switch (ah & 0xEF) {
    case 0x00:
        if (h == t) return 1;                                   /* wait */
        mc_idle_polls = 0;
        cpu.r[AX] = gmem_rw(BDA + h);
        h = (uint16_t)(h + 2);
        if (h >= bda16(0x82)) h = bda16(0x80);
        sbda16(0x1A, h);
        if (!(ah & 0x10) && (cpu.r[AX] & 0xFF) == 0xE0) SETLO(AX, 0);
        break;
    case 0x01:
        if (h == t) { cpu.flags |= F_ZF; mc_idle_polls++; break; }
        mc_idle_polls = 0;
        cpu.flags &= ~F_ZF;
        cpu.r[AX] = gmem_rw(BDA + h);
        break;
    case 0x02: SETLO(AX, bda8(0x17)); if (ah & 0x10) SETHI(AX, 0); break;
    case 0x05: SETLO(AX, kbuf_put(cpu.r[CX]) ? 0 : 1); break;
    case 0x03: break;
    default: break;
    }
    return 0;
}

/* ---- INT 1Ah ---- */
static int bcd(int v) { return (v / 10) << 4 | (v % 10); }

static void int1a(void)
{
    wc_tm tm;
    uint32_t now = wc_now();
    if (now) wc_local(now, &tm);
    else { memset(&tm, 0, sizeof tm); tm.year = 2026; tm.mon = 1; tm.day = 1; }
    switch (AH_) {
    case 0x00:
        cpu.r[CX] = bda16(0x6E); cpu.r[DX] = bda16(0x6C);
        SETLO(AX, bda8(0x70)); sbda8(0x70, 0);
        break;
    case 0x01: sbda16(0x6E, cpu.r[CX]); sbda16(0x6C, cpu.r[DX]); break;
    case 0x02:
        cpu.r[CX] = (uint16_t)(bcd(tm.hour) << 8 | bcd(tm.min));
        cpu.r[DX] = (uint16_t)(bcd(tm.sec) << 8);
        cpu.flags &= ~F_CF;
        break;
    case 0x04:
        cpu.r[CX] = (uint16_t)(bcd(tm.year / 100) << 8 | bcd(tm.year % 100));
        cpu.r[DX] = (uint16_t)(bcd(tm.mon) << 8 | bcd(tm.day));
        cpu.flags &= ~F_CF;
        break;
    default: cpu.flags |= F_CF; break;
    }
}

/* ticks since midnight from the Calc-IDE clock */
static void set_ticks(void)
{
    wc_tm tm;
    uint32_t now = wc_now(), secs = 0, t;
    if (now) { wc_local(now, &tm); secs = (uint32_t)(tm.hour * 3600 + tm.min * 60 + tm.sec); }
    t = (uint32_t)((uint64_t)secs * 1193182ull / 65536ull);
    sbda16(0x6C, (uint16_t)t); sbda16(0x6E, (uint16_t)(t >> 16));
}

/* ---- the private interrupt E0h: MCMD.COM asks the emulator ---- */
void mcmd_guest_call(void);          /* mcmd.c */

void bios_trap(int n)
{
#ifndef PICO_BUILD
    if (DBG > 0 && getenv("MCMD_DEBUG")[0] == '2' && n != 8 && n != 0x16)
        fprintf(stderr, "[%u int %02X ax=%04X bx=%04X cx=%04X dx=%04X %04X:%04X]\n", (unsigned)cpu.icount, n, cpu.r[AX], cpu.r[BX], cpu.r[CX], cpu.r[DX],
                gmem_rw(((uint32_t)cpu.s[SS] << 4) + cpu.r[SP] + 2), gmem_rw(((uint32_t)cpu.s[SS] << 4) + cpu.r[SP]));
#endif
    uint16_t stacked = gmem_rw(((uint32_t)cpu.s[SS] << 4) + (uint16_t)(cpu.r[SP] + 4));
    switch (n) {
    case 0x08: {
        uint32_t t = (uint32_t)bda16(0x6C) | (uint32_t)bda16(0x6E) << 16;
        if (++t >= 0x1800B0u) { t = 0; sbda8(0x70, 1); }
        sbda16(0x6C, (uint16_t)t); sbda16(0x6E, (uint16_t)(t >> 16));
        return;                                     /* the stub goes on with INT 1Ch */
    }
    case 0x09: int9(); return;
    case 0x10: int10(); break;
    case 0x11: cpu.r[AX] = bda16(0x10); break;
    case 0x12: cpu.r[AX] = bda16(0x13); break;
    case 0x13: int13(); break;
    case 0x14: cpu.r[AX] = 0x8000; break;            /* no serial port */
    case 0x15:
        if (AH_ == 0x88) { cpu.r[AX] = 0; cpu.flags &= ~F_CF; }
        else if (AH_ == 0xC0) { SETHI(AX, 0x86); cpu.flags |= F_CF; }
        else if (AH_ == 0x86) { cpu.flags &= ~F_CF; }
        else { SETHI(AX, 0x86); cpu.flags |= F_CF; }
        break;
    case 0x16:
        if (int16()) {                                /* no key yet: wait for one */
            cpu.ip = (uint16_t)(cpu.ip - 3);
            cpu.flags |= F_IF;
            cpu.halted = 1;
            return;
        }
        break;
    case 0x17: SETHI(AX, 0x30); break;              /* printer: not selected */
    case 0x18: case 0x19:
        mc_quit = 1;
        break;
    case 0x1A: int1a(); break;
    case 0xE0: mcmd_guest_call(); break;
    default: break;
    }
    /* the stub returns with RETF 2: keep these flags, but IF as the caller had it */
    if (stacked & F_IF) cpu.flags |= F_IF;
}

/* ---- the ROM and the start ---- */
static uint16_t stub(uint16_t *at, int n)
{
    uint16_t o = *at;
    uint8_t *p = &gmem_rom[o];
    int k = 0;
    p[k++] = 0x0F; p[k++] = 0xFF; p[k++] = (uint8_t)n;
    if (n == 0x08) {                         /* INT 1Ch, EOI, IRET */
        static const uint8_t t[] = {0xCD, 0x1C, 0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF};
        memcpy(p + k, t, sizeof t); k += (int)sizeof t;
    } else if (n == 0x09) {                  /* Ctrl+Break: INT 1Bh; EOI, IRET */
        static const uint8_t t[] = {0x73, 0x02, 0xCD, 0x1B, 0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF};
        memcpy(p + k, t, sizeof t); k += (int)sizeof t;
    } else {
        p[k++] = 0xCA; p[k++] = 0x02; p[k++] = 0x00;     /* RETF 2 */
    }
    *at = (uint16_t)(o + k);
    return o;
}

static void setvec(int n, uint16_t off)
{
    gmem_ww((uint32_t)n * 4, off);
    gmem_ww((uint32_t)n * 4 + 2, 0xF000);
}

void bios_init(void)
{
    static const uint8_t hle[] = {0x08, 0x09, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0xE0};
    uint16_t at = 0x10;
    int i, y;
    uint8_t zero[256];
    memset(gmem_rom, 0, MEM_ROM_SIZE);
    gmem_rom[0] = 0xCF;                                    /* F000:0000 IRET */
    gmem_rom[1] = 0x50; gmem_rom[2] = 0xB0; gmem_rom[3] = 0x20;   /* F000:0001 EOI + IRET (spare IRQs) */
    gmem_rom[4] = 0xE6; gmem_rom[5] = 0x20; gmem_rom[6] = 0x58; gmem_rom[7] = 0xCF;
    /* the 8x8 font for graphics modes: the 8x10 font's middle rows */
    for (i = 0; i < 128; i++)
        for (y = 0; y < 8; y++) {
            uint8_t s = font_8x10[i][y + 1], d = 0;
            int b;
            for (b = 0; b < 8; b++) if (s & (1 << b)) d |= (uint8_t)(0x80 >> b);
            gmem_rom[0x800 + i * 8 + y] = d;
        }
    memset(zero, 0, sizeof zero);
    for (i = 0; i < 0x500; i += 256) gmem_write((uint32_t)i, zero, 256);
    for (i = 0; i < 256; i++) setvec(i, 0);
    for (i = 8; i < 16; i++) setvec(i, 1);
    for (i = 0; i < (int)sizeof hle; i++) setvec(hle[i], stub(&at, hle[i]));
    setvec(0x1F, 0); gmem_ww(0x1F * 4 + 2, 0);             /* no upper font */
    setvec(0x1D, 0); setvec(0x1E, 0);
    sbda16(0x10, 0x0020);                                 /* 80x25 colour, no floppies */
    sbda16(0x13, (uint16_t)(gmem_ram / 1024));
    sbda16(0x1A, 0x1E); sbda16(0x1C, 0x1E); sbda16(0x80, 0x1E); sbda16(0x82, 0x3E);
    sbda16(0x63, 0x3D4);
    sbda8(0x75, 1);
    sbda16(0x72, 0x1234);
    pic_imr = 0xBC; pic_irr = pic_isr = 0; pic_flag = 0; pic_icw = 0;
    pit_reload[0] = 0; pit_start = hal_micros(); pit_set_rate();
    kq_head = kq_tail = 0; kbd_full = 0; kbd_open = 0; mc_idle_polls = 0;
    set_ticks();
    bios_set_mode(3);
}

/* load KERNEL.SYS from the C: folder to 0060:0000 and start it as a FAT
 * boot sector would: BL = DL = 80h */
int bios_boot(char *err, int cap)
{
    char path[VFS_PATH];
    vfile *f;
    uint8_t buf[512];
    uint32_t at = 0x600;
    int n;
    snprintf(path, sizeof path, "%s/KERNEL.SYS", mc_cfg.folder);
    if (!(f = vfs_open(path, "r"))) {
        snprintf(err, (size_t)cap, "no KERNEL.SYS in %s (mcmd setup copies the FreeDOS files there)", mc_cfg.folder);
        return 1;
    }
    while ((n = vfs_read(f, buf, sizeof buf)) > 0) {
        if (at == 0x600 && n > 16 && !memcmp(buf + 2, "CONFIG", 6)) {
            buf[11] = 0;                                  /* InitDiskShowDriveAssignment */
            buf[12] = 0;                                  /* SkipConfigSeconds: no F5/F8 wait */
        }
        if (at + (uint32_t)n > gmem_ram - 0x1000) { vfs_close(f); snprintf(err, (size_t)cap, "KERNEL.SYS is too big"); return 1; }
        gmem_write(at, buf, n);
        at += (uint32_t)n;
    }
    vfs_close(f);
    /* the kernel image covers 0:7C00, so no boot sector there; the stack
     * goes to the top of RAM, where a FAT boot sector would have moved */
    cpu_reset();
    cpu.s[CS] = 0x0060; cpu.ip = 0;
    cpu.s[DS] = cpu.s[ES] = 0;
    cpu.s[SS] = (uint16_t)(gmem_ram / 16 - 0x40);
    cpu.r[SP] = 0x3F0;
    cpu.r[BP] = 0x3F0;
    cpu.r[BX] = 0x80; cpu.r[DX] = 0x80;
    cpu.flags = 0xF202;
    return 0;
}
#endif

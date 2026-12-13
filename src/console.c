/* console.c - a 32-row text console with 16 colours and an ANSI parser.
 *
 * The grid is kept in RAM (64 x 32 cells of char + attribute = 4 KB) and
 * rows are only sent to the panel when they change, at con_flush(). Bursts
 * of output therefore cost one redraw, not one per character.
 *
 * Supported escape sequences (enough for most programs that target a VT100
 * or an MS-DOS ANSI.SYS): ESC[n;mH ESC[nA/B/C/D ESC[J ESC[2J ESC[K ESC[s/u
 * ESC[?25l/h and SGR ESC[...m with 0, 1, 2, 5, 7, 22, 27, 30-37, 39,
 * 40-47, 49, 90-97, 100-107.
 */
#include "console.h"
#include "config.h"
#include "vfs.h"
#include "hal.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* CGA / MS-DOS palette, in ANSI order, as RGB565 */
const uint16_t con_palette[16] = {
    0x0000, 0xA800, 0x0540, 0xAAA0, 0x0015, 0xA815, 0x0555, 0xAD55,
    0x52AA, 0xFAAA, 0x57EA, 0xFFEA, 0x52BF, 0xFABF, 0x57FF, 0xFFFF
};

static cell_t grid[CON_ROWS][CON_MAXCOLS];
static uint8_t dirty[CON_ROWS];
static int cols = 40;
static int cx, cy;
static int attr = 0x07;
static int reverse;
static int bold;
static int cur_on = 1;
static int place_x = -1, place_y = -1;
static int save_x, save_y;
static int mirror = 1;
static int last_cur_row = -1;
static uint32_t blink_t;
static int blink_phase = 1;

/* ANSI parser */
static int esc_state;            /* 0 none, 1 ESC, 2 CSI */
static int esc_par[8];
static int esc_n;
static int esc_priv;

/* keyboard FIFO */
static int kq[128];
static int kq_head, kq_tail;

int con_scrolls;                 /* incremented on every scroll (line editor) */

static void mark(int r) { if (r >= 0 && r < CON_ROWS) dirty[r] = 1; }

void con_invalidate(void)
{
    int r;
    for (r = 0; r < CON_ROWS; r++) dirty[r] = 1;
}

static int cur_attr(void)
{
    int fg = attr & 15, bg = (attr >> 4) & 15;
    if (bold && fg < 8) fg += 8;
    if (reverse) { int t = fg; fg = bg; bg = t; }
    return ATTR(fg, bg);
}

static void clear_row(int r, int from)
{
    int c;
    cell_t v = (cell_t)(' ' | (cur_attr() << 8));
    for (c = from; c < CON_MAXCOLS; c++) grid[r][c] = v;
    mark(r);
}

void con_clear(void)
{
    int r;
    for (r = 0; r < CON_ROWS; r++) clear_row(r, 0);
    cx = cy = 0;
}

void con_init(void)
{
    attr = ATTR(g_conf.fg, g_conf.bg);
    cur_on = g_conf.cursor;
    con_set_width(g_conf.width);
    con_clear();
}

void con_set_width(int w)
{
    int r;
    cols = (w >= 64) ? 64 : 40;
    hal_set_font(cols == 64 ? 1 : 0);
    if (cx >= cols) cx = cols - 1;
    for (r = 0; r < CON_ROWS; r++) mark(r);
}

int con_cols(void) { return cols; }
int con_rows(void) { return CON_ROWS; }
int con_x(void) { return cx; }
int con_y(void) { return cy; }
int con_fg(void) { return attr & 15; }
int con_bg(void) { return (attr >> 4) & 15; }
int con_cursor_on(void) { return cur_on; }
int con_mirror(int on) { int old = mirror; mirror = on; return old; }

static void scroll_up(void)
{
    int r;
    memmove(grid[0], grid[1], sizeof(grid[0]) * (CON_ROWS - 1));
    clear_row(CON_ROWS - 1, 0);
    for (r = 0; r < CON_ROWS; r++) mark(r);
    con_scrolls++;
}

static void newline(void)
{
    cx = 0;
    if (cy == CON_ROWS - 1) scroll_up();
    else cy++;
}

void con_set_color(int fg, int bg)
{
    attr = ATTR(fg, bg);
    reverse = bold = 0;
}

void con_set_fg(int fg) { attr = (attr & 0xF0) | (fg & 15); }
void con_set_bg(int bg) { attr = (attr & 0x0F) | ((bg & 15) << 4); }

void con_default_color(void)
{
    attr = ATTR(g_conf.fg, g_conf.bg);
    reverse = bold = 0;
}

void con_cursor(int on) { cur_on = on ? 1 : 0; mark(cy); }

void con_gotoxy(int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= cols) x = cols - 1;
    if (y >= CON_ROWS) y = CON_ROWS - 1;
    mark(cy);
    cx = x;
    cy = y;
    mark(cy);
}

void con_clear_eol(void) { clear_row(cy, cx); }

static void sgr(int p)
{
    static const int ansi2pal[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    if (p == 0) { con_default_color(); }
    else if (p == 1) bold = 1;
    else if (p == 2 || p == 22) bold = 0;
    else if (p == 7) reverse = 1;
    else if (p == 27) reverse = 0;
    else if (p >= 30 && p <= 37) con_set_fg(ansi2pal[p - 30]);
    else if (p == 39) con_set_fg(g_conf.fg);
    else if (p >= 40 && p <= 47) con_set_bg(ansi2pal[p - 40]);
    else if (p == 49) con_set_bg(g_conf.bg);
    else if (p >= 90 && p <= 97) con_set_fg(ansi2pal[p - 90] + 8);
    else if (p >= 100 && p <= 107) con_set_bg(ansi2pal[p - 100] + 8);
}

static void csi(int final)
{
    int p0 = esc_n > 0 ? esc_par[0] : 0;
    int p1 = esc_n > 1 ? esc_par[1] : 0;
    int i, r;
    switch (final) {
    case 'H': case 'f':
        con_gotoxy((p1 ? p1 : 1) - 1, (p0 ? p0 : 1) - 1);
        break;
    case 'A': con_gotoxy(cx, cy - (p0 ? p0 : 1)); break;
    case 'B': con_gotoxy(cx, cy + (p0 ? p0 : 1)); break;
    case 'C': con_gotoxy(cx + (p0 ? p0 : 1), cy); break;
    case 'D': con_gotoxy(cx - (p0 ? p0 : 1), cy); break;
    case 'G': con_gotoxy((p0 ? p0 : 1) - 1, cy); break;
    case 'd': con_gotoxy(cx, (p0 ? p0 : 1) - 1); break;
    case 'J':
        if (p0 == 2 || p0 == 3) { for (r = 0; r < CON_ROWS; r++) clear_row(r, 0); if (p0 == 2) { cx = cy = 0; } }
        else if (p0 == 0) { clear_row(cy, cx); for (r = cy + 1; r < CON_ROWS; r++) clear_row(r, 0); }
        else if (p0 == 1) { for (r = 0; r < cy; r++) clear_row(r, 0); for (i = 0; i <= cx && i < cols; i++) grid[cy][i] = (cell_t)(' ' | (cur_attr() << 8)); mark(cy); }
        break;
    case 'K':
        if (p0 == 0) clear_row(cy, cx);
        else if (p0 == 1) { for (i = 0; i <= cx && i < cols; i++) grid[cy][i] = (cell_t)(' ' | (cur_attr() << 8)); mark(cy); }
        else clear_row(cy, 0);
        break;
    case 'm':
        if (esc_n == 0) sgr(0);
        for (i = 0; i < esc_n; i++) sgr(esc_par[i]);
        break;
    case 's': save_x = cx; save_y = cy; break;
    case 'u': con_gotoxy(save_x, save_y); break;
    case 'h': if (esc_priv && p0 == 25) con_cursor(1); break;
    case 'l': if (esc_priv && p0 == 25) con_cursor(0); break;
    default: break;
    }
}

static void put_raw(int c)
{
    if (cx >= cols) newline();
    grid[cy][cx] = (cell_t)((c & 0xFF) | (cur_attr() << 8));
    mark(cy);
    cx++;
}

static void put_char(int c);

void (*con_tee)(const char *s, int n);
void (*con_idle_hook)(void);
static int break_req;

void con_request_break(void) { break_req = 1; }

/* shell redirection: output to a file (> and |), input from a file (< and |) */
static vfile *out_redir, *in_redir;
static char out_buf[512];
static int out_n, in_eof;

static void out_flush(void)
{
    if (out_redir && out_n) vfs_write(out_redir, out_buf, out_n);
    out_n = 0;
}

static void out_put(const char *s, int n)
{
    while (n-- > 0) {
        if (out_n == (int)sizeof out_buf) out_flush();
        out_buf[out_n++] = *s++;
    }
}

vfile *con_redirect_out(vfile *f) { vfile *old = out_redir; out_flush(); out_redir = f; return old; }
int  con_out_redirected(void) { return out_redir != 0; }
vfile *con_redirect_in(vfile *f) { vfile *old = in_redir; in_redir = f; in_eof = 0; return old; }
int  con_in_redirected(void) { return in_redir != 0; }
vfile *con_in_file(void) { return in_redir; }

/* one byte of redirected input, -1 at the end */
static int in_byte(void)
{
    unsigned char c;
    if (in_eof || vfs_read(in_redir, &c, 1) != 1) { in_eof = 1; return -1; }
    return c;
}

int con_read_line(char *buf, int max)
{
    int n = 0, c;
    if (!in_redir) return -1;
    while ((c = in_byte()) >= 0 && c != '\n') if (c != '\r' && n < max - 1) buf[n++] = (char)c;
    buf[n] = 0;
    if (c < 0 && n == 0) return -1;
    return n;
}

void con_putc(int c)
{
    if (out_redir) { char ch = (char)c; out_put(&ch, 1); return; }
    /* the tee (web IDE console) sees what the serial side sees: not the
     * line editor's redraws */
    if (con_tee && mirror) { char ch = (char)c; con_tee(&ch, 1); }
    if (mirror) {
        if (c == '\n') hal_serial_write("\r\n", 2);
        else { char ch = (char)c; hal_serial_write(&ch, 1); }
    }
    put_char(c);
}

static void put_char(int c)
{
    c &= 0xFF;
    if (esc_state == 1) {
        if (c == '[') { esc_state = 2; esc_n = 0; esc_priv = 0; memset(esc_par, 0, sizeof esc_par); return; }
        esc_state = 0;
        if (c == 'c') { con_default_color(); con_clear(); }
        return;
    }
    if (esc_state == 2) {
        if (c >= '0' && c <= '9') {
            if (esc_n == 0) esc_n = 1;
            esc_par[esc_n - 1] = esc_par[esc_n - 1] * 10 + (c - '0');
            return;
        }
        if (c == ';') { if (esc_n == 0) esc_n = 1; if (esc_n < 8) esc_n++; return; }
        if (c == '?') { esc_priv = 1; return; }
        esc_state = 0;
        csi(c);
        return;
    }
    switch (c) {
    case 27: esc_state = 1; return;
    case '\n': newline(); return;
    case '\r': cx = 0; return;
    case '\b': if (cx > 0) { cx--; } return;
    case '\t': do put_raw(' '); while (cx % 4 && cx < cols); return;
    case 7: con_bell(); return;
    case 12: con_clear(); return;
    default:
        if (c < 32) return;
        put_raw(c);
    }
}

void con_write(const char *s, int n)
{
    int i;
    if (out_redir) { if (n > 0) out_put(s, n); return; }
    if (con_tee && mirror && n > 0) con_tee(s, n);
    if (mirror) {
        /* the serial side wants CR LF */
        int start = 0;
        for (i = 0; i < n; i++) {
            if (s[i] == '\n') {
                if (i > start) hal_serial_write(s + start, i - start);
                hal_serial_write("\r\n", 2);
                start = i + 1;
            }
        }
        if (n > start) hal_serial_write(s + start, n - start);
    }
    for (i = 0; i < n; i++) put_char((unsigned char)s[i]);
}

void con_puts(const char *s) { con_write(s, (int)strlen(s)); }

int con_vprintf(const char *fmt, va_list ap)
{
    char buf[256];
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    if (n > (int)sizeof buf - 1) n = sizeof buf - 1;
    if (n > 0) con_write(buf, n);
    return n;
}

int con_printf(const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = con_vprintf(fmt, ap);
    va_end(ap);
    return n;
}

void con_put_at(int x, int y, int ch, int a)
{
    if (x < 0 || y < 0 || x >= cols || y >= CON_ROWS) return;
    cell_t v = (cell_t)((ch & 0xFF) | ((a & 0xFF) << 8));
    if (grid[y][x] != v) { grid[y][x] = v; mark(y); }
}

void con_fill_rect(int x, int y, int w, int h, int ch, int a)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++) con_put_at(i, j, ch, a);
}

void con_text_at(int x, int y, const char *s, int a, int maxw)
{
    int i;
    for (i = 0; s[i] && i < maxw; i++) con_put_at(x + i, y, (unsigned char)s[i], a);
}

cell_t con_get_at(int x, int y)
{
    if (x < 0 || y < 0 || x >= cols || y >= CON_ROWS) return 0;
    return grid[y][x];
}

void con_place_cursor(int x, int y)
{
    if (place_y >= 0) mark(place_y);
    place_x = x;
    place_y = y;
    if (y >= 0) mark(y);
}

/* one squiggle under part of a row (the editor's error mark); row -1 = none */
static int ul_row = -1, ul_x0, ul_x1, ul_col;
void con_underline(int row, int x0, int x1, int colour)
{
    if (row == ul_row && x0 == ul_x0 && x1 == ul_x1 && colour == ul_col) return;
    if (ul_row >= 0) mark(ul_row);
    ul_row = row; ul_x0 = x0; ul_x1 = x1; ul_col = colour;
    if (row >= 0) mark(row);
}

void con_flush(void)
{
    int r, crow, ccol;
    if (place_y >= 0) { crow = place_y; ccol = place_x; }
    else { crow = cy; ccol = cx < cols ? cx : cols - 1; }
    if (!cur_on || !blink_phase) crow = -1;
    if (crow != last_cur_row) {
        mark(last_cur_row);
        mark(crow);
        last_cur_row = crow;
    }
    for (r = 0; r < CON_ROWS; r++) {
        if (!dirty[r]) continue;
        dirty[r] = 0;
        hal_draw_row(r, grid[r], cols, r == crow ? ccol : -1, g_conf.cursor_style);
        if (r == ul_row && ul_x1 > ul_x0) {        /* a dotted line in the cell's bottom pixel row */
            int cw = cols >= 64 ? 5 : 8, x;
            for (x = ul_x0 * cw; x < ul_x1 * cw && x < 320; x += 2) hal_fill(x, r * 10 + 9, 1, 1, con_palette[ul_col & 15]);
        }
    }
}

/* ------------------------------------------------------------------ */
/* keyboard                                                            */
/* ------------------------------------------------------------------ */

static void kq_push(int k)
{
    int n = (kq_tail + 1) % 128;
    if (n == kq_head) return;
    kq[kq_tail] = k;
    kq_tail = n;
}

void con_unget(int k) { kq_push(k); }

static int kq_pop(void)
{
    int k;
    if (kq_head == kq_tail) return -1;
    k = kq[kq_head];
    kq_head = (kq_head + 1) % 128;
    return k;
}

static void key_click(void)
{
    if (g_conf.click && !g_conf.mute) hal_tone(g_conf.click_hz, g_conf.click_ms);
}

int con_inkey(void)
{
    int k;
    if (in_redir) {                     /* keys from a file; Esc at its end */
        do k = in_byte(); while (k == '\r');
        return k < 0 ? KEY_ESC : k;
    }
    k = kq_pop();
    if (k >= 0) return k;
    if (con_idle_hook) { con_idle_hook(); if ((k = kq_pop()) >= 0) return k; }
    k = hal_key();
    if (k == KEY_SHOT) { con_screenshot(0, 0); return -1; }
    if (k >= 0) key_click();
    return k;
}

int con_kbhit(void)
{
    int k;
    if (in_redir) return 1;
    if (kq_head != kq_tail) return 1;
    if (con_idle_hook) { con_idle_hook(); if (kq_head != kq_tail) return 1; }
    k = hal_key();
    if (k == KEY_SHOT) { con_screenshot(0, 0); return 0; }
    if (k < 0) return 0;
    key_click();
    kq_push(k);
    return 1;
}

static void kq_push_key(int k);

int con_poll_break(void)
{
    if (con_idle_hook) con_idle_hook();
    if (break_req) { break_req = 0; return 1; }
    return hal_poll_break(conf_is_break, kq_push_key);
}

/* keys found while looking for a break key: a screenshot is taken at once */
static void kq_push_key(int k)
{
    if (k == KEY_SHOT) con_screenshot(0, 0);
    else kq_push(k);
}

/* Ctrl+F2 or `screenshot`: the text screen as a 320x320 24-bit .bmp in
 * /files/screenshots (shot-0001.bmp, ...). Drawn from the character grid
 * with the screen's font, so pixel graphics drawn by programs are not in it.
 * Returns 1 and the file name in out (if given). */
extern const unsigned char font_8x10[256][10], font_5x10[256][10];

int con_screenshot(char *out, int cap)
{
    static const char dir[] = "/files/screenshots";
    char path[VFS_PATH];
    uint8_t hdr[54], *line;
    int n, r, y, c, x, cw = cols >= 64 ? 5 : 8, ok = 1;
    const unsigned char (*font)[10] = cols >= 64 ? font_5x10 : font_8x10;
    vfile *f;
    uint32_t size = 54 + 320u * 320u * 3u;
    if (!vfs_mounted()) return 0;
    vfs_mkdirs(dir);
    for (n = 1; n < 10000; n++) {
        snprintf(path, sizeof path, "%s/shot-%04d.bmp", dir, n);
        if (!vfs_stat(path, 0, 0)) break;
    }
    if (!(f = vfs_open(path, "w"))) return 0;
    if (!(line = (uint8_t *)malloc(320 * 3))) { vfs_close(f); return 0; }
    memset(hdr, 0, sizeof hdr);
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = (uint8_t)size; hdr[3] = (uint8_t)(size >> 8); hdr[4] = (uint8_t)(size >> 16);
    hdr[10] = 54; hdr[14] = 40;
    hdr[18] = 320 & 255; hdr[19] = 320 >> 8; hdr[22] = 320 & 255; hdr[23] = 320 >> 8;
    hdr[26] = 1; hdr[28] = 24;
    vfs_write(f, hdr, 54);
    for (y = 319; y >= 0 && ok; y--) {          /* a .bmp starts at the bottom */
        r = y / 10;
        memset(line, 0, 320 * 3);
        for (c = 0; c < cols && r < CON_ROWS; c++) {
            int ch = grid[r][c] & 0xFF, a = grid[r][c] >> 8;
            unsigned bits = font[ch][y % 10];
            for (x = 0; x < cw; x++) {
                uint16_t p = con_palette[(bits >> x) & 1 ? (a & 15) : ((a >> 4) & 15)];
                uint8_t *o = line + (c * cw + x) * 3;
                o[0] = (uint8_t)((p & 31) * 255 / 31);
                o[1] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
                o[2] = (uint8_t)((p >> 11) * 255 / 31);
            }
        }
        ok = vfs_write(f, line, 320 * 3) == 320 * 3;
    }
    free(line);
    vfs_close(f);
    if (!ok) { vfs_remove(path); return 0; }
    if (out) snprintf(out, (size_t)cap, "%s", path);
    if (!g_conf.mute) { hal_tone(1800, 30); hal_tone(2400, 30); hal_tone_off(); }
    return 1;
}

void hal_dump_screen(void) __attribute__((weak));

int con_getkey(void)
{
    int k;
    blink_phase = 1;
    blink_t = hal_millis();
    con_flush();
    if (place_y >= 0 && hal_dump_screen) hal_dump_screen();
    for (;;) {
        k = con_inkey();
        if (k >= 0) {
            if (!blink_phase) { blink_phase = 1; con_flush(); }
            return k;
        }
        if (hal_millis() - blink_t >= 500) {
            blink_t = hal_millis();
            blink_phase = !blink_phase;
            con_flush();
        }
        hal_sleep_ms(5);
    }
}

void con_bell(void)
{
    if (!g_conf.mute) hal_tone(880, 60);
}

/* con_getkey, but -1 after ms milliseconds with no key */
int con_getkey_ms(int ms)
{
    uint32_t t0 = hal_millis();
    int k;
    blink_phase = 1;
    blink_t = hal_millis();
    con_flush();
    if (place_y >= 0 && hal_dump_screen) hal_dump_screen();
    for (;;) {
        k = con_inkey();
        if (k >= 0) {
            if (!blink_phase) { blink_phase = 1; con_flush(); }
            return k;
        }
        if ((int)(hal_millis() - t0) >= ms) return -1;
        if (hal_millis() - blink_t >= 500) {
            blink_t = hal_millis();
            blink_phase = !blink_phase;
            con_flush();
        }
        hal_sleep_ms(5);
    }
}

/* video.c - the CGA on the 320x320 panel.
 *
 *   40-column text (modes 0, 1)   8x12 cells, the 8x10 font: 320x300
 *   80-column text (modes 2, 3)   setting "wide": the narrow 4x12 font
 *                                 (all 80 columns), or a 40-column window
 *                                 of 8x12 cells that follows the cursor
 *                                 (Shift+Left/Right move it)
 *   320x200 4 colours (4, 5)      each line once or twice: 320x300
 *   640x200 2 colours (6)         pairs of pixels averaged: 320x300
 *
 * The picture sits between a 10-pixel band at the top and a status band
 * at the bottom. Only rows that changed are sent to the panel.
 */
#include "mcmd.h"
#if MCMD_ENABLED
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char font_8x10[256][10];
extern const unsigned char font_5x10[256][10];
int bios_cursor_addr(void);
int bios_start_addr(void);
int bios_cursor_shape(void);
int bios_cga_color(void);
int bios_mode(void);

#define TOP 10
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
static const uint16_t pal[16] = {
    RGB(0, 0, 0), RGB(0, 0, 170), RGB(0, 170, 0), RGB(0, 170, 170),
    RGB(170, 0, 0), RGB(170, 0, 170), RGB(170, 85, 0), RGB(170, 170, 170),
    RGB(85, 85, 85), RGB(85, 85, 255), RGB(85, 255, 85), RGB(85, 255, 255),
    RGB(255, 85, 85), RGB(255, 85, 255), RGB(255, 255, 85), RGB(255, 255, 255)
};

static uint8_t *shadow;           /* what the panel shows, to find changes */
static uint16_t *line;            /* one row of pixels, 320 x 12 */
static int mode = 3, pan, last_cur = -1, last_shape = -1, last_start = -1, last_pan = -1;

int video_cols(void) { return mode <= 1 || mode == 4 || mode == 5 ? 40 : 80; }

static void status(void)
{
    char s[64];
    int i, x;
    uint16_t px[320 * 10];
    for (i = 0; i < 320 * 10; i++) px[i] = RGB(0, 0, 0);
    if (mode == 2 || mode == 3) {
        if (mc_cfg.wide) snprintf(s, sizeof s, "MCMD  80x25  columns %d-%d  Shift+arrows pan", pan + 1, pan + 40);
        else snprintf(s, sizeof s, "MCMD  80x25  Ctrl+Esc: back to Calc-IDE");
    } else if (mode <= 1) snprintf(s, sizeof s, "MCMD  40x25  Ctrl+Esc: back to Calc-IDE");
    else snprintf(s, sizeof s, "MCMD  %s  Ctrl+Esc: back to Calc-IDE", mode == 6 ? "640x200" : "320x200");
    for (i = 0, x = 2; s[i] && x + 5 <= 320; i++, x += 5) {
        int r, b;
        for (r = 0; r < 10; r++)
            for (b = 0; b < 5; b++)
                if (font_5x10[(uint8_t)s[i]][r] & (1 << b)) px[r * 320 + x + b] = RGB(110, 110, 110);
    }
    hal_blit(0, 310, 320, 10, px);
}

void video_init(void)
{
    if (!shadow) shadow = (uint8_t *)malloc(0x4000);
    if (!line) line = (uint16_t *)malloc(320 * 12 * sizeof(uint16_t));
    if (shadow) memset(shadow, 0xEE, 0x4000);
    hal_fill(0, 0, 320, 320, 0);
    last_cur = last_shape = last_start = last_pan = -1;
}

static void video_free(void) { free(shadow); free(line); shadow = 0; line = 0; }

void video_mode(int m)
{
    mode = m;
    pan = 0;
    if (shadow) memset(shadow, 0xEE, 0x4000);
    if (line) hal_fill(0, 0, 320, 320, 0);
    last_pan = -1;
}

void video_pan(int dir)
{
    if ((mode != 2 && mode != 3) || !mc_cfg.wide) return;
    pan += dir * 8;
    if (pan < 0) pan = 0;
    if (pan > 40) pan = 40;
    if (shadow) memset(shadow, 0xEE, 0x4000);
}

/* one text row (12 pixel lines) into line[] and to the panel */
static void text_row(int row, int start, int cw, int col0, int ncols, int cur)
{
    int c, y, shape = bios_cursor_shape();
    int blink = (gmem_rb(0x465) & 0x20) != 0;
    for (c = 0; c < ncols; c++) {
        int a = (start + (row * video_cols() + col0 + c) * 2) & 0x3FFF;
        int ch = gmem_vram[a], at = gmem_vram[a + 1];
        uint16_t fg = pal[at & 15], bg = pal[blink ? (at >> 4) & 7 : at >> 4];
        int box = ch >= 0xB0 && ch <= 0xDF;
        for (y = 0; y < 12; y++) {
            int gy = y - 1;
            uint8_t bits;
            uint16_t *p = line + y * 320 + c * cw;
            int b;
            if (gy < 0) gy = box ? 0 : -1;
            if (gy > 9) gy = box ? 9 : -1;
            bits = gy < 0 ? 0 : (cw == 8 ? font_8x10[ch][gy] : font_5x10[ch][gy]);
            for (b = 0; b < cw; b++) p[b] = (bits >> b) & 1 ? fg : bg;
        }
        if (cur == col0 + c && !(shape & 0x2000)) {
            int s = (shape >> 8) & 31, e = shape & 31;
            if (s <= e && s < 8) {
                int y0 = 1 + s * 10 / 8, y1 = 1 + (e + 1) * 10 / 8;
                if (y1 > 12) y1 = 12;
                for (y = y0; y < y1; y++) {
                    int b;
                    for (b = 0; b < cw; b++) line[y * 320 + c * cw + b] = fg;
                }
            }
        }
    }
    hal_blit(0, TOP + row * 12, ncols * cw, 12, line);
}

static void gfx_refresh(int force)
{
    int y;
    uint16_t c4[4];
    int color = bios_cga_color(), bgc = color & 15, hi = (color & 0x10) ? 8 : 0;
    if (mode == 6) { c4[0] = pal[0]; c4[1] = pal[color & 15 ? color & 15 : 15]; }
    else if (color & 0x20) { c4[0] = pal[bgc]; c4[1] = pal[3 + hi]; c4[2] = pal[5 + hi]; c4[3] = pal[7 + hi]; }
    else { c4[0] = pal[bgc]; c4[1] = pal[2 + hi]; c4[2] = pal[4 + hi]; c4[3] = pal[6 + hi]; }
    /* 200 source lines to 300 panel lines: in groups of 2 -> 3 */
    for (y = 0; y < 200; y += 2) {
        int k, changed = force;
        uint32_t o0 = (uint32_t)((y >> 1) * 80), o1 = 0x2000 + o0;
        if (!changed && (memcmp(shadow + o0, gmem_vram + o0, 80) || memcmp(shadow + o1, gmem_vram + o1, 80))) changed = 1;
        if (!changed) continue;
        memcpy(shadow + o0, gmem_vram + o0, 80);
        memcpy(shadow + o1, gmem_vram + o1, 80);
        for (k = 0; k < 2; k++) {
            const uint8_t *src = gmem_vram + (k ? o1 : o0);
            uint16_t *p = line + k * 320;
            int x;
            if (mode == 6) {
                uint16_t mid = (uint16_t)(((c4[1] >> 1) & 0x7BEF) + ((c4[0] >> 1) & 0x7BEF));
                for (x = 0; x < 320; x++) {
                    int a = (src[x >> 2] >> (7 - (x & 3) * 2)) & 1, b = (src[x >> 2] >> (6 - (x & 3) * 2)) & 1;
                    p[x] = a && b ? c4[1] : a || b ? mid : c4[0];
                }
            } else
                for (x = 0; x < 320; x++) p[x] = c4[(src[x >> 2] >> (6 - (x & 3) * 2)) & 3];
        }
        memcpy(line + 2 * 320, line + 1 * 320, 320 * sizeof(uint16_t));
        hal_blit(0, TOP + y / 2 * 3, 320, 3, line);
    }
}

void video_refresh(int force)
{
    int cur, start, shape, r;
    if (!shadow || !line) return;
    if (force || last_pan != pan) status();
    if (mode >= 4 && mode <= 6) {
        if (gmem_vram_dirty || force) gfx_refresh(force);
        gmem_vram_dirty = 0;
        last_pan = pan;
        return;
    }
    start = bios_start_addr() * 2;
    cur = bios_cursor_addr() - bios_start_addr();
    shape = bios_cursor_shape();
    if (!gmem_vram_dirty && !force && cur == last_cur && shape == last_shape && start == last_start && pan == last_pan) return;
    {
        int cols = video_cols(), wide = cols == 80, cw = wide && !mc_cfg.wide ? 4 : 8;
        int ncols = wide && mc_cfg.wide ? 40 : cols, crow = cur / cols, ccol = cur % cols;
        if (wide && mc_cfg.wide && cur >= 0 && cur < 2000) {     /* keep the cursor in the window */
            if (ccol < pan) pan = ccol / 8 * 8;
            if (ccol >= pan + 40) pan = (ccol - 32) / 8 * 8;
            if (pan > 40) pan = 40;
            if (pan != last_pan) { force = 1; status(); }
        }
        for (r = 0; r < 25; r++) {
            int a = (start + r * cols * 2) & 0x3FFF, n = cols * 2, dirty = force;
            if (!dirty && a + n <= 0x4000 && memcmp(shadow + a, gmem_vram + a, (size_t)n)) dirty = 1;
            if (!dirty && a + n > 0x4000) dirty = 1;
            if (!dirty && (r == crow || r == last_cur / cols) && (cur != last_cur || shape != last_shape)) dirty = 1;
            if (start != last_start) dirty = 1;
            if (!dirty) continue;
            if (a + n <= 0x4000) memcpy(shadow + a, gmem_vram + a, (size_t)n);
            text_row(r, start, cw, wide && mc_cfg.wide ? pan : 0, ncols, r == crow ? ccol : -1);
        }
    }
    gmem_vram_dirty = 0;
    last_cur = cur; last_shape = shape; last_start = start; last_pan = pan;
}

void video_text_dump(char *out, int cap)
{
    int r, c, n = 0, cols = video_cols(), start = bios_start_addr() * 2;
    for (r = 0; r < 25 && n < cap - 1; r++) {
        int end = n;
        for (c = 0; c < cols && n < cap - 2; c++) {
            int ch = gmem_vram[(start + (r * cols + c) * 2) & 0x3FFF];
            out[n++] = (char)(ch >= 32 && ch < 127 ? ch : ch == 0 ? ' ' : '?');
            if (ch > 32 && ch != 0) end = n;
        }
        n = end;
        out[n++] = '\n';
    }
    out[n] = 0;
}

void video_done(void) { video_free(); }
#endif

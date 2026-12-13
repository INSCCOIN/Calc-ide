// game.h - sprites, tile maps, a double-buffered screen, held keys and
// sound effects for PicoCalc games.        #include <game.h>
// Installed to /include by the game package (pkg install game).
//
// The screen
//   g_init(160, 160, 2);     a 160x160 back buffer shown 2x (25 KB of memory);
//                            g_init(320, 320, 1) is full size (100 KB)
//   g_clear(c)  g_pset(x, y, c)  g_get(x, y)  g_rect(x, y, w, h, c)
//   g_box(x, y, w, h, c)     an outline        g_line(x0, y0, x1, y1, c)
//   g_text(x, y, "SCORE 10", c)  3x5 letters (A-Z 0-9 and .:-!?/+()*^=,<>_%'[]&|~#$@;"{}\)
//   g_show()                 send the changed part of the buffer to the screen:
//                            only the pixels that differ from the last frame
//   g_redraw()               send the whole buffer next time (after drawing
//                            on the screen yourself)
//   g_frame(30)              g_show(), then wait for the next of 30 frames a
//                            second; also runs the sound effects. Returns the
//                            milliseconds the frame took before waiting.
// Colours are numbers 0-255 into g_pal[] (RGB565, change it with
// g_color(n, r, g, b)). 0-15 are the 16 classic PC colours: G_BLACK, G_BLUE,
// G_GREEN, G_CYAN, G_RED, G_MAGENTA, G_BROWN, G_GRAY, G_DARKGRAY, G_LBLUE,
// G_LGREEN, G_LCYAN, G_LRED, G_PINK, G_YELLOW, G_WHITE.
//
// Sprites (colour 0 is see-through)
//   char *ship[] = {"..F..", ".FFF.", "FF.FF"};   one string a row,
//   Sprite s = g_sprite_make(ship, 3);            0-9 A-F = colours 0-15,
//                                                 '.' or ' ' = see-through
//   g_sprite(&s, x, y, flip)  flip: 0, G_FLIPX, G_FLIPY or both
//   g_hit(ax, ay, aw, ah, bx, by, bw, bh)   1 if two boxes overlap
//
// Tile maps
//   Tilemap m = g_map_make(cols, rows, tiles, tile_w, tile_h);
//   m.tiles[i] is a Sprite (all tile_w x tile_h); cells hold tile numbers,
//   0 = empty. g_map_set(&m, cx, cy, t)  g_map_get(&m, cx, cy)
//   g_map_at(&m, px, py)     the tile under a pixel of the map
//   g_map_draw(&m, scroll_x, scroll_y)   draw it, scrolled
//
// Keys
//   g_key(KEY_LEFT)          1 while the key is held down
//   g_pressed(' ')           1 only on the frame the key goes down
//
// Sound effects (they play while the game runs; g_frame moves them on)
//   g_sfx(from_hz, to_hz, ms)   a sweep        g_noise(ms)   a crash
//   g_sfx_jump()  g_sfx_coin()  g_sfx_hit()  g_sfx_boom()  g_sfx_stop()
#ifndef GAME_H
#define GAME_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

#define G_BLACK 0
#define G_BLUE 1
#define G_GREEN 2
#define G_CYAN 3
#define G_RED 4
#define G_MAGENTA 5
#define G_BROWN 6
#define G_GRAY 7
#define G_DARKGRAY 8
#define G_LBLUE 9
#define G_LGREEN 10
#define G_LCYAN 11
#define G_LRED 12
#define G_PINK 13
#define G_YELLOW 14
#define G_WHITE 15
#define G_FLIPX 1
#define G_FLIPY 2

typedef struct { int w, h; unsigned char *px; } Sprite;
typedef struct { int cols, rows, tw, th; unsigned char *cells; Sprite *tiles; } Tilemap;

unsigned char *g_buf;           // the back buffer, g_w x g_h colour numbers
int g_w, g_h, g_scale = 1;
unsigned short g_pal[256];
int g_dirty0 = 99999, g_dirty1 = -1;    // rows changed since g_show
int g_ox, g_oy;                 // where the buffer sits on the screen
unsigned char *g_last;          // what the screen shows now, for g_show to compare
static unsigned short g__lastpal[256];

static int g__frame_t;
static int g__sfx_t0, g__sfx_ms, g__sfx_f0, g__sfx_f1, g__sfx_noise;
static char g__prev[512];

void g_color(int n, int r, int g, int b) { g_pal[n & 255] = (unsigned short)rgb(r, g, b); }

static void g__mark(int y0, int y1)
{
    if (y0 < 0) y0 = 0;
    if (y1 >= g_h) y1 = g_h - 1;
    if (y0 < g_dirty0) g_dirty0 = y0;
    if (y1 > g_dirty1) g_dirty1 = y1;
}

int g_init(int w, int h, int scale)
{
    static int cga[48] = {0,0,0, 0,0,170, 0,170,0, 0,170,170, 170,0,0, 170,0,170, 170,85,0, 170,170,170,
                          85,85,85, 85,85,255, 85,255,85, 85,255,255, 255,85,85, 255,85,255, 255,255,85, 255,255,255};
    int i;
    if (scale < 1) scale = 1;
    if (w * scale > 320) w = 320 / scale;
    if (h * scale > 320) h = 320 / scale;
    if (g_buf) free(g_buf);
    if (g_last) free(g_last);
    g_buf = malloc(w * h);
    g_last = malloc(w * h);     // no room for it: g_show sends whole rows
    if (!g_buf) { printf("game: not enough memory for a %dx%d screen\n", w, h); exit(1); }
    g_w = w; g_h = h; g_scale = scale;
    g_ox = (320 - w * scale) / 2;
    g_oy = (320 - h * scale) / 2;
    for (i = 0; i < 16; i++) g_color(i, cga[i * 3], cga[i * 3 + 1], cga[i * 3 + 2]);
    for (i = 16; i < 256; i++) g_color(i, (i & 0xE0), (i & 0x1C) << 3, (i & 3) << 6);   // 3-3-2 colours
    cursor(0);
    cls();
    fillrect(0, 0, 320, 320, 0);
    memset(g_buf, 0, w * h);
    g__mark(0, h - 1);
    g__frame_t = millis();
    return 1;
}

void g_clear(int c) { memset(g_buf, c, g_w * g_h); g__mark(0, g_h - 1); }

void g_pset(int x, int y, int c)
{
    if (x < 0 || y < 0 || x >= g_w || y >= g_h) return;
    g_buf[y * g_w + x] = (unsigned char)c;
    g__mark(y, y);
}

int g_get(int x, int y)
{
    if (x < 0 || y < 0 || x >= g_w || y >= g_h) return 0;
    return g_buf[y * g_w + x];
}

void g_rect(int x, int y, int w, int h, int c)
{
    int r;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g_w) w = g_w - x;
    if (y + h > g_h) h = g_h - y;
    if (w <= 0 || h <= 0) return;
    for (r = 0; r < h; r++) memset(g_buf + (y + r) * g_w + x, c, w);
    g__mark(y, y + h - 1);
}

void g_box(int x, int y, int w, int h, int c)
{
    g_rect(x, y, w, 1, c);
    g_rect(x, y + h - 1, w, 1, c);
    g_rect(x, y, 1, h, c);
    g_rect(x + w - 1, y, 1, h, c);
}

void g_line(int x0, int y0, int x1, int y1, int c)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, e2;
    for (;;) {
        g_pset(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

// 3x5 letters: 15 bits a glyph, top row first
static char *g__chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-!?/+ ()*^=,<>_%'[]&|~#$@;\"{}\\";
static int g__font[68] = {
    0x5BEF, 0x3AEB, 0x724F, 0x3B6B, 0x72CF, 0x12CF, 0x7B4F, 0x5BED, 0x7497, 0x7B24, 0x5AED, 0x7249, 0x5BFD,
    0x5B6B, 0x7B6F, 0x13EF, 0x4F6F, 0x5AEF, 0x79CF, 0x2497, 0x7B6D, 0x2B6D, 0x5FED, 0x5AAD, 0x24AD, 0x72A7,
    0x7B6F, 0x749A, 0x73E7, 0x79E7, 0x49ED, 0x79CF, 0x7BCF, 0x2527, 0x7BEF, 0x79EF, 0x2000, 0x0410, 0x01C0,
    0x2092, 0x20A7, 0x12A4, 0x05D0, 0x0000,
    0x224A, 0x2922, 0x0AA8, 0x002A, 0x0E38, 0x1400, 0x4454, 0x1511, 0x7000, 0x52A5, 0x0012, 0x324B, 0x6926, 0x6AAA, 0x2492, 0x00F0, 0x5F7D, 0x3C9E, 0x73EF, 0x1410, 0x002D, 0x6456, 0x3513, 0x4889
};

int g_text(int x, int y, char *s, int c)
{
    int i, r, b, x0 = x;
    for (i = 0; s[i]; i++) {
        int ch = toupper(s[i]), k;
        char *p = strchr(g__chars, ch);
        if (s[i] == '\n') { x = x0; y += 6; continue; }
        k = p && ch ? (int)(p - g__chars) : 43;
        for (r = 0; r < 5; r++)
            for (b = 0; b < 3; b++)
                if ((g__font[k] >> (r * 3 + b)) & 1) g_pset(x + b, y + r, c);
        x += 4;
    }
    return x;
}

void g_redraw(void)
{
    g__lastpal[0] = (unsigned short)~g_pal[0];   // makes g_show send it all
    g__mark(0, g_h - 1);
}

void g_show(void)
{
    int full = !g_last;
    if (g_last && memcmp(g__lastpal, g_pal, sizeof g_pal)) {   // new colours: everything changes
        memcpy(g__lastpal, g_pal, sizeof g_pal);
        g__mark(0, g_h - 1);
        full = 1;
    }
    if (g_dirty1 >= g_dirty0 && !full)
        show8(g_ox, g_oy + g_dirty0 * g_scale, g_w, g_dirty1 - g_dirty0 + 1, g_buf + g_dirty0 * g_w,
              g_last + g_dirty0 * g_w, g_pal, g_scale);
    else if (g_dirty1 >= g_dirty0) {
        if (g_last) memcpy(g_last + g_dirty0 * g_w, g_buf + g_dirty0 * g_w, (g_dirty1 - g_dirty0 + 1) * g_w);
        blit8(g_ox, g_oy + g_dirty0 * g_scale, g_w, g_dirty1 - g_dirty0 + 1, g_buf + g_dirty0 * g_w, g_pal, g_scale);
    }
    g_dirty0 = 99999;
    g_dirty1 = -1;
}

// ---- sound effects ----
void g_sfx(int from_hz, int to_hz, int ms)
{
    g__sfx_t0 = millis();
    g__sfx_ms = ms > 0 ? ms : 1;
    g__sfx_f0 = from_hz;
    g__sfx_f1 = to_hz;
    g__sfx_noise = 0;
    beep(from_hz, 0);
}

void g_noise(int ms) { g_sfx(200, 80, ms); g__sfx_noise = 1; }
void g_sfx_stop(void) { g__sfx_ms = 0; beep(0, 0); }
void g_sfx_jump(void) { g_sfx(300, 900, 150); }
void g_sfx_coin(void) { g_sfx(1200, 2000, 90); }
void g_sfx_hit(void) { g_sfx(600, 150, 180); }
void g_sfx_boom(void) { g_noise(350); }

void g_sound(void)
{
    int t, f;
    if (!g__sfx_ms) return;
    t = millis() - g__sfx_t0;
    if (t >= g__sfx_ms) { g_sfx_stop(); return; }
    f = g__sfx_f0 + (g__sfx_f1 - g__sfx_f0) * t / g__sfx_ms;
    if (g__sfx_noise) f = f / 2 + rand() % (f + 1);
    beep(f > 20 ? f : 20, 0);
}

int g_frame(int fps)
{
    int now, used, want = 1000 / (fps > 0 ? fps : 30);
    g_show();
    g_sound();
    now = millis();
    used = now - g__frame_t;
    if (used < want) delay(want - used);
    g__frame_t = millis();
    return used;
}

// ---- keys ----
int g_key(int k) { return keydown(k); }

int g_pressed(int k)
{
    int d = keydown(k), i = k & 511, r = d && !g__prev[i];
    g__prev[i] = (char)d;
    return r;
}

// ---- sprites ----
static int g__hex(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 0;
}

Sprite g_sprite_make(char **rows, int h)
{
    Sprite s;
    int x, y, w = 0;
    for (y = 0; y < h; y++) if ((int)strlen(rows[y]) > w) w = strlen(rows[y]);
    s.w = w; s.h = h;
    s.px = malloc(w * h);
    if (!s.px) { printf("game: out of memory for a sprite\n"); exit(1); }
    memset(s.px, 0, w * h);
    for (y = 0; y < h; y++)
        for (x = 0; rows[y][x]; x++) s.px[y * w + x] = (unsigned char)g__hex(rows[y][x]);
    return s;
}

void g_sprite(Sprite *s, int x, int y, int flip)
{
    int r, c, x0 = 0, x1 = s->w, y0 = 0, y1 = s->h;
    if (x >= g_w || y >= g_h || x + s->w <= 0 || y + s->h <= 0) return;
    if (x < 0) x0 = -x;
    if (y < 0) y0 = -y;
    if (x + x1 > g_w) x1 = g_w - x;
    if (y + y1 > g_h) y1 = g_h - y;
    for (r = y0; r < y1; r++) {
        unsigned char *src = s->px + (flip & G_FLIPY ? s->h - 1 - r : r) * s->w;
        unsigned char *dst = g_buf + (y + r) * g_w + x;
        for (c = x0; c < x1; c++) {
            int v = src[flip & G_FLIPX ? s->w - 1 - c : c];
            if (v) dst[c] = (unsigned char)v;
        }
    }
    g__mark(y + y0, y + y1 - 1);
}

int g_hit(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

// ---- tile maps ----
Tilemap g_map_make(int cols, int rows, Sprite *tiles, int tw, int th)
{
    Tilemap m;
    m.cols = cols; m.rows = rows; m.tw = tw; m.th = th; m.tiles = tiles;
    m.cells = malloc(cols * rows);
    if (!m.cells) { printf("game: out of memory for a map\n"); exit(1); }
    memset(m.cells, 0, cols * rows);
    return m;
}

void g_map_set(Tilemap *m, int cx, int cy, int t)
{
    if (cx >= 0 && cy >= 0 && cx < m->cols && cy < m->rows) m->cells[cy * m->cols + cx] = (unsigned char)t;
}

int g_map_get(Tilemap *m, int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= m->cols || cy >= m->rows) return 0;
    return m->cells[cy * m->cols + cx];
}

int g_map_at(Tilemap *m, int px, int py)
{
    if (px < 0 || py < 0) return 0;
    return g_map_get(m, px / m->tw, py / m->th);
}

// tiles are drawn opaque, a row of a tile at a time (fast); empty cells are
// left as they are
void g_map_draw(Tilemap *m, int sx, int sy)
{
    int cx0 = sx / m->tw, cy0 = sy / m->th, cx, cy;
    if (sx < 0) cx0 = -((-sx + m->tw - 1) / m->tw);
    if (sy < 0) cy0 = -((-sy + m->th - 1) / m->th);
    for (cy = cy0; cy * m->th - sy < g_h; cy++)
        for (cx = cx0; cx * m->tw - sx < g_w; cx++) {
            int t = g_map_get(m, cx, cy), x = cx * m->tw - sx, y = cy * m->th - sy, r, a, b;
            Sprite *s;
            if (!t) continue;
            s = &m->tiles[t];
            a = x < 0 ? -x : 0;
            b = x + m->tw > g_w ? g_w - x : m->tw;
            if (b <= a) continue;
            for (r = 0; r < m->th; r++) {
                if (y + r < 0 || y + r >= g_h) continue;
                memcpy(g_buf + (y + r) * g_w + x + a, s->px + r * s->w + a, b - a);
            }
        }
    g__mark(0, g_h - 1);
}
#endif

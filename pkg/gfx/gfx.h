// gfx.h - 2D drawing on top of game.h: shapes, fills, clipping, big text,
// gradients, palettes and BMP images.            #include <gfx.h>
// Installed to /include by the gfx package (pkg install gfx; it brings game).
//
// Start with g_init(w, h, scale) from game.h, draw, then g_show() or
// g_frame(fps). Colours are palette numbers 0-255 (see game.h).
//
// Shapes (o = outline, f = filled)
//   g_circle(cx, cy, r, c)        g_disc(cx, cy, r, c)
//   g_ellipse(cx, cy, rx, ry, c)  g_fill_ellipse(cx, cy, rx, ry, c)
//   g_tri(x0, y0, x1, y1, x2, y2, c)   g_fill_tri(...)
//   g_poly(xs, ys, n, c)          g_fill_poly(xs, ys, n, c)   any polygon
//   g_round_rect(x, y, w, h, r, c)     g_fill_round_rect(x, y, w, h, r, c)
//   g_thick_line(x0, y0, x1, y1, width, c)
//   g_hline(x, y, w, c)  g_vline(x, y, h, c)
//   g_flood(x, y, c)              fill the area around (x, y)
// Clipping: everything in gfx.h (not game.h's g_pset/g_rect) stays inside
//   g_clip(x, y, w, h)            g_noclip()
// Colours and palettes
//   g_rgb(r, g, b)                the nearest of the 256 colours
//   g_ramp(first, n, r0, g0, b0, r1, g1, b1)   n colours fading from one to another
//   g_gradient(x, y, w, h, first, n, vertical)  a box through those n colours
//   g_fade(percent)               dim the whole palette (100 = normal)
//   g_save_pal(buf) / g_load_pal(buf)   256 unsigned shorts
// Text
//   g_big_text(x, y, "HI", c, scale)   game.h's 3x5 letters, scale times bigger
//   g_text_width("HI", scale)
//   g_printf(x, y, c, "SCORE %d", n)   g_text with printf formatting
// Pixels
//   g_copy(sx, sy, w, h, dx, dy)  copy a block (overlapping is fine)
//   g_scroll(dx, dy, fill)        move the whole buffer
//   g_replace(from, to)           recolour every pixel of one colour
// Images
//   g_bmp(path, x, y)             draw an 8-bit or 24-bit .bmp (colours are
//                                 matched to the palette); returns 1 if it worked
#ifndef GFX_H
#define GFX_H
#include <game.h>
#include <math.h>

int g_cx0, g_cy0, g_cx1 = 99999, g_cy1 = 99999;     // the clip box, inclusive

void g_clip(int x, int y, int w, int h)
{
    g_cx0 = x < 0 ? 0 : x;
    g_cy0 = y < 0 ? 0 : y;
    g_cx1 = x + w - 1;
    g_cy1 = y + h - 1;
}

void g_noclip(void) { g_cx0 = 0; g_cy0 = 0; g_cx1 = 99999; g_cy1 = 99999; }

static int g__x1(void) { return g_cx1 < g_w - 1 ? g_cx1 : g_w - 1; }
static int g__y1(void) { return g_cy1 < g_h - 1 ? g_cy1 : g_h - 1; }

// the buffer and clip box as the firmware's fill_tri8 / hline8 want them
int g__dim[6];
static int *g__d(void)
{
    g__dim[0] = g_w; g__dim[1] = g_h; g__dim[2] = g_cx0; g__dim[3] = g_cy0; g__dim[4] = g__x1(); g__dim[5] = g__y1();
    return g__dim;
}

void g_plot(int x, int y, int c)
{
    if (x < g_cx0 || y < g_cy0 || x > g__x1() || y > g__y1()) return;
    g_buf[y * g_w + x] = (unsigned char)c;
    g__mark(y, y);
}

void g_hline(int x, int y, int w, int c)
{
    if (hline8(g_buf, g__d(), x, y, w, c)) g__mark(y, y);
}

void g_vline(int x, int y, int h, int c)
{
    int i;
    for (i = 0; i < h; i++) g_plot(x, y + i, c);
}

void g_cline(int x0, int y0, int x1, int y1, int c)     // a clipped line
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, e2;
    for (;;) {
        g_plot(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

void g_circle(int cx, int cy, int r, int c)
{
    int x = r, y = 0, e = 1 - r;
    if (r < 0) return;
    while (x >= y) {
        g_plot(cx + x, cy + y, c); g_plot(cx - x, cy + y, c);
        g_plot(cx + x, cy - y, c); g_plot(cx - x, cy - y, c);
        g_plot(cx + y, cy + x, c); g_plot(cx - y, cy + x, c);
        g_plot(cx + y, cy - x, c); g_plot(cx - y, cy - x, c);
        y++;
        if (e < 0) e += 2 * y + 1;
        else { x--; e += 2 * (y - x) + 1; }
    }
}

void g_disc(int cx, int cy, int r, int c)
{
    int x = r, y = 0, e = 1 - r;
    if (r < 0) return;
    while (x >= y) {
        g_hline(cx - x, cy + y, 2 * x + 1, c);
        g_hline(cx - x, cy - y, 2 * x + 1, c);
        g_hline(cx - y, cy + x, 2 * y + 1, c);
        g_hline(cx - y, cy - x, 2 * y + 1, c);
        y++;
        if (e < 0) e += 2 * y + 1;
        else { x--; e += 2 * (y - x) + 1; }
    }
}

static void g__ellipse(int cx, int cy, int rx, int ry, int c, int fill)
{
    int x, y, last = rx;
    if (rx < 0 || ry < 0) return;
    if (!ry) { g_hline(cx - rx, cy, 2 * rx + 1, c); return; }
    for (y = 0; y <= ry; y++) {
        // the half width at this row
        x = (int)(rx * sqrt(1.0 - (double)(y * y) / ((double)ry * ry)) + 0.5);
        if (fill) { g_hline(cx - x, cy + y, 2 * x + 1, c); if (y) g_hline(cx - x, cy - y, 2 * x + 1, c); }
        else {
            int a = x, b = last > x ? last - 1 : x;     // join steep parts
            if (y == 0) b = x;
            g_hline(cx + a, cy + y, b - a + 1, c); g_hline(cx - b, cy + y, b - a + 1, c);
            g_hline(cx + a, cy - y, b - a + 1, c); g_hline(cx - b, cy - y, b - a + 1, c);
        }
        last = x;
    }
    if (!fill) { g_hline(cx - last, cy + ry, 2 * last + 1, c); g_hline(cx - last, cy - ry, 2 * last + 1, c); }
}

void g_ellipse(int cx, int cy, int rx, int ry, int c) { g__ellipse(cx, cy, rx, ry, c, 0); }
void g_fill_ellipse(int cx, int cy, int rx, int ry, int c) { g__ellipse(cx, cy, rx, ry, c, 1); }

void g_tri(int x0, int y0, int x1, int y1, int x2, int y2, int c)
{
    g_cline(x0, y0, x1, y1, c);
    g_cline(x1, y1, x2, y2, c);
    g_cline(x2, y2, x0, y0, c);
}

void g_fill_tri(int x0, int y0, int x1, int y1, int x2, int y2, int c)
{
    int t, y, xa, xb;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y0 > y2) { t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
    if (y1 > y2) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y2 == y0) {
        xa = x0; xb = x0;
        if (x1 < xa) xa = x1; if (x2 < xa) xa = x2;
        if (x1 > xb) xb = x1; if (x2 > xb) xb = x2;
        g_hline(xa, y0, xb - xa + 1, c);
        return;
    }
    {
        // the firmware fills it (corners on pixel centres, in 1/16 pixel);
        // the bottom row and right edge are drawn too, like g_tri's outline
        int v[9], r, dy = y2 > y0 ? 16 : 0;
        v[0] = x0 * 16 + 8; v[1] = y0 * 16 + 8; v[2] = 0;
        v[3] = x1 * 16 + 8; v[4] = y1 * 16 + 8; v[5] = 0;
        v[6] = x2 * 16 + 8; v[7] = y2 * 16 + 8 + dy - 15; v[8] = 0;
        r = fill_tri8(g_buf, 0, g__d(), v, c, 0);
        if (r >= 0) g__mark(r >> 16, r & 65535);
    }
}

void g_poly(int *xs, int *ys, int n, int c)
{
    int i;
    for (i = 0; i < n; i++) g_cline(xs[i], ys[i], xs[(i + 1) % n], ys[(i + 1) % n], c);
}

// even-odd scanline fill: any polygon, even crossed ones
void g_fill_poly(int *xs, int *ys, int n, int c)
{
    int miny = 99999, maxy = -99999, i, j, y, k, nx[64], t;
    if (n < 3) return;
    for (i = 0; i < n; i++) { if (ys[i] < miny) miny = ys[i]; if (ys[i] > maxy) maxy = ys[i]; }
    if (miny < g_cy0) miny = g_cy0;
    if (maxy > g__y1()) maxy = g__y1();
    for (y = miny; y <= maxy; y++) {
        k = 0;
        for (i = 0; i < n; i++) {
            int ax = xs[i], ay = ys[i], bx = xs[(i + 1) % n], by = ys[(i + 1) % n];
            if ((ay <= y && by > y) || (by <= y && ay > y))
                if (k < 64) nx[k++] = ax + (y - ay) * (bx - ax) / (by - ay);
        }
        for (i = 1; i < k; i++)         // sort the crossings
            for (j = i; j > 0 && nx[j - 1] > nx[j]; j--) { t = nx[j]; nx[j] = nx[j - 1]; nx[j - 1] = t; }
        for (i = 0; i + 1 < k; i += 2) g_hline(nx[i], y, nx[i + 1] - nx[i] + 1, c);
    }
}

void g_round_rect(int x, int y, int w, int h, int r, int c)
{
    int px = r, py = 0, e = 1 - r;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    px = r; e = 1 - r;
    g_hline(x + r, y, w - 2 * r, c);
    g_hline(x + r, y + h - 1, w - 2 * r, c);
    g_vline(x, y + r, h - 2 * r, c);
    g_vline(x + w - 1, y + r, h - 2 * r, c);
    while (px >= py) {
        g_plot(x + r - px, y + r - py, c); g_plot(x + r - py, y + r - px, c);
        g_plot(x + w - 1 - r + px, y + r - py, c); g_plot(x + w - 1 - r + py, y + r - px, c);
        g_plot(x + r - px, y + h - 1 - r + py, c); g_plot(x + r - py, y + h - 1 - r + px, c);
        g_plot(x + w - 1 - r + px, y + h - 1 - r + py, c); g_plot(x + w - 1 - r + py, y + h - 1 - r + px, c);
        py++;
        if (e < 0) e += 2 * py + 1;
        else { px--; e += 2 * (py - px) + 1; }
    }
}

void g_fill_round_rect(int x, int y, int w, int h, int r, int c)
{
    int px, py = 0, e;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    px = r; e = 1 - r;
    for (py = r; py < h - r; py++) g_hline(x, y + py, w, c);
    py = 0;
    while (px >= py) {
        g_hline(x + r - px, y + r - py, w - 2 * r + 2 * px, c);
        g_hline(x + r - py, y + r - px, w - 2 * r + 2 * py, c);
        g_hline(x + r - px, y + h - 1 - r + py, w - 2 * r + 2 * px, c);
        g_hline(x + r - py, y + h - 1 - r + px, w - 2 * r + 2 * py, c);
        py++;
        if (e < 0) e += 2 * py + 1;
        else { px--; e += 2 * (py - px) + 1; }
    }
}

void g_thick_line(int x0, int y0, int x1, int y1, int wd, int c)
{
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy), nx, ny;
    int xs[4], ys[4];
    if (wd <= 1) { g_cline(x0, y0, x1, y1, c); return; }
    if (l < 0.5f) { g_disc(x0, y0, wd / 2, c); return; }
    nx = -dy / l * wd / 2;
    ny = dx / l * wd / 2;
    xs[0] = (int)(x0 + nx); ys[0] = (int)(y0 + ny);
    xs[1] = (int)(x1 + nx); ys[1] = (int)(y1 + ny);
    xs[2] = (int)(x1 - nx); ys[2] = (int)(y1 - ny);
    xs[3] = (int)(x0 - nx); ys[3] = (int)(y0 - ny);
    g_fill_poly(xs, ys, 4, c);
    g_disc(x0, y0, wd / 2, c);         // round ends
    g_disc(x1, y1, wd / 2, c);
}

// flood fill with a small stack of line segments
void g_flood(int x, int y, int c)
{
    int old, *st, n = 0, cap = 2048, lx, rx, i;
    if (x < 0 || y < 0 || x >= g_w || y >= g_h) return;
    old = g_buf[y * g_w + x];
    if (old == c) return;
    st = malloc(cap * 2 * sizeof(int));
    if (!st) return;
    st[n++] = x; st[n++] = y;
    while (n) {
        y = st[--n]; x = st[--n];
        if (g_buf[y * g_w + x] != old) continue;
        lx = x; rx = x;
        while (lx > 0 && g_buf[y * g_w + lx - 1] == old) lx--;
        while (rx < g_w - 1 && g_buf[y * g_w + rx + 1] == old) rx++;
        memset(g_buf + y * g_w + lx, c, rx - lx + 1);
        g__mark(y, y);
        for (i = lx; i <= rx; i++) {
            if (y > 0 && g_buf[(y - 1) * g_w + i] == old && (i == lx || g_buf[(y - 1) * g_w + i - 1] != old) && n < cap * 2 - 2) { st[n++] = i; st[n++] = y - 1; }
            if (y < g_h - 1 && g_buf[(y + 1) * g_w + i] == old && (i == lx || g_buf[(y + 1) * g_w + i - 1] != old) && n < cap * 2 - 2) { st[n++] = i; st[n++] = y + 1; }
        }
    }
    free(st);
}

// ---- colours ----
static int g__r(int i) { return ((g_pal[i] >> 11) & 31) * 255 / 31; }
static int g__g(int i) { return ((g_pal[i] >> 5) & 63) * 255 / 63; }
static int g__b(int i) { return (g_pal[i] & 31) * 255 / 31; }

int g_rgb(int r, int g, int b)
{
    int i, best = 0, bd = 1 << 30;
    for (i = 0; i < 256; i++) {
        int dr = g__r(i) - r, dg = g__g(i) - g, db = g__b(i) - b, d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < bd) { bd = d; best = i; if (!d) break; }
    }
    return best;
}

void g_ramp(int first, int n, int r0, int g0, int b0, int r1, int g1, int b1)
{
    int i;
    for (i = 0; i < n && first + i < 256; i++) {
        int d = n > 1 ? n - 1 : 1;
        g_color(first + i, r0 + (r1 - r0) * i / d, g0 + (g1 - g0) * i / d, b0 + (b1 - b0) * i / d);
    }
}

void g_gradient(int x, int y, int w, int h, int first, int n, int vertical)
{
    int i;
    if (n < 1) return;
    if (vertical) for (i = 0; i < h; i++) g_hline(x, y + i, w, first + i * n / (h > 0 ? h : 1));
    else for (i = 0; i < w; i++) g_vline(x + i, y, h, first + i * n / (w > 0 ? w : 1));
}

unsigned short g__base[256];
int g__based;

void g_save_pal(unsigned short *p) { memcpy(p, g_pal, sizeof(g_pal)); }
void g_load_pal(unsigned short *p) { memcpy(g_pal, p, sizeof(g_pal)); g__mark(0, g_h - 1); }

void g_fade(int pct)
{
    int i;
    if (!g__based) { g_save_pal(g__base); g__based = 1; }
    if (pct >= 100) { g_load_pal(g__base); g__based = 0; return; }
    if (pct < 0) pct = 0;
    for (i = 0; i < 256; i++) {
        int v = g__base[i], r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
        g_pal[i] = (unsigned short)(((r * pct / 100) << 11) | ((g * pct / 100) << 5) | (b * pct / 100));
    }
    g__mark(0, g_h - 1);
}

// ---- text ----
int g_text_width(char *s, int scale) { return strlen(s) * 4 * scale; }

int g_big_text(int x, int y, char *s, int c, int scale)
{
    int i, r, b, x0 = x;
    if (scale < 1) scale = 1;
    for (i = 0; s[i]; i++) {
        int ch = toupper(s[i]), k;
        char *p = strchr(g__chars, ch);
        if (s[i] == '\n') { x = x0; y += 6 * scale; continue; }
        k = p ? (int)(p - g__chars) : 43;
        for (r = 0; r < 5; r++)
            for (b = 0; b < 3; b++)
                if ((g__font[k] >> (r * 3 + b)) & 1) {
                    int j;
                    for (j = 0; j < scale; j++) g_hline(x + b * scale, y + r * scale + j, scale, c);
                }
        x += 4 * scale;
    }
    return x;
}

int g_printf(int x, int y, int c, char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    return g_text(x, y, buf, c);
}

// ---- pixels ----
void g_copy(int sx, int sy, int w, int h, int dx, int dy)
{
    int r;
    if (sx < 0 || sy < 0 || sx + w > g_w || sy + h > g_h) return;
    if (dx < 0) { sx -= dx; w += dx; dx = 0; }
    if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (dx + w > g_w) w = g_w - dx;
    if (dy + h > g_h) h = g_h - dy;
    if (w <= 0 || h <= 0) return;
    if (dy > sy) for (r = h - 1; r >= 0; r--) memmove(g_buf + (dy + r) * g_w + dx, g_buf + (sy + r) * g_w + sx, w);
    else for (r = 0; r < h; r++) memmove(g_buf + (dy + r) * g_w + dx, g_buf + (sy + r) * g_w + sx, w);
    g__mark(dy, dy + h - 1);
}

void g_scroll(int dx, int dy, int fill)
{
    int sx = dx < 0 ? -dx : 0, sy = dy < 0 ? -dy : 0;
    g_copy(sx, sy, g_w - abs(dx), g_h - abs(dy), sx + dx, sy + dy);
    if (dx > 0) g_rect(0, 0, dx, g_h, fill);
    if (dx < 0) g_rect(g_w + dx, 0, -dx, g_h, fill);
    if (dy > 0) g_rect(0, 0, g_w, dy, fill);
    if (dy < 0) g_rect(0, g_h + dy, g_w, -dy, fill);
    g__mark(0, g_h - 1);
}

void g_replace(int from, int to)
{
    int i, n = g_w * g_h;
    for (i = 0; i < n; i++) if (g_buf[i] == from) g_buf[i] = (unsigned char)to;
    g__mark(0, g_h - 1);
}

// ---- BMP ----
static int g__le(unsigned char *p, int n) { int v = 0, i; for (i = n - 1; i >= 0; i--) v = v * 256 + p[i]; return v; }

int g_bmp(char *path, int x, int y)
{
    FILE *f = fopen(path, "rb");
    unsigned char h[54], pal[1024], map[256], *row;
    int w, ht, bpp, off, stride, r, i, up = 1, ncol;
    if (!f) return 0;
    if (fread(h, 1, 54, f) != 54 || h[0] != 'B' || h[1] != 'M') { fclose(f); return 0; }
    off = g__le(h + 10, 4);
    w = g__le(h + 18, 4);
    ht = g__le(h + 22, 4);
    bpp = g__le(h + 28, 2);
    if (ht < 0) { ht = -ht; up = 0; }
    if ((bpp != 8 && bpp != 24) || g__le(h + 30, 4) != 0) { fclose(f); return 0; }
    if (bpp == 8) {
        ncol = g__le(h + 46, 4);
        if (!ncol) ncol = 256;
        fseek(f, 14 + g__le(h + 14, 4), SEEK_SET);
        fread(pal, 4, ncol, f);
        for (i = 0; i < ncol; i++) map[i] = (unsigned char)g_rgb(pal[i * 4 + 2], pal[i * 4 + 1], pal[i * 4]);
    }
    stride = ((w * bpp / 8) + 3) & ~3;
    row = malloc(stride);
    if (!row) { fclose(f); return 0; }
    for (r = 0; r < ht; r++) {
        int yy = up ? y + ht - 1 - r : y + r;
        fseek(f, off + r * stride, SEEK_SET);
        fread(row, 1, stride, f);
        if (yy < g_cy0 || yy > g__y1()) continue;
        for (i = 0; i < w; i++) {
            int c = bpp == 8 ? map[row[i]] : g_rgb(row[i * 3 + 2], row[i * 3 + 1], row[i * 3]);
            g_plot(x + i, yy, c);
        }
    }
    free(row);
    fclose(f);
    return 1;
}

#endif

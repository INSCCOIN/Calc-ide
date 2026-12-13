// plot - graphs of y = f(x), with zoom, pan and trace.
//   plot                     the functions from last time (or sin(x))
//   plot "x^2 - 3" "cos(x)"  up to four functions
// Keys
//   Arrows  move around          + / -  zoom in and out     0  back to the start
//   T       trace: Left/Right walk along a curve, Up/Down change curve
//   F       change the functions  G  grid on/off            Esc quit
// The functions use calc.h, so anything calc understands works: sin, sqrt,
// ^, abs, variables you set in calc... The functions and the view are kept
// in /bin/settings/plot.txt.
#include <gfx.h>
#include <calc.h>

#define SAVE "/bin/settings/plot.txt"
#define NF 4

char fn[NF][60];
int nfn, grid = 1, tracing, tf, tx;
double cx, cy, scale;          // the centre, and units per pixel
int W, H;
int colour[NF] = {12, 10, 14, 13};    // light blue, light green, yellow, pink

void save(void)
{
    FILE *f = fopen(SAVE, "w");
    int i;
    if (!f) return;
    fprintf(f, "view %.17g %.17g %.17g %d\n", cx, cy, scale, grid);
    for (i = 0; i < nfn; i++) fprintf(f, "f %s\n", fn[i]);
    fclose(f);
}

void load(void)
{
    FILE *f = fopen(SAVE, "r");
    char line[80];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *nl = strchr(line, 10);
        if (nl) *nl = 0;
        if (!strncmp(line, "view ", 5)) sscanf(line + 5, "%lf %lf %lf %d", &cx, &cy, &scale, &grid);
        else if (!strncmp(line, "f ", 2) && nfn < NF) snprintf(fn[nfn++], 60, "%s", line + 2);
    }
    fclose(f);
}

void home(void) { cx = 0; cy = 0; scale = 10.0 / W; }

int sx(double x) { return (int)floor((x - cx) / scale + W / 2 + 0.5); }
int sy(double y) { return (int)floor(H / 2 - (y - cy) / scale + 0.5); }
double wx(int px) { return cx + (px - W / 2) * scale; }

// y = f(x), or 0 with *ok = 0
double f_at(int i, double x, int *ok)
{
    int err;
    double y;
    ce_set("x", x);
    y = ce_eval(fn[i], &err);
    *ok = !err && y == y && y < 1e30 && y > -1e30;
    return y;
}

// a "nice" step near s: 1, 2 or 5 times a power of ten
double nice(double s)
{
    double p = pow(10, floor(log10(s))), m = s / p;
    return (m < 1.5 ? 1 : m < 3.5 ? 2 : m < 7.5 ? 5 : 10) * p;
}

void label(int x, int y, double v)
{
    char t[24];
    ce_format(fabs(v) < 1e-12 ? 0 : v, t, sizeof t);
    if (strlen(t) > 8) snprintf(t, sizeof t, "%.3g", v);
    g_text(x, y, t, 8);
}

void axes(void)
{
    double step = nice(scale * 40), v;
    int ax = sx(0), ay = sy(0), p;
    if (grid)
        for (v = floor(wx(0) / step) * step; v < wx(W); v += step) {
            p = sx(v);
            g_vline(p, 0, H, 17);
        }
    if (grid)
        for (v = floor((cy - H / 2 * scale) / step) * step; v < cy + H / 2 * scale; v += step) {
            p = sy(v);
            g_hline(0, p, W, 17);
        }
    if (ax >= 0 && ax < W) g_vline(ax, 0, H, 7);
    if (ay >= 0 && ay < H) g_hline(0, ay, W, 7);
    // numbers along the axes (or the edge when the axis is off screen)
    for (v = floor(wx(0) / step) * step; v < wx(W); v += step) {
        p = sx(v);
        if (fabs(v) < step / 2 || p < 2 || p > W - 20) continue;
        g_vline(p, (ay < 0 ? 0 : ay >= H ? H - 1 : ay) - 2, 5, 7);
        label(p + 2, ay < 0 ? 2 : ay > H - 8 ? H - 8 : ay + 3, v);
    }
    for (v = floor((cy - H / 2 * scale) / step) * step; v < cy + H / 2 * scale; v += step) {
        p = sy(v);
        if (fabs(v) < step / 2 || p < 8 || p > H - 8) continue;
        g_hline((ax < 0 ? 0 : ax >= W ? W - 1 : ax) - 2, p, 5, 7);
        label(ax < 0 ? 2 : ax > W - 30 ? W - 30 : ax + 4, p - 2, v);
    }
}

void curves(void)
{
    int i, px, ok, lok, ly = 0;
    double y;
    for (i = 0; i < nfn; i++) {
        lok = 0;
        for (px = 0; px < W; px++) {
            int py;
            y = f_at(i, wx(px), &ok);
            if (!ok) { lok = 0; continue; }
            py = sy(y);
            if (py < -4 * H) py = -4 * H;
            if (py > 5 * H) py = 5 * H;
            // a jump across the whole screen is an asymptote, not a line
            if (lok && abs(py - ly) < 2 * H) g_cline(px - 1, ly, px, py, colour[i]);
            else if (py >= 0 && py < H) g_plot(px, py, colour[i]);
            ly = py;
            lok = 1;
        }
    }
}

void draw(void)
{
    char t[80], a[24], b[24];
    int i;
    g_clear(0);
    axes();
    curves();
    for (i = 0; i < nfn; i++) {             // the key, top left
        g_rect(2, 2 + i * 7, 5, 5, colour[i]);
        g_text(9, 2 + i * 7, fn[i], colour[i]);
    }
    if (tracing && nfn) {
        int ok;
        double x = wx(tx), y = f_at(tf, x, &ok);
        g_vline(tx, 0, H, 8);
        if (ok && sy(y) >= 0 && sy(y) < H) g_circle(tx, sy(y), 2, 15);
        ce_format(fabs(x) < 1e-12 ? 0 : x, a, sizeof a);
        if (ok) ce_format(y, b, sizeof b); else strcpy(b, "none");
        snprintf(t, sizeof t, "X %.10s  Y %.10s", a, b);
        g_rect(0, H - 8, W, 8, 0);
        g_text(2, H - 7, t, colour[tf]);
    } else g_text(2, H - 7, "ARROWS + - T TRACE F EDIT G GRID ESC", 8);
    g_show();
}

// a line of text typed at the bottom of the picture
int ask(char *q, char *buf, int max)
{
    int k, n = strlen(buf);
    for (;;) {
        char t[90];
        snprintf(t, sizeof t, "%s%s_", q, buf);
        g_rect(0, H - 9, W, 9, 1);
        g_text(2, H - 7, t, 15);
        g_show();
        k = getkey();
        if (k == KEY_ESC) return 0;
        if (k == KEY_ENTER || k == 13) return 1;
        if (k == KEY_BACKSPACE && n) buf[--n] = 0;
        else if (k >= 32 && k < 127 && n < max - 1) { buf[n++] = (char)k; buf[n] = 0; }
    }
}

void edit(void)
{
    int i;
    char q[16], b[60];
    for (i = 0; i < NF; i++) {
        snprintf(q, sizeof q, "Y%d = ", i + 1);
        snprintf(b, sizeof b, "%s", i < nfn ? fn[i] : "");
        if (!ask(q, b, sizeof b)) break;
        if (i < nfn) {
            if (b[0]) snprintf(fn[i], 60, "%s", b);
            else { memmove(fn[i], fn[i + 1], sizeof fn[0] * (nfn - i - 1)); nfn--; i--; }
        } else if (b[0]) snprintf(fn[nfn++], 60, "%s", b);
        else break;
        draw();
    }
}

int main(int argc, char **argv)
{
    char ram[16];
    int i, k, big;
    load();
    if (argc > 1) {
        nfn = 0;
        for (i = 1; i < argc && nfn < NF; i++) snprintf(fn[nfn++], 60, "%s", argv[i]);
    }
    if (!nfn) { strcpy(fn[0], "sin(x)"); nfn = 1; }
    sysinfo("ram_total", ram, sizeof ram);
    big = atoi(ram) > 400;                  // a Pico 2 has room for full size
    g_init(big ? 320 : 160, big ? 320 : 160, big ? 1 : 2);
    W = g_w;
    H = g_h;
    g_color(17, 0, 40, 60);                 // the grid
    if (scale <= 0 || argc > 1) home();
    {   // check the functions first: a typo is better said than drawn as nothing
        int err;
        for (i = 0; i < nfn; i++) {
            ce_set("x", 0.5);
            ce_eval(fn[i], &err);
            if (err && strstr(ce_error, "no function")) { cls(); printf("plot: %s: %s\n", fn[i], ce_error); return 1; }
        }
    }
    tx = W / 2;
    for (;;) {
        draw();
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (tracing) {
            if (k == KEY_LEFT && tx > 0) tx--;
            else if (k == KEY_RIGHT && tx < W - 1) tx++;
            else if (k == KEY_UP) tf = (tf + 1) % nfn;
            else if (k == KEY_DOWN) tf = (tf + nfn - 1) % nfn;
            else if (k == 't' || k == 'T') tracing = 0;
            continue;
        }
        if (k == KEY_LEFT) cx -= scale * W / 8;
        else if (k == KEY_RIGHT) cx += scale * W / 8;
        else if (k == KEY_UP) cy += scale * H / 8;
        else if (k == KEY_DOWN) cy -= scale * H / 8;
        else if (k == '+' || k == '=') scale /= 1.5;
        else if (k == '-') scale *= 1.5;
        else if (k == '0') home();
        else if (k == 'g' || k == 'G') grid = !grid;
        else if (k == 't' || k == 'T') { tracing = 1; tx = W / 2; if (tf >= nfn) tf = 0; }
        else if (k == 'f' || k == 'F') edit();
    }
    save();
    cls();
    return 0;
}

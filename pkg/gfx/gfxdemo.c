// gfx - a tour of gfx.h: shapes, fills, gradients, big text, clipping.
// Space or Right: next page   Left: back   Esc: quit
#include <gfx.h>

#define PAGES 4

void title(char *s)
{
    g_rect(0, 0, g_w, 9, G_BLUE);
    g_text(2, 2, s, G_WHITE);
    g_text(g_w - 40, 2, "SPACE >", G_YELLOW);
}

void page_shapes(int t)
{
    int xs[5], ys[5], i;
    title("SHAPES");
    g_circle(30, 35, 18, G_LCYAN);
    g_disc(75, 35, 18, G_LRED);
    g_ellipse(125, 35, 28, 14, G_YELLOW);
    g_fill_ellipse(125, 35, 20, 8, G_BROWN);
    g_tri(10, 100, 50, 60, 60, 105, G_LGREEN);
    g_fill_tri(65, 105, 95, 60, 110, 100, G_GREEN);
    for (i = 0; i < 5; i++) {               // a star
        float a = t * 0.05f + i * 2.513f;
        xs[i] = 135 + (int)(22 * cosf(a));
        ys[i] = 82 + (int)(22 * sinf(a));
    }
    g_fill_poly(xs, ys, 5, G_MAGENTA);
    g_poly(xs, ys, 5, G_WHITE);
    g_round_rect(8, 115, 70, 36, 8, G_WHITE);
    g_fill_round_rect(84, 115, 70, 36, 10, G_LBLUE);
    g_thick_line(20, 140, 60 + (int)(10 * sinf(t * 0.1f)), 125, 5, G_YELLOW);
}

void page_colours(int t)
{
    title("GRADIENTS AND PALETTES");
    g_gradient(0, 10, g_w, 60, 128, 64, 1);
    g_gradient(0, 74, g_w, 30, 192, 64, 0);
    g_big_text(8, 112, "CALC", 16 + (t / 4) % 200, 4);
    g_printf(8, 145, G_WHITE, "FRAME %d", t);
}

void page_clip(int t)
{
    int i;
    title("CLIPPING");
    g_box(29, 29, 102, 82, G_WHITE);
    g_clip(30, 30, 100, 80);
    for (i = 0; i < 12; i++) g_disc(30 + ((t * 2 + i * 37) % 140) - 20, 20 + (i * 53) % 110, 12, 1 + i % 15);
    g_thick_line(0, 0, 160, 160, 4, G_YELLOW);
    g_noclip();
    g_text(30, 118, "SHAPES STAY IN THE BOX", G_GRAY);
}

void page_flood(int t)
{
    title("FLOOD FILL AND SCROLL");
    if (t % 120 == 0) {
        g_rect(0, 10, g_w, g_h - 10, G_BLACK);
        g_circle(50, 60, 30, G_WHITE);
        g_circle(70, 70, 25, G_WHITE);
        g_round_rect(100, 30, 50, 60, 6, G_WHITE);
        g_flood(50, 60, G_LRED);
        g_flood(80, 80, G_LGREEN);
        g_flood(120, 60, G_LBLUE);
        g_flood(5, 150, G_DARKGRAY);
    }
    g_copy(0, 11, g_w, g_h - 11, 0, 10);       // the picture slides up
    g_rect(0, g_h - 1, g_w, 1, G_DARKGRAY);
    g_rect(0, 9, g_w, 1, G_BLUE);
}

int main(void)
{
    int page = 0, t = 0, last = -1;
    g_init(160, 160, 2);
    g_ramp(128, 32, 0, 0, 80, 0, 200, 255);    // night to sky
    g_ramp(160, 32, 0, 200, 255, 255, 255, 200);
    g_ramp(192, 64, 255, 0, 0, 255, 255, 0);
    for (;;) {
        if (g_pressed(KEY_ESC) || g_pressed('q')) break;
        if (g_pressed(' ') || g_pressed(KEY_RIGHT)) { page = (page + 1) % PAGES; t = 0; }
        if (g_pressed(KEY_LEFT)) { page = (page + PAGES - 1) % PAGES; t = 0; }
        if (page != last || page != 3) g_clear(G_BLACK);
        last = page;
        if (page == 0) page_shapes(t);
        if (page == 1) page_colours(t);
        if (page == 2) page_clip(t);
        if (page == 3) page_flood(t);
        g_frame(30);
        t++;
    }
    cls();
    return 0;
}

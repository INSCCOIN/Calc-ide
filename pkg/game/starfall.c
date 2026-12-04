// starfall.c - the game package's example: steer a ship through falling
// rocks and shoot them. Uses everything in game.h: a double-buffered
// screen, sprites, a scrolling tile map, held keys and sound effects.
//
//   Left/Right (or A/D)  move     Space  fire     P  pause     Esc  quit
//
//   game            play          game --demo 200   plays itself for 200 frames
#include <game.h>

#define W 160
#define H 160
#define NROCK 8
#define NSHOT 6

char *ship_art[] = {
    "....F....",
    "...FBF...",
    "..FB9BF..",
    ".FFB9BFF.",
    "FF.FFF.FF",
    "C.......C",
};
char *rock_art[] = {
    "..8888..",
    ".877778.",
    "87788778",
    "87877878",
    "87777888",
    "87787778",
    ".877778.",
    "..8888..",
};
char *star1[] = {"........", "........", "...F....", "........", "........", "........", "........", "........"};
char *star2[] = {"........", "........", "........", "........", "......7.", "........", "........", "........"};
char *star3[] = {"........", ".8......", "........", "........", "........", "........", "....9...", "........"};

typedef struct { int x, y, vy, on; } Thing;
Thing rocks[NROCK], shots[NSHOT];
Sprite ship, rock;
Sprite tiles[4];
Tilemap sky;
int px, score, lives, frame, demo, cool;

void reset_rocks(void)
{
    int i;
    for (i = 0; i < NROCK; i++) rocks[i].on = 0;
    for (i = 0; i < NSHOT; i++) shots[i].on = 0;
}

void new_rock(void)
{
    int i;
    for (i = 0; i < NROCK; i++)
        if (!rocks[i].on) {
            rocks[i].on = 1;
            rocks[i].x = rand() % (W - 8);
            rocks[i].y = -8 * 16;
            rocks[i].vy = 12 + rand() % (10 + score / 20);   // 1/16 pixels a frame
            return;
        }
}

void fire(void)
{
    int i;
    for (i = 0; i < NSHOT; i++)
        if (!shots[i].on) {
            shots[i].on = 1;
            shots[i].x = px + 4;
            shots[i].y = H - 16;
            g_sfx(1500, 700, 60);
            return;
        }
}

// keys, or the autopilot in demo mode
int want_left(void) { return demo ? frame / 25 % 3 == 0 : g_key(KEY_LEFT) || g_key('a'); }
int want_right(void) { return demo ? frame / 25 % 3 == 2 : g_key(KEY_RIGHT) || g_key('d'); }
int want_fire(void) { return demo ? frame % 9 == 0 : g_key(' '); }

void draw(void)
{
    int i, scroll = (frame / 2) % (sky.rows * 8);
    char s[32];
    g_clear(G_BLACK);
    g_map_draw(&sky, 0, sky.rows * 8 - scroll);    // the stars drift down
    g_map_draw(&sky, 0, -scroll);
    for (i = 0; i < NROCK; i++) if (rocks[i].on) g_sprite(&rock, rocks[i].x, rocks[i].y / 16, 0);
    for (i = 0; i < NSHOT; i++) if (shots[i].on) g_rect(shots[i].x, shots[i].y, 1, 4, G_YELLOW);
    g_sprite(&ship, px, H - 10, 0);
    sprintf(s, "SCORE %d", score);
    g_text(2, 2, s, G_WHITE);
    for (i = 0; i < lives; i++) g_sprite(&ship, W - 10 - i * 10, 1, 0);
}

int play(void)
{
    int i, j;
    px = W / 2 - 4;
    score = 0;
    lives = 3;
    frame = 0;
    cool = 0;
    reset_rocks();
    for (;;) {
        if (g_pressed(KEY_ESC)) return 0;
        if (g_pressed('p')) {
            g_text(W / 2 - 12, H / 2, "PAUSED", G_YELLOW);
            g_show();
            while (!g_pressed('p')) { if (g_pressed(KEY_ESC)) return 0; delay(30); }
        }
        if (want_left() && px > 0) px -= 3;
        if (want_right() && px < W - 9) px += 3;
        if (cool) cool--;
        if (want_fire() && !cool) { fire(); cool = 6; }
        if (frame % (30 - (score / 50 > 20 ? 20 : score / 50)) == 0) new_rock();

        for (i = 0; i < NSHOT; i++)
            if (shots[i].on) {
                shots[i].y -= 5;
                if (shots[i].y < -4) shots[i].on = 0;
            }
        for (i = 0; i < NROCK; i++) {
            if (!rocks[i].on) continue;
            rocks[i].y += rocks[i].vy;
            if (rocks[i].y / 16 > H) { rocks[i].on = 0; continue; }
            for (j = 0; j < NSHOT; j++)
                if (shots[j].on && g_hit(shots[j].x, shots[j].y, 1, 4, rocks[i].x, rocks[i].y / 16, 8, 8)) {
                    shots[j].on = 0;
                    rocks[i].on = 0;
                    score += 10;
                    g_sfx_coin();
                    break;
                }
            if (rocks[i].on && g_hit(px + 1, H - 9, 7, 6, rocks[i].x + 1, rocks[i].y / 16 + 1, 6, 6)) {
                rocks[i].on = 0;
                lives--;
                g_sfx_boom();
                g_rect(0, 0, W, H, G_RED);              // a flash
                g_show();
                delay(60);
                if (lives <= 0) return 1;
            }
        }
        draw();
        g_frame(30);
        frame++;
        if (demo && frame >= demo) return 0;
    }
}

int main(int argc, char **argv)
{
    int x, y;
    if (argc >= 3 && !strcmp(argv[1], "--demo")) demo = atoi(argv[2]);
    srand(millis());
    g_init(W, H, 2);
    ship = g_sprite_make(ship_art, 6);
    rock = g_sprite_make(rock_art, 8);
    tiles[1] = g_sprite_make(star1, 8);
    tiles[2] = g_sprite_make(star2, 8);
    tiles[3] = g_sprite_make(star3, 8);
    sky = g_map_make(W / 8, H / 8 + 1, tiles, 8, 8);
    for (y = 0; y < sky.rows; y++)
        for (x = 0; x < sky.cols; x++)
            if (rand() % 5 == 0) g_map_set(&sky, x, y, 1 + rand() % 3);
    for (;;) {
        int over = play();
        g_sfx_stop();
        if (!over) break;
        draw();
        g_rect(W / 2 - 44, H / 2 - 14, 88, 26, G_BLUE);
        g_box(W / 2 - 44, H / 2 - 14, 88, 26, G_WHITE);
        g_text(W / 2 - 18, H / 2 - 10, "GAME OVER", G_YELLOW);
        g_text(W / 2 - 40, H / 2 + 2, "ENTER AGAIN  ESC QUIT", G_WHITE);
        g_show();
        for (;;) {
            int k = getkey();
            if (k == KEY_ESC) { cls(); printf("Score: %d\n", score); return 0; }
            if (k == KEY_ENTER || k == 13) break;
        }
    }
    cls();
    if (!demo) printf("Score: %d\n", score);
    else printf("demo: %d frames, score %d\n", frame, score);
    return 0;
}

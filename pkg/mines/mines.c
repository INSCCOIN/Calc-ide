// mines.c - find the mines. Each number tells how many of the 8 squares
// around it hold a mine. Arrows move, Space or Enter opens a square,
// F flags it, 1/2/3 start an easy/medium/hard game, Esc quits.
// The first square you open is never a mine.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

#define MAXW 18
#define MAXH 16

int W, H, MINES;
int mine[MAXH][MAXW], open_[MAXH][MAXW], flag[MAXH][MAXW], near_[MAXH][MAXW];
int cx, cy, opened, flags, started, over, t0, x0, y0;
int numcol[9] = { WHITE, BRIGHT_BLUE, BRIGHT_GREEN, BRIGHT_RED, BLUE, RED, CYAN, BRIGHT_MAGENTA, GRAY };
int stack_[MAXW * MAXH * 2];

void setup(int level)
{
    if (level == 1) { W = 9; H = 9; MINES = 10; }
    else if (level == 2) { W = 16; H = 12; MINES = 30; }
    else { W = 18; H = 16; MINES = 50; }
    if (W * 2 + 2 > screen_cols()) W = (screen_cols() - 2) / 2;
    memset(mine, 0, sizeof mine);
    memset(open_, 0, sizeof open_);
    memset(flag, 0, sizeof flag);
    cx = W / 2;
    cy = H / 2;
    opened = flags = started = over = 0;
    x0 = (screen_cols() - W * 2) / 2;
    y0 = 3;
}

void lay(int sx, int sy)               // after the first move, away from it
{
    int placed = 0, x, y, dx, dy;
    while (placed < MINES) {
        x = rand() % W;
        y = rand() % H;
        if (mine[y][x] || (abs(x - sx) <= 1 && abs(y - sy) <= 1)) continue;
        mine[y][x] = 1;
        placed++;
    }
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            near_[y][x] = 0;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++)
                    if (x + dx >= 0 && x + dx < W && y + dy >= 0 && y + dy < H && mine[y + dy][x + dx])
                        near_[y][x]++;
        }
    started = 1;
    t0 = millis();
}

void square(int x, int y)
{
    int sel = x == cx && y == cy;
    gotoxy(x0 + x * 2, y0 + y);
    if (open_[y][x]) {
        textbackground(sel ? BLUE : BLACK);
        if (mine[y][x]) { textcolor(BRIGHT_RED); printf(" *"); }
        else if (near_[y][x]) { textcolor(numcol[near_[y][x]]); printf(" %d", near_[y][x]); }
        else printf("  ");
    } else if (over && mine[y][x] && !flag[y][x]) {
        textbackground(sel ? BLUE : GRAY); textcolor(BLACK); printf(" *");
    } else if (flag[y][x]) {
        textbackground(sel ? BLUE : GRAY);
        textcolor(over && !mine[y][x] ? BLACK : BRIGHT_RED);
        printf(over && !mine[y][x] ? " x" : " F");
    } else {
        textbackground(sel ? BLUE : GRAY);
        textcolor(WHITE);
        printf(" .");
    }
    textbackground(BLACK);
    textcolor(WHITE);
}

void board(void)
{
    int x, y;
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) square(x, y);
}

void top_line(char *msg)
{
    int secs = started ? (millis() - t0) / 1000 : 0;
    gotoxy(0, 0);
    textcolor(BLACK);
    textbackground(WHITE);
    printf(" MINES  %3d left  %4d s %*s", MINES - flags, secs, screen_cols() - 25, "");
    textbackground(BLACK);
    gotoxy(0, 1);
    textcolor(msg ? BRIGHT_YELLOW : WHITE);
    printf(" %-*s", screen_cols() - 1, msg ? msg : "");
    textcolor(WHITE);
}

void open_at(int x, int y)
{
    int sp = 0, dx, dy, nx, ny;
    stack_[sp++] = x;
    stack_[sp++] = y;
    while (sp) {
        y = stack_[--sp];
        x = stack_[--sp];
        if (open_[y][x] || flag[y][x]) continue;
        open_[y][x] = 1;
        opened++;
        if (near_[y][x] || mine[y][x]) continue;
        for (dy = -1; dy <= 1; dy++)
            for (dx = -1; dx <= 1; dx++) {
                nx = x + dx;
                ny = y + dy;
                if (nx >= 0 && nx < W && ny >= 0 && ny < H && !open_[ny][nx] && sp < MAXW * MAXH * 2 - 2) {
                    stack_[sp++] = nx;
                    stack_[sp++] = ny;
                }
            }
    }
}

int main(void)
{
    int k, ox, oy, level = 2, last = -1, secs;
    srand(millis());
    cursor(0);
    cls();
    setup(level);
    board();
    top_line("Space opens, F flags, 1/2/3 new game");
    gotoxy(0, screen_rows() - 1);
    textcolor(GRAY);
    printf(" arrows  Space open  F flag  Esc quit");
    textcolor(WHITE);
    for (;;) {
        refresh();
        secs = started && !over ? (millis() - t0) / 1000 : -1;
        if (secs != last && secs >= 0) { last = secs; top_line(0); }
        k = inkey();
        if (k < 0) { delay(20); continue; }
        if (k == KEY_ESC || k == 'q') break;
        ox = cx;
        oy = cy;
        if (k >= '1' && k <= '3') {
            level = k - '0';
            cls();
            setup(level);
            board();
            top_line("new game");
            gotoxy(0, screen_rows() - 1);
            textcolor(GRAY);
            printf(" arrows  Space open  F flag  Esc quit");
            textcolor(WHITE);
            continue;
        }
        if (over) continue;
        if (k == KEY_LEFT && cx > 0) cx--;
        if (k == KEY_RIGHT && cx < W - 1) cx++;
        if (k == KEY_UP && cy > 0) cy--;
        if (k == KEY_DOWN && cy < H - 1) cy++;
        if ((k == 'f' || k == 'F') && !open_[cy][cx]) {
            flag[cy][cx] = !flag[cy][cx];
            flags += flag[cy][cx] ? 1 : -1;
            top_line(0);
        }
        if ((k == ' ' || k == KEY_ENTER) && !flag[cy][cx] && !open_[cy][cx]) {
            if (!started) lay(cx, cy);
            if (mine[cy][cx]) {
                over = 1;
                open_[cy][cx] = 1;
                board();
                beep(110, 400);
                top_line("BOOM! 1/2/3 plays again, Esc quits");
            } else {
                open_at(cx, cy);
                beep(1200, 5);
                board();
                if (opened == W * H - MINES) {
                    over = 1;
                    board();
                    beep(880, 80); beep(1320, 150);
                    top_line("You found them all! 1/2/3 plays again");
                }
            }
        }
        square(ox, oy);
        square(cx, cy);
    }
    textcolor(WHITE);
    textbackground(BLACK);
    cls();
    cursor(1);
    return 0;
}

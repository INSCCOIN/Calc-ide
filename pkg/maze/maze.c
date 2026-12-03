// maze.c - find the way out. Every maze is new and they grow as you go.
// Arrows move, H shows the way for a moment (costs 10 s), N skips to a
// new maze, Esc quits. Best times are kept for each level.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

#define MAXW 31          // cells across (64 columns)
#define MAXH 14          // cells down
#define GW (MAXW * 2 + 1)
#define GH (MAXH * 2 + 1)

char g[GH][GW];          // '#' wall, ' ' path, '.' visited
int W, H, px, py, level = 1, best[10];
int stackx[MAXW * MAXH], stacky[MAXW * MAXH];
int prevx[GH][GW], prevy[GH][GW];
int qx[GH * GW], qy[GH * GW];

int x0, y0;              // where the maze starts on screen

void build(void)
{
    int sp = 0, x, y, i, n, dirs[4], d, nx, ny;
    int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    W = 7 + level * 3;
    H = 4 + level * 2;
    if (W > (screen_cols() - 1) / 2) W = (screen_cols() - 1) / 2;
    if (W > MAXW) W = MAXW;
    if (H > MAXH) H = MAXH;
    for (y = 0; y < H * 2 + 1; y++)
        for (x = 0; x < W * 2 + 1; x++) g[y][x] = '#';
    // depth-first carving from the top left cell
    stackx[0] = 0; stacky[0] = 0; sp = 1;
    g[1][1] = ' ';
    while (sp) {
        x = stackx[sp - 1];
        y = stacky[sp - 1];
        n = 0;
        for (i = 0; i < 4; i++) {
            nx = x + dx[i]; ny = y + dy[i];
            if (nx >= 0 && nx < W && ny >= 0 && ny < H && g[ny * 2 + 1][nx * 2 + 1] == '#') dirs[n++] = i;
        }
        if (!n) { sp--; continue; }
        d = dirs[rand() % n];
        nx = x + dx[d]; ny = y + dy[d];
        g[y * 2 + 1 + dy[d]][x * 2 + 1 + dx[d]] = ' ';
        g[ny * 2 + 1][nx * 2 + 1] = ' ';
        stackx[sp] = nx; stacky[sp] = ny; sp++;
    }
    g[H * 2 - 1][W * 2] = 'E';             // the exit, in the right wall
    px = 1; py = 1;
    x0 = (screen_cols() - (W * 2 + 1)) / 2;
    y0 = 2;
}

void cell(int x, int y)
{
    char c = g[y][x];
    gotoxy(x0 + x, y0 + y);
    if (x == px && y == py) { textcolor(BRIGHT_YELLOW); putchar('@'); }
    else if (c == '#') { textcolor(BLUE); textbackground(BLUE); putchar(' '); textbackground(BLACK); }
    else if (c == 'E') { textcolor(BRIGHT_GREEN); putchar('>'); }
    else if (c == '.') { textcolor(GRAY); putchar('.'); }
    else if (c == '*') { textcolor(BRIGHT_RED); putchar('*'); }
    else putchar(' ');
    textcolor(WHITE);
}

void draw(void)
{
    int x, y;
    for (y = 0; y < H * 2 + 1; y++)
        for (x = 0; x < W * 2 + 1; x++) cell(x, y);
}

void status(int secs)
{
    gotoxy(0, 0);
    textcolor(BLACK);
    textbackground(BRIGHT_GREEN);
    printf(" MAZE  level %-2d %4d s", level, secs);
    if (level <= 10 && best[level - 1]) printf("  best %d s", best[level - 1]);
    printf("%*s", screen_cols() - 2 - (level <= 10 && best[level - 1] ? 31 : 21), "");
    textbackground(BLACK);
    textcolor(GRAY);
    gotoxy(0, screen_rows() - 1);
    printf(" arrows  H hint  N new maze  Esc quit");
    textcolor(WHITE);
}

// the shortest way from the player to the exit, marked with '*' for a moment
void hint(void)
{
    int head = 0, tail = 0, x, y, i, nx, ny, ex = W * 2, ey = H * 2 - 1;
    int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (y = 0; y < H * 2 + 1; y++) for (x = 0; x < W * 2 + 1; x++) prevx[y][x] = -1;
    qx[tail] = px; qy[tail++] = py;
    prevx[py][px] = px; prevy[py][px] = py;
    while (head < tail) {
        x = qx[head]; y = qy[head++];
        if (x == ex && y == ey) break;
        for (i = 0; i < 4; i++) {
            nx = x + dx[i]; ny = y + dy[i];
            if (nx < 0 || ny < 0 || nx > W * 2 || ny > H * 2 || g[ny][nx] == '#' || prevx[ny][nx] >= 0) continue;
            prevx[ny][nx] = x; prevy[ny][nx] = y;
            qx[tail] = nx; qy[tail++] = ny;
        }
    }
    x = ex; y = ey;
    while (prevx[y][x] >= 0 && !(x == px && y == py)) {
        int ox = x;
        if (g[y][x] != 'E') { char old = g[y][x]; g[y][x] = '*'; cell(x, y); g[y][x] = old; }
        x = prevx[y][ox];
        y = prevy[y][ox];
    }
    refresh();
    delay(1500);
    draw();
}

int play(void)
{
    int k, start = millis(), penalty = 0, last = -1, secs, nx, ny;
    cls();
    build();
    draw();
    for (;;) {
        secs = (millis() - start) / 1000 + penalty;
        if (secs != last) { last = secs; status(secs); }
        refresh();
        k = inkey();
        if (k < 0) { delay(20); continue; }
        if (k == KEY_ESC || k == 'q') return 0;
        if (k == 'n' || k == 'N') return 2;
        if (k == 'h' || k == 'H') { penalty += 10; hint(); continue; }
        nx = px + (k == KEY_RIGHT) - (k == KEY_LEFT);
        ny = py + (k == KEY_DOWN) - (k == KEY_UP);
        if ((nx == px && ny == py) || g[ny][nx] == '#') continue;
        if (g[py][px] == ' ') g[py][px] = '.';
        int ox = px, oy = py;
        px = nx; py = ny;
        cell(ox, oy);
        cell(px, py);
        if (g[py][px] == 'E') {
            secs = (millis() - start) / 1000 + penalty;
            beep(880, 80); beep(1320, 120);
            if (level <= 10 && (!best[level - 1] || secs < best[level - 1])) best[level - 1] = secs;
            pf_write("maze/best", best, sizeof best);
            gotoxy(x0 + W - 7, y0 + H);
            textcolor(BLACK);
            textbackground(BRIGHT_YELLOW);
            printf(" OUT IN %d s! ", secs);
            textbackground(BLACK);
            refresh();
            delay(800);
            while (inkey() >= 0) ;
            getkey();
            return 1;
        }
    }
}

int main(void)
{
    int r;
    srand(millis());
    pf_read("maze/best", best, sizeof best);
    cursor(0);
    while ((r = play())) if (r == 1 && level < 10) level++;
    textcolor(WHITE);
    textbackground(BLACK);
    cls();
    cursor(1);
    printf("Maze: you reached level %d\n", level);
    return 0;
}

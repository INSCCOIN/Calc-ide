// blocks.c - a falling-blocks puzzle. Fill a row to clear it.
// Left/Right move, Up rotates, Down drops faster, Space drops,
// P pauses, Esc quits. The best score is kept in the page file.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

#define W 10
#define H 20
#define X0 1            // screen column of the well's left wall
#define Y0 2            // screen row of the top of the well

int well[H][W];         // 0 = empty, else a colour
// the 7 shapes as 4x4 bit masks (bit 15 = top left), one rotation each
int shapes[7] = { 0x0F00, 0x4E00, 0x6C00, 0xC600, 0x8E00, 0x2E00, 0x6600 };
int colors[7] = { BRIGHT_CYAN, BRIGHT_MAGENTA, BRIGHT_GREEN, BRIGHT_RED, BRIGHT_BLUE, YELLOW, BRIGHT_YELLOW };
int cur, rot, px, py, next;
int score, lines, level, best;

// is cell (r, c) of shape s turned rot quarter turns set?
int cell(int s, int r, int c, int turns)
{
    int t, nr;
    for (t = 0; t < turns; t++) {   // rotate clockwise: (r, c) came from (3 - c, r)
        nr = 3 - c;
        c = r;
        r = nr;
    }
    if (s == 6) return r >= 0 && r < 2 && c >= 1 && c < 3;   // the square does not turn
    return (shapes[s] >> (15 - (r * 4 + c))) & 1;
}

int fits(int s, int turns, int x, int y)
{
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            if (!cell(s, r, c, turns)) continue;
            if (x + c < 0 || x + c >= W || y + r >= H) return 0;
            if (y + r >= 0 && well[y + r][x + c]) return 0;
        }
    return 1;
}

void block(int sx, int sy, int color)
{
    gotoxy(sx, sy);
    if (color) {
        textcolor(BLACK);
        textbackground(color);
        printf("[]");
    } else {
        textcolor(GRAY);
        textbackground(BLACK);
        printf(" .");
    }
    textbackground(BLACK);
}

void draw_piece(int show)
{
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (cell(cur, r, c, rot) && py + r >= 0)
                block(X0 + 1 + (px + c) * 2, Y0 + py + r, show ? colors[cur] : 0);
}

void draw_well(void)
{
    int r, c;
    for (r = 0; r < H; r++)
        for (c = 0; c < W; c++)
            block(X0 + 1 + c * 2, Y0 + r, well[r][c]);
}

void panel(void)
{
    int r, c, x = X0 + W * 2 + 4;
    textcolor(BRIGHT_WHITE);
    gotoxy(x, Y0);      printf("NEXT");
    for (r = 0; r < 4; r++) {
        gotoxy(x, Y0 + 1 + r);
        for (c = 0; c < 4; c++) {
            if (cell(next, r, c, 0)) { textcolor(BLACK); textbackground(colors[next]); printf("[]"); }
            else { textbackground(BLACK); printf("  "); }
        }
        textbackground(BLACK);
    }
    textcolor(WHITE);
    gotoxy(x, Y0 + 7);  printf("SCORE %-6d", score);
    gotoxy(x, Y0 + 8);  printf("LINES %-6d", lines);
    gotoxy(x, Y0 + 9);  printf("LEVEL %-6d", level);
    gotoxy(x, Y0 + 10); printf("BEST  %-6d", best);
    textcolor(GRAY);
    gotoxy(x, Y0 + 13); printf("<- -> move");
    gotoxy(x, Y0 + 14); printf("Up    turn");
    gotoxy(x, Y0 + 15); printf("Down  soft");
    gotoxy(x, Y0 + 16); printf("Space drop");
    gotoxy(x, Y0 + 17); printf("P     pause");
    gotoxy(x, Y0 + 18); printf("Esc   quit");
}

void frame(void)
{
    int r;
    textcolor(BRIGHT_WHITE);
    gotoxy(0, 0);
    printf(" B L O C K S");
    textcolor(WHITE);
    for (r = 0; r < H; r++) {
        gotoxy(X0, Y0 + r);          putchar('|');
        gotoxy(X0 + 1 + W * 2, Y0 + r); putchar('|');
    }
    gotoxy(X0, Y0 + H);
    putchar('+');
    for (r = 0; r < W * 2; r++) putchar('-');
    putchar('+');
}

// lock the piece, clear full rows; returns the rows cleared
int land(void)
{
    int r, c, rr, full, n = 0;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (cell(cur, r, c, rot) && py + r >= 0)
                well[py + r][px + c] = colors[cur];
    for (r = H - 1; r >= 0; r--) {
        full = 1;
        for (c = 0; c < W; c++) if (!well[r][c]) full = 0;
        if (!full) continue;
        for (rr = r; rr > 0; rr--)
            for (c = 0; c < W; c++) well[rr][c] = well[rr - 1][c];
        for (c = 0; c < W; c++) well[0][c] = 0;
        n++;
        r++;                      // look at this row again
    }
    return n;
}

int spawn(void)
{
    cur = next;
    next = rand() % 7;
    rot = 0;
    px = W / 2 - 2;
    py = -1;
    return fits(cur, rot, px, py);
}

int play(void)
{
    int k, t, n, fall;
    int points[5] = { 0, 100, 300, 500, 800 };
    memset(well, 0, sizeof well);
    score = lines = 0;
    level = 1;
    cls();
    frame();
    draw_well();
    next = rand() % 7;
    spawn();
    panel();
    draw_piece(1);
    t = millis();
    for (;;) {
        refresh();
        fall = 0;
        if ((k = inkey()) >= 0) {         // one key a frame
            draw_piece(0);
            if (k == KEY_ESC) return 0;
            if (k == KEY_LEFT && fits(cur, rot, px - 1, py)) px--;
            if (k == KEY_RIGHT && fits(cur, rot, px + 1, py)) px++;
            if (k == KEY_UP) {
                n = (rot + 1) % 4;      // turn, nudging off a wall if needed
                if (fits(cur, n, px, py)) rot = n;
                else if (fits(cur, n, px - 1, py)) { rot = n; px--; }
                else if (fits(cur, n, px + 1, py)) { rot = n; px++; }
            }
            if (k == KEY_DOWN) fall = 1;
            if (k == ' ') {
                while (fits(cur, rot, px, py + 1)) { py++; score += 2; }
                fall = 1;
            }
            if (k == 'p' || k == 'P') {
                gotoxy(X0 + 6, Y0 + H / 2);
                textcolor(BRIGHT_YELLOW);
                printf(" PAUSED ");
                refresh();
                getkey();
                draw_well();
            }
            draw_piece(1);
        }
        if (millis() - t >= 800 - (level - 1) * 70 || fall) {
            t = millis();
            draw_piece(0);
            if (fits(cur, rot, px, py + 1)) py++;
            else {
                n = land();
                if (n) beep(660 + n * 220, 60);
                else beep(220, 15);
                lines += n;
                score += points[n] * level;
                level = 1 + lines / 10;
                if (level > 10) level = 10;
                if (score > best) best = score;
                draw_well();
                if (!spawn()) { panel(); return 1; }
                panel();
            }
            draw_piece(1);
        }
        delay(10);
    }
}

int main(void)
{
    int k;
    srand(millis());
    pf_read("blocks/best", &best, 4);
    cursor(0);
    while (play()) {
        pf_write("blocks/best", &best, 4);
        beep(196, 300);
        gotoxy(X0 + 4, Y0 + H / 2);
        textcolor(BRIGHT_YELLOW);
        textbackground(RED);
        printf(" GAME OVER ");
        gotoxy(X0 + 2, Y0 + H / 2 + 1);
        printf(" again? (y/n) ");
        textbackground(BLACK);
        refresh();
        do k = getkey(); while (k != 'y' && k != 'Y' && k != 'n' && k != 'N' && k != KEY_ESC);
        if (k != 'y' && k != 'Y') break;
    }
    pf_write("blocks/best", &best, 4);
    textcolor(WHITE);
    textbackground(BLACK);
    cls();
    cursor(1);
    printf("Blocks: score %d, best %d\n", score, best);
    return 0;
}

// blocks.c - a falling-blocks puzzle on game.h. Fill a row to clear it.
//
// Left/Right move, Up (or X) turns right, Z turns left, Down drops
// faster, Space drops at once, C holds a piece for later, P pauses,
// Esc quits. The grey outline shows where the piece will land.
// The best score is kept in the page file.
#include <game.h>

#define W 10
#define H 20
#define CS 7            // cell size in pixels
#define WX 45           // the well's left edge
#define WY 10

char well[H][W];        // 0 = empty, else the piece's colour set (1-7)
// the 7 shapes as 4x4 bit masks (bit 15 = top left)
int shapes[7] = { 0x0F00, 0x4E00, 0x6C00, 0xC600, 0x8E00, 0x2E00, 0x6600 };
int cur, rot, px, py, hold = -1, held;
int queue[3], bag[7], nbag;
int score, lines, level, best;
int flash[H];           // rows being cleared, for the flash

// each piece has three colours: face, light edge, dark edge (palette 32+)
void colours(void)
{
    int rgbs[21] = { 70, 200, 230,  180, 90, 220,  90, 210, 110,  230, 80, 90,  80, 120, 230,  240, 150, 50,  240, 220, 70 };
    int i, r, g, b;
    for (i = 0; i < 7; i++) {
        r = rgbs[i * 3]; g = rgbs[i * 3 + 1]; b = rgbs[i * 3 + 2];
        g_color(32 + i * 3, r, g, b);
        g_color(33 + i * 3, (r + 255) / 2, (g + 255) / 2, (b + 255) / 2);
        g_color(34 + i * 3, r / 2, g / 2, b / 2);
    }
    g_color(60, 24, 26, 36);    // the well
    g_color(61, 34, 37, 50);    // its grid
    g_color(62, 120, 125, 145); // the landing outline
}

int cell(int s, int r, int c, int turns)
{
    int t, nr;
    for (t = 0; t < turns; t++) { nr = 3 - c; c = r; r = nr; }
    if (s == 6) return r >= 0 && r < 2 && c >= 1 && c < 3;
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

void block(int x, int y, int s)         // s = piece 0-6
{
    int c = 32 + s * 3;
    g_rect(x, y, CS, CS, c);
    g_rect(x, y, CS, 1, c + 1);
    g_rect(x, y, 1, CS, c + 1);
    g_rect(x, y + CS - 1, CS, 1, c + 2);
    g_rect(x + CS - 1, y, 1, CS, c + 2);
}

void piece_at(int s, int turns, int x, int y, int ghost)
{
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (cell(s, r, c, turns) && y + r * CS >= WY) {
                if (ghost) g_box(x + c * CS, y + r * CS, CS, CS, 62);
                else block(x + c * CS, y + r * CS, s);
            }
}

void mini(int s, int x, int y)          // a piece in the side panels
{
    int r, c;
    if (s < 0) return;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (cell(s, r, c, 0)) g_rect(x + c * 5, y + r * 5, 4, 4, 32 + s * 3);
}

void draw(void)
{
    int r, c, gy, i;
    char s[16];
    g_clear(G_BLACK);
    g_rect(WX - 2, WY - 1, W * CS + 4, H * CS + 3, G_DARKGRAY);
    g_rect(WX, WY, W * CS, H * CS, 60);
    for (r = 0; r < H; r++)
        for (c = 0; c < W; c++) {
            if (flash[r]) g_rect(WX + c * CS, WY + r * CS, CS, CS, G_WHITE);
            else if (well[r][c]) block(WX + c * CS, WY + r * CS, well[r][c] - 1);
            else g_pset(WX + c * CS + 3, WY + r * CS + 3, 61);
        }
    if (cur >= 0) {
        gy = py;
        while (fits(cur, rot, px, gy + 1)) gy++;
        piece_at(cur, rot, WX + px * CS, WY + gy * CS, 1);
        piece_at(cur, rot, WX + px * CS, WY + py * CS, 0);
    }
    g_text(4, WY, "HOLD", held ? G_DARKGRAY : G_GRAY);
    mini(hold, 6, WY + 8);
    g_text(4, WY + 40, "SCORE", G_GRAY);
    sprintf(s, "%d", score); g_text(4, WY + 47, s, G_WHITE);
    g_text(4, WY + 60, "LINES", G_GRAY);
    sprintf(s, "%d", lines); g_text(4, WY + 67, s, G_WHITE);
    g_text(4, WY + 80, "LEVEL", G_GRAY);
    sprintf(s, "%d", level); g_text(4, WY + 87, s, G_WHITE);
    g_text(4, WY + 100, "BEST", G_GRAY);
    sprintf(s, "%d", best); g_text(4, WY + 107, s, G_YELLOW);
    g_text(WX + W * CS + 8, WY, "NEXT", G_GRAY);
    for (i = 0; i < 3; i++) mini(queue[i], WX + W * CS + 10, WY + 8 + i * 22);
    g_text(WX + W * CS + 6, WY + 80, "C HOLD", G_DARKGRAY);
    g_text(WX + W * CS + 6, WY + 87, "Z X TURN", G_DARKGRAY);
    g_text(WX + W * CS + 6, WY + 94, "SPC DROP", G_DARKGRAY);
    g_text(WX + W * CS + 6, WY + 101, "P PAUSE", G_DARKGRAY);
    g_text(54, 2, "B L O C K S", G_LCYAN);
}

// pieces come in shuffled sets of seven, so none is missing for long
int from_bag(void)
{
    int i, j, t;
    if (!nbag) {
        for (i = 0; i < 7; i++) bag[i] = i;
        for (i = 6; i > 0; i--) { j = rand() % (i + 1); t = bag[i]; bag[i] = bag[j]; bag[j] = t; }
        nbag = 7;
    }
    return bag[--nbag];
}

int spawn(int s)
{
    cur = s;
    rot = 0;
    px = W / 2 - 2;
    py = -1;
    return fits(cur, rot, px, py);
}

int next_piece(void)
{
    int s = queue[0];
    queue[0] = queue[1]; queue[1] = queue[2]; queue[2] = from_bag();
    held = 0;
    return spawn(s);
}

// lock the piece, flash and clear full rows; returns the rows cleared
int land(void)
{
    int r, c, rr, full, n = 0, f;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (cell(cur, r, c, rot) && py + r >= 0) well[py + r][px + c] = cur + 1;
    cur = -1;
    for (r = 0; r < H; r++) {
        full = 1;
        for (c = 0; c < W; c++) if (!well[r][c]) full = 0;
        flash[r] = full;
        n += full;
    }
    if (!n) return 0;
    g_sfx(500, 1200 + n * 200, 150);
    for (f = 0; f < 4; f++) {           // flash the rows, then drop the rest down
        draw();
        g_frame(f & 1 ? 12 : 20);
        for (r = 0; r < H; r++) if (flash[r]) flash[r] = f & 1 ? 1 : 2;
    }
    for (r = 0; r < H; r++) {
        if (!flash[r]) continue;
        for (rr = r; rr > 0; rr--) memcpy(well[rr], well[rr - 1], W);
        memset(well[0], 0, W);
        flash[r] = 0;
    }
    return n;
}

void turn(int d)
{
    int n = (rot + d) % 4;
    if (fits(cur, n, px, py)) rot = n;
    else if (fits(cur, n, px - 1, py)) { rot = n; px--; }
    else if (fits(cur, n, px + 1, py)) { rot = n; px++; }
    else if (fits(cur, n, px - 2, py)) { rot = n; px -= 2; }
    else if (fits(cur, n, px + 2, py)) { rot = n; px += 2; }
    else return;
    g_sfx(900, 1100, 20);
}

int play(void)
{
    int k, t, n, fall, s, i;
    int points[5] = { 0, 100, 300, 500, 800 };
    memset(well, 0, sizeof well);
    memset(flash, 0, sizeof flash);
    score = lines = 0;
    level = 1;
    hold = -1;
    nbag = 0;
    for (i = 0; i < 3; i++) queue[i] = from_bag();
    next_piece();
    t = millis();
    for (;;) {
        fall = 0;
        k = inkey();
        if (k > 0) {
            if (k == KEY_ESC) return 0;
            if (k == KEY_LEFT && fits(cur, rot, px - 1, py)) px--;
            if (k == KEY_RIGHT && fits(cur, rot, px + 1, py)) px++;
            if (k == KEY_UP || k == 'x' || k == 'X') turn(1);
            if (k == 'z' || k == 'Z') turn(3);
            if (k == KEY_DOWN) { fall = 1; score++; }
            if (k == ' ') {
                while (fits(cur, rot, px, py + 1)) { py++; score += 2; }
                fall = 2;
            }
            if ((k == 'c' || k == 'C') && !held) {
                s = cur;
                if (hold < 0) { hold = s; next_piece(); }
                else { spawn(hold); hold = s; }
                held = 1;
            }
            if (k == 'p' || k == 'P') {
                draw();
                g_rect(WX + 10, WY + 60, W * CS - 20, 16, G_BLACK);
                g_text(WX + 20, WY + 66, "PAUSED", G_YELLOW);
                g_show();
                getkey();
                t = millis();
            }
        }
        if (millis() - t >= 800 - (level - 1) * 70 || fall) {
            t = millis();
            if (fall != 2 && fits(cur, rot, px, py + 1)) py++;
            else {
                if (fall == 2) g_sfx(300, 120, 60);
                n = land();
                lines += n;
                score += points[n] * level;
                level = 1 + lines / 10;
                if (level > 10) level = 10;
                if (score > best) best = score;
                if (!next_piece()) { draw(); g_show(); return 1; }
            }
        }
        draw();
        g_frame(30);
    }
}

int main(void)
{
    int k;
    srand(millis());
    pf_read("blocks/best", &best, 4);
    g_init(160, 160, 2);
    colours();
    while (play()) {
        pf_write("blocks/best", &best, 4);
        g_sfx(400, 80, 500);
        g_rect(WX + 4, WY + 56, W * CS - 8, 26, G_BLACK);
        g_box(WX + 4, WY + 56, W * CS - 8, 26, G_LRED);
        g_text(WX + 16, WY + 61, "GAME OVER", G_LRED);
        g_text(WX + 10, WY + 72, "AGAIN? Y/N", G_WHITE);
        g_frame(30);
        do { k = inkey(); g_frame(30); } while (k != 'y' && k != 'Y' && k != 'n' && k != 'N' && k != KEY_ESC);
        if (k != 'y' && k != 'Y') break;
    }
    pf_write("blocks/best", &best, 4);
    cls();
    cursor(1);
    printf("Blocks: score %d, best %d\n", score, best);
    return 0;
}

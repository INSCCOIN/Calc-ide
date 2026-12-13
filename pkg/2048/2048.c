// 2048 - slide the tiles; two the same join into one worth double.
// Reach 2048 to win (then keep going if you like).
//
// Arrows (or WASD) slide, U undoes one move, N starts again, Esc quits.
// The best score is kept. Drawn with game.h and gfx.h: every slide is
// animated, and g_show only sends the pixels that changed.
#include <gfx.h>

#define TS 34           // tile size
#define GAP 3
#define BX 4            // the board's top left
#define BY 8

int board[4][4], undo_b[4][4], score, undo_s, best, won, can_undo;
// the moves of the last slide: from, to, value; merged = landed on another
int fr[16], fc[16], tr[16], tc[16], tv[16], nmv;
int merged[4][4];
int new_r, new_c;

// colours 16-31: the tiles, from 2 (pale blue) to 2048 and past (gold)
void colours(void)
{
    g_color(16, 40, 44, 60);    // the board
    g_color(17, 58, 64, 84);    // an empty square
    g_color(18, 150, 200, 235); g_color(19, 110, 170, 230); g_color(20, 90, 130, 220);
    g_color(21, 120, 100, 220); g_color(22, 160, 90, 210);  g_color(23, 200, 80, 180);
    g_color(24, 230, 80, 130);  g_color(25, 245, 110, 80);  g_color(26, 250, 150, 60);
    g_color(27, 252, 190, 50);  g_color(28, 255, 220, 40);  g_color(29, 255, 240, 120);
    g_color(30, 255, 255, 255); g_color(31, 30, 34, 50);
}

int tile_col(int v)
{
    int k = 0;
    while (v > 2 && k < 11) { v /= 2; k++; }
    return 18 + k;
}

void tile(int x, int y, int v, int grow)
{
    char s[8];
    int len, sc, w, tc;
    if (!v) return;
    g_fill_round_rect(x - grow, y - grow, TS + grow * 2, TS + grow * 2, 4, tile_col(v));
    sprintf(s, "%d", v);
    len = strlen(s);
    sc = len == 1 ? 4 : len == 2 ? 3 : 2;
    w = len * 4 * sc - sc;
    tc = v <= 4 ? 31 : 30;
    g_big_text(x + (TS - w) / 2, y + (TS - 5 * sc) / 2, s, tc, sc);
}

int sx(int c) { return BX + GAP + c * (TS + GAP); }
int sy(int r) { return BY + GAP + r * (TS + GAP); }

void frame_base(void)
{
    int r, c;
    char s[40];
    g_clear(G_BLACK);
    sprintf(s, "SCORE %d", score);
    g_text(2, 1, s, G_WHITE);
    sprintf(s, "BEST %d", best);
    g_text(g_w - g_text_width(s, 1) - 2, 1, s, G_GRAY);
    g_fill_round_rect(BX, BY, 4 * TS + 5 * GAP, 4 * TS + 5 * GAP, 5, 16);
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) g_fill_round_rect(sx(c), sy(r), TS, TS, 4, 17);
}

void draw(int grow_new)
{
    int r, c;
    frame_base();
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            if (grow_new && r == new_r && c == new_c) continue;
            tile(sx(c), sy(r), board[r][c], merged[r][c] ? 2 : 0);
        }
}

void add_tile(void)
{
    int r, c, n = 0, k;
    for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) if (!board[r][c]) n++;
    if (!n) return;
    k = rand() % n;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (!board[r][c] && k-- == 0) { board[r][c] = rand() % 10 ? 2 : 4; new_r = r; new_c = c; }
}

// the i-th square of a line, counting from the wall the tiles slide to
void cell(int dir, int line, int i, int *r, int *c)
{
    if (dir == 0) { *r = line; *c = i; }
    else if (dir == 1) { *r = line; *c = 3 - i; }
    else if (dir == 2) { *r = i; *c = line; }
    else { *r = 3 - i; *c = line; }
}

int slide(int dir)
{
    int nb[4][4], line, i, r, c, pos, lastv, lastpos, dest, v, rr, cc, moved = 0;
    memset(nb, 0, sizeof nb);
    memset(merged, 0, sizeof merged);
    nmv = 0;
    for (line = 0; line < 4; line++) {
        pos = 0; lastv = 0; lastpos = -1;
        for (i = 0; i < 4; i++) {
            cell(dir, line, i, &r, &c);
            v = board[r][c];
            if (!v) continue;
            if (v == lastv) {
                dest = lastpos;
                cell(dir, line, dest, &rr, &cc);
                nb[rr][cc] = v * 2;
                merged[rr][cc] = 1;
                score += v * 2;
                if (v * 2 == 2048 && !won) won = 1;
                lastv = 0;
            } else {
                dest = pos++;
                cell(dir, line, dest, &rr, &cc);
                nb[rr][cc] = v;
                lastv = v;
                lastpos = dest;
            }
            fr[nmv] = r; fc[nmv] = c; tr[nmv] = rr; tc[nmv] = cc; tv[nmv] = v; nmv++;
            if (rr != r || cc != c) moved = 1;
        }
    }
    if (moved) memcpy(board, nb, sizeof nb);
    return moved;
}

void animate(void)
{
    int f, i, x, y, steps = 5;
    for (f = 1; f <= steps; f++) {
        frame_base();
        for (i = 0; i < nmv; i++) {
            x = sx(fc[i]) + (sx(tc[i]) - sx(fc[i])) * f / steps;
            y = sy(fr[i]) + (sy(tr[i]) - sy(fr[i])) * f / steps;
            tile(x, y, tv[i], 0);
        }
        g_frame(60);
    }
    draw(1);            // the joined tiles a little bigger for a moment
    g_frame(30);
    for (f = 2; f <= TS / 2; f += 5) {      // the new tile grows in
        draw(1);
        g_fill_round_rect(sx(new_c) + TS / 2 - f, sy(new_r) + TS / 2 - f, f * 2, f * 2, 3, tile_col(board[new_r][new_c]));
        g_frame(60);
    }
    memset(merged, 0, sizeof merged);
    draw(0);
}

int stuck(void)
{
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            if (!board[r][c]) return 0;
            if (c < 3 && board[r][c] == board[r][c + 1]) return 0;
            if (r < 3 && board[r][c] == board[r + 1][c]) return 0;
        }
    return 1;
}

void banner(char *a, char *b)
{
    g_fill_round_rect(14, 60, g_w - 28, 40, 5, 31);
    g_round_rect(14, 60, g_w - 28, 40, 5, 28);
    g_big_text((g_w - g_text_width(a, 2)) / 2, 67, a, 28, 2);
    g_text((g_w - g_text_width(b, 1)) / 2, 86, b, G_WHITE);
}

void new_game(void)
{
    memset(board, 0, sizeof board);
    score = 0; won = 0; can_undo = 0;
    add_tile();
    add_tile();
    draw(0);
}

int main(void)
{
    int k, dir, over = 0;
    srand(millis());
    pf_read("2048/best", &best, 4);
    g_init(160, 160, 2);
    colours();
    new_game();
    while (1) {
        g_frame(30);
        k = inkey();
        if (k <= 0) continue;
        if (k == KEY_ESC) break;
        dir = -1;
        if (k == KEY_LEFT || k == 'a' || k == 'h') dir = 0;
        else if (k == KEY_RIGHT || k == 'd' || k == 'l') dir = 1;
        else if (k == KEY_UP || k == 'w' || k == 'k') dir = 2;
        else if (k == KEY_DOWN || k == 's' || k == 'j') dir = 3;
        else if (k == 'u' || k == 'U') {
            if (can_undo) { memcpy(board, undo_b, sizeof board); score = undo_s; can_undo = 0; over = 0; draw(0); }
            continue;
        } else if (k == 'n' || k == 'N') { over = 0; new_game(); continue; }
        if (dir < 0 || over) continue;
        memcpy(undo_b, board, sizeof board);
        undo_s = score;
        if (!slide(dir)) continue;
        can_undo = 1;
        add_tile();
        animate();
        if (score > best) { best = score; pf_write("2048/best", &best, 4); draw(0); }
        if (won == 1) { won = 2; banner("2048!", "KEEP GOING: ANY ARROW"); }
        else if (stuck()) { over = 1; banner("NO MOVES", "U UNDO  N NEW GAME  ESC QUIT"); }
    }
    cls();
    printf("2048: score %d, best %d\n", score, best);
    return 0;
}

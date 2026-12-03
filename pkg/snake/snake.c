// snake.c - Snake. Arrow keys steer, Esc quits. Eat the * to grow.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

#define MAXLEN 400

int sx[MAXLEN], sy[MAXLEN];
int len, dir, fx, fy, W, H, score, best;

void put(int x, int y, int c, int color)
{
    gotoxy(x, y + 1);
    textcolor(color);
    putchar(c);
}

int on_snake(int x, int y)
{
    int i;
    for (i = 0; i < len; i++)
        if (sx[i] == x && sy[i] == y) return 1;
    return 0;
}

void new_food(void)
{
    do {
        fx = rand() % W;
        fy = rand() % H;
    } while (on_snake(fx, fy));
    put(fx, fy, '*', BRIGHT_RED);
}

void status(void)
{
    gotoxy(0, 0);
    textcolor(BLACK);
    textbackground(WHITE);
    printf(" SNAKE  score %-4d best %-4d  Esc quits ", score, best);
    textbackground(BLACK);
}

int play(void)
{
    int i, k, nx, ny, speed = 140;
    cls();
    W = screen_cols();
    H = screen_rows() - 1;
    len = 3;
    dir = 0;
    score = 0;
    for (i = 0; i < len; i++) {
        sx[i] = W / 2 - i;
        sy[i] = H / 2;
        put(sx[i], sy[i], i ? 'o' : '@', BRIGHT_GREEN);
    }
    new_food();
    status();
    for (;;) {
        refresh();
        delay(speed);
        while ((k = inkey()) >= 0) {
            if (k == KEY_ESC) return 0;
            if (k == KEY_RIGHT && dir != 2) dir = 0;
            if (k == KEY_DOWN && dir != 3) dir = 1;
            if (k == KEY_LEFT && dir != 0) dir = 2;
            if (k == KEY_UP && dir != 1) dir = 3;
        }
        nx = sx[0] + (dir == 0) - (dir == 2);
        ny = sy[0] + (dir == 1) - (dir == 3);
        if (nx < 0 || ny < 0 || nx >= W || ny >= H || on_snake(nx, ny)) return 1;
        if (nx == fx && ny == fy) {
            if (len < MAXLEN) len++;
            score += 10;
            if (score > best) best = score;
            if (speed > 50) speed -= 4;
            beep(880, 30);
            new_food();
            status();
        } else
            put(sx[len - 1], sy[len - 1], ' ', BLACK);
        for (i = len - 1; i > 0; i--) {
            sx[i] = sx[i - 1];
            sy[i] = sy[i - 1];
        }
        put(sx[1], sy[1], 'o', BRIGHT_GREEN);
        sx[0] = nx;
        sy[0] = ny;
        put(nx, ny, '@', BRIGHT_GREEN);
    }
}

int main(void)
{
    int k;
    srand(millis());
    cursor(0);
    while (play()) {
        beep(220, 200);
        gotoxy(W / 2 - 9, H / 2);
        textcolor(BRIGHT_YELLOW);
        printf(" GAME OVER - again? ");
        refresh();
        k = getkey();
        if (k == KEY_ESC || k == 'n' || k == 'N') break;
    }
    textcolor(WHITE);
    cls();
    cursor(1);
    printf("Snake: best score %d\n", best);
    return 0;
}

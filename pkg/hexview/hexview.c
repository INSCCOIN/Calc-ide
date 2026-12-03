// hexview.c - look inside any file, a screen at a time.
//   hexview FILE
// Up/Down a row, PgUp/PgDn a screen, Home/End, G go to an offset (hex),
// / find text, X find hex bytes (7F 45 4C 46), N find again, Esc quits.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

FILE *f;
int size, top, bpr, rows;           // file size, first offset shown, bytes per row
unsigned char buf[32 * 12];
unsigned char pat[32];
int plen, hit = -1;
char name[64];

void status(char *msg)
{
    char line[80];
    int end = top + bpr * rows;
    if (end > size) end = size;
    if (msg) snprintf(line, sizeof line, "%s", msg);
    else snprintf(line, sizeof line, "%06X/%06X %3d%%  G / X N  Esc", top, size,
                  size ? (int)(end * 100.0 / size) : 100);
    gotoxy(0, screen_rows() - 1);
    textcolor(BLACK);
    textbackground(msg ? BRIGHT_YELLOW : WHITE);
    printf(" %-*.*s", screen_cols() - 2, screen_cols() - 2, line);   // one short: no scroll
    textbackground(BLACK);
    textcolor(WHITE);
}

void draw(void)
{
    int r, c, n, off, x;
    fseek(f, top, SEEK_SET);
    n = fread(buf, 1, bpr * rows, f);
    gotoxy(0, 0);
    textcolor(BLACK);
    textbackground(BRIGHT_CYAN);
    printf(" %-*.*s", screen_cols() - 1, screen_cols() - 1, name);
    textbackground(BLACK);
    for (r = 0; r < rows; r++) {
        gotoxy(0, r + 1);
        off = top + r * bpr;
        if (r * bpr >= n) { printf("%*s", screen_cols(), ""); continue; }
        textcolor(GRAY);
        printf("%06X ", off);
        for (c = 0; c < bpr; c++) {
            x = r * bpr + c;
            if (x >= n) { printf("   "); continue; }
            textbackground(hit >= 0 && off + c >= hit && off + c < hit + plen ? BLUE : BLACK);
            textcolor(buf[x] == 0 ? GRAY : buf[x] >= 32 && buf[x] < 127 ? BRIGHT_WHITE : BRIGHT_CYAN);
            printf("%02X", buf[x]);
            textbackground(BLACK);
            putchar(c == bpr / 2 - 1 ? ':' : ' ');
        }
        for (c = 0; c < bpr; c++) {
            x = r * bpr + c;
            if (x >= n) { putchar(' '); continue; }
            textbackground(hit >= 0 && off + c >= hit && off + c < hit + plen ? BLUE : BLACK);
            textcolor(buf[x] >= 32 && buf[x] < 127 ? BRIGHT_GREEN : GRAY);
            putchar(buf[x] >= 32 && buf[x] < 127 ? buf[x] : '.');
            textbackground(BLACK);
        }
    }
    status(0);
    refresh();
}

void clamp(void)
{
    int last = size - bpr * rows;
    if (last < 0) last = 0;
    last = (last + bpr - 1) / bpr * bpr;
    if (top > last) top = last;
    if (top < 0) top = 0;
    top = top / bpr * bpr;
}

int ask(char *prompt, char *line, int max)
{
    gotoxy(0, screen_rows() - 1);
    textcolor(BLACK);
    textbackground(BRIGHT_YELLOW);
    printf(" %-*s", screen_cols() - 2, "");
    gotoxy(1, screen_rows() - 1);
    printf("%s", prompt);
    cursor(1);
    refresh();
    if (!fgets(line, max, stdin)) line[0] = 0;
    cursor(0);
    textbackground(BLACK);
    textcolor(WHITE);
    if (strchr(line, '\n')) *strchr(line, '\n') = 0;
    return line[0] != 0;
}

int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// search from offset `from` for pat; returns the offset or -1
int find(int from)
{
    unsigned char chunk[512];
    int n, i, j, base = from;
    while (base < size) {
        fseek(f, base, SEEK_SET);
        n = fread(chunk, 1, sizeof chunk, f);
        if (n <= 0) break;
        for (i = 0; i + plen <= n; i++) {
            for (j = 0; j < plen && chunk[i + j] == pat[j]; j++) ;
            if (j == plen) return base + i;
        }
        if (n < (int)sizeof chunk) break;
        base += n - plen + 1;
    }
    return -1;
}

void search(int from)
{
    int at;
    if (!plen) { status("nothing to find: / or X first"); refresh(); delay(900); return; }
    status("searching...");
    refresh();
    at = find(from);
    if (at < 0) at = find(0);       // wrap around
    if (at < 0) { status("not found"); refresh(); delay(900); return; }
    hit = at;
    if (at < top || at >= top + bpr * rows) top = at - bpr * (rows / 3);
    clamp();
}

int main(int argc, char **argv)
{
    int k, v, i, j;
    char line[64];
    if (argc < 2) { printf("usage: hexview FILE\n"); return 1; }
    if (!(f = fopen(argv[1], "rb"))) { printf("hexview: cannot open %s\n", argv[1]); return 1; }
    size = fsize(f);
    sprintf(name, "%s  %d bytes", argv[1], size);
    bpr = screen_cols() >= 64 ? 12 : 8;
    rows = screen_rows() - 2;
    cursor(0);
    cls();
    for (;;) {
        draw();
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_DOWN) top += bpr;
        else if (k == KEY_UP) top -= bpr;
        else if (k == KEY_PGDN || k == ' ') top += bpr * rows;
        else if (k == KEY_PGUP) top -= bpr * rows;
        else if (k == KEY_HOME) top = 0;
        else if (k == KEY_END) top = size;
        else if (k == 'g' || k == 'G') {
            if (ask("go to (hex): ", line, 12)) top = strtol(line, 0, 16);
        } else if (k == '/') {
            if (ask("find text: ", line, 32)) {
                plen = strlen(line);
                memcpy(pat, line, plen);
                search(top);
            }
        } else if (k == 'x' || k == 'X') {
            if (ask("find hex: ", line, 64)) {
                plen = 0;
                for (i = 0; line[i] && plen < 32; ) {
                    if (line[i] == ' ') { i++; continue; }
                    v = hexval(line[i]);
                    j = line[i + 1] ? hexval(line[i + 1]) : -1;
                    if (v < 0 || j < 0) { plen = 0; status("hex bytes, e.g. 7F 45 4C 46"); refresh(); delay(1200); break; }
                    pat[plen++] = v * 16 + j;
                    i += 2;
                }
                if (plen) search(top);
            }
        } else if (k == 'n' || k == 'N') search(hit + 1);
        clamp();
    }
    fclose(f);
    textcolor(WHITE);
    textbackground(BLACK);
    cls();
    cursor(1);
    return 0;
}

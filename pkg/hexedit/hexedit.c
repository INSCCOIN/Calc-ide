// hexedit.c - look inside any file and change its bytes.
//   hexedit FILE
// Arrows move the cursor, PgUp/PgDn a screen, Home/End, G go to an offset
// (hex), / find text, X find hex bytes (7F 45 4C 46), N find again.
// E (or Enter) starts editing: type hex digits, or Tab to type text on the
// right. Esc stops editing. U undoes, S saves, Q or Esc quits.
// Changes stay in memory until S; the file's size never changes.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

FILE *f;
int size, top, bpr, rows;           // file size, first offset shown, bytes per row
unsigned char buf[32 * 12];
unsigned char pat[32];
int plen, hit = -1;
char name[64], path[100];
int cur;                            // the cursor's offset
int editing, text_side, nibble;     // edit mode, typing on the text side, the second hex digit
#define MAXCH 2048
int ch_off[MAXCH], ch_old[MAXCH], ch_new[MAXCH], nch;   // changes, oldest first

// the value of the byte at off, with the changes
int changed(int off)
{
    int i;
    for (i = nch - 1; i >= 0; i--) if (ch_off[i] == off) return i;
    return -1;
}

void set_byte(int off, int v, int old)
{
    int i = changed(off);
    if (nch == MAXCH) return;
    ch_off[nch] = off;
    ch_old[nch] = i >= 0 ? ch_new[i] : old;
    ch_new[nch] = v;
    nch++;
}

// distinct offsets changed
int dirty(void)
{
    int i, n = 0;
    for (i = 0; i < nch; i++) if (changed(ch_off[i]) == i) n++;
    return n;
}

void status(char *msg)
{
    char line[80];
    int end = top + bpr * rows;
    if (end > size) end = size;
    if (msg) snprintf(line, sizeof line, "%s", msg);
    else if (editing) snprintf(line, sizeof line, "EDIT %s %06X  Tab side  U undo  Esc stop", text_side ? "text" : "hex", cur);
    else snprintf(line, sizeof line, "%06X/%06X %s E edit S save G / X N", cur, size, dirty() ? "*" : " ");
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
    for (x = 0; x < nch; x++)                      // the changes not saved yet
        if (ch_off[x] >= top && ch_off[x] < top + n) buf[ch_off[x] - top] = ch_new[x];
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
            textbackground(off + c == cur ? (editing && !text_side ? RED : GRAY)
                           : hit >= 0 && off + c >= hit && off + c < hit + plen ? BLUE : BLACK);
            textcolor(changed(off + c) >= 0 ? BRIGHT_YELLOW : buf[x] == 0 ? GRAY : buf[x] >= 32 && buf[x] < 127 ? BRIGHT_WHITE : BRIGHT_CYAN);
            printf("%02X", buf[x]);
            textbackground(BLACK);
            putchar(c == bpr / 2 - 1 ? ':' : ' ');
        }
        for (c = 0; c < bpr; c++) {
            x = r * bpr + c;
            if (x >= n) { putchar(' '); continue; }
            textbackground(off + c == cur ? (editing && text_side ? RED : GRAY)
                           : hit >= 0 && off + c >= hit && off + c < hit + plen ? BLUE : BLACK);
            textcolor(changed(off + c) >= 0 ? BRIGHT_YELLOW : buf[x] >= 32 && buf[x] < 127 ? BRIGHT_GREEN : GRAY);
            putchar(buf[x] >= 32 && buf[x] < 127 ? buf[x] : '.');
            textbackground(BLACK);
        }
    }
    status(0);
    refresh();
}

void clamp(void)
{
    if (cur >= size) cur = size - 1;
    if (cur < 0) cur = 0;
    if (cur < top) top = cur / bpr * bpr;
    if (cur >= top + bpr * rows) top = (cur / bpr - rows + 1) * bpr;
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
    cur = at;
    if (at < top || at >= top + bpr * rows) top = at - bpr * (rows / 3);
    clamp();
}

int byte_at(int off)
{
    int i = changed(off);
    unsigned char b = 0;
    if (i >= 0) return ch_new[i];
    fseek(f, off, SEEK_SET);
    fread(&b, 1, 1, f);
    return b;
}

int save(void)
{
    FILE *w;
    int i, n = 0;
    unsigned char b;
    if (!nch) { status("no changes"); refresh(); delay(700); return 1; }
    fclose(f);
    w = fopen(path, "r+b");
    if (!w) { f = fopen(path, "rb"); status("cannot write the file"); refresh(); delay(1200); return 0; }
    for (i = 0; i < nch; i++) {
        if (changed(ch_off[i]) != i) continue;
        b = ch_new[i];
        fseek(w, ch_off[i], SEEK_SET);
        fwrite(&b, 1, 1, w);
        n++;
    }
    fclose(w);
    nch = 0;
    f = fopen(path, "rb");
    sprintf(name, "saved %d byte%s", n, n == 1 ? "" : "s");
    status(name);
    refresh();
    delay(800);
    sprintf(name, "%s  %d bytes", path, size);
    return 1;
}

// a key while editing; 1 if it was used
int edit_key(int k)
{
    int v;
    if (k == '\t') { text_side = !text_side; nibble = 0; return 1; }
    if (text_side) {
        if (k < 32 || k > 126) return 0;
        set_byte(cur, k, byte_at(cur));
        cur++;
        return 1;
    }
    v = hexval(k);
    if (v < 0) return 0;
    if (!nibble) { set_byte(cur, v * 16 + (byte_at(cur) & 15), byte_at(cur)); nibble = 1; }
    else {
        int i = changed(cur);
        ch_new[i] = (ch_new[i] & 0xF0) | v;     // the same change, second digit
        nibble = 0;
        cur++;
    }
    return 1;
}

int main(int argc, char **argv)
{
    int k, v, i, j;
    char line[64];
    if (argc < 2) { printf("usage: hexedit FILE\n"); return 1; }
    strncpy(path, argv[1], 99);
    if (!(f = fopen(argv[1], "rb"))) { printf("hexedit: cannot open %s\n", argv[1]); return 1; }
    size = fsize(f);
    sprintf(name, "%s  %d bytes", argv[1], size);
    bpr = screen_cols() >= 64 ? 12 : 8;
    rows = screen_rows() - 2;
    cursor(0);
    cls();
    for (;;) {
        draw();
        k = getkey();
        if (k == KEY_DOWN) { cur += bpr; nibble = 0; }
        else if (k == KEY_UP) { cur -= bpr; nibble = 0; }
        else if (k == KEY_RIGHT) { cur++; nibble = 0; }
        else if (k == KEY_LEFT) { cur--; nibble = 0; }
        else if (k == KEY_PGDN) { cur += bpr * rows; top += bpr * rows; }
        else if (k == KEY_PGUP) { cur -= bpr * rows; top -= bpr * rows; }
        else if (k == KEY_HOME) cur = top = 0;
        else if (k == KEY_END) { cur = size - 1; top = size; }
        else if (editing && k == KEY_ESC) { editing = 0; nibble = 0; }
        else if (editing && (k == KEY_BACKSPACE || k == 'u' - 96)) { if (cur > 0) cur--; nibble = 0; }
        else if (editing && edit_key(k)) ;
        else if (k == 'u' || k == 'U') {
            if (nch) { nch--; cur = ch_off[nch]; nibble = 0; }
        } else if (k == 's' || k == 'S') save();
        else if (k == 'e' || k == 'E' || k == KEY_ENTER || k == '\r' || k == '\n') {
            if (size) { editing = 1; nibble = 0; }
        } else if (k == KEY_ESC || k == 'q' || k == 'Q') {
            if (dirty()) {
                status("unsaved changes: S save, Q quit anyway, Esc back");
                refresh();
                k = getkey();
                if (k == 's' || k == 'S') { if (save()) break; }
                else if (k == 'q' || k == 'Q') break;
            } else break;
        } else if (k == ' ') { cur += bpr * rows; top += bpr * rows; }
        else if (k == 'g' || k == 'G') {
            if (ask("go to (hex): ", line, 12)) cur = top = strtol(line, 0, 16);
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

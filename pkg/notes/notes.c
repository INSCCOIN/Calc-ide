// notes.c - quick notes, kept in /notes/notes.txt (one note per line).
//   notes              browse: Up/Down, Enter reads, A adds, D deletes,
//                      / filters, Esc quits
//   notes add TEXT     add a note from the shell
//   notes list         print them all     notes find WORD   search
// Each note is stamped with the date when the clock is set.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

#define FILE_NAME "/notes/notes.txt"
#define MAXN 200
#define LEN 200

char *notes[MAXN];       // "YYYY-MM-DD HH:MM|text", oldest first
int n;
char filter[32];

void load(void)
{
    char line[LEN + 32];
    FILE *f = fopen(FILE_NAME, "r");
    n = 0;
    if (!f) return;
    while (n < MAXN && fgets(line, sizeof line, f)) {
        if (strchr(line, '\n')) *strchr(line, '\n') = 0;
        if (line[0]) notes[n++] = strdup(line);
    }
    fclose(f);
}

int save(void)
{
    int i;
    FILE *f;
    mkdir("/notes");
    if (!(f = fopen(FILE_NAME, "w"))) { printf("notes: cannot write %s\n", FILE_NAME); return 0; }
    for (i = 0; i < n; i++) fprintf(f, "%s\n", notes[i]);
    fclose(f);
    return 1;
}

int add(char *text)
{
    char line[LEN + 32], stamp[24];
    int i;
    while (*text == ' ') text++;
    if (!*text) return 0;
    if (n == MAXN) {                    // full: drop the oldest
        free(notes[0]);
        for (i = 1; i < n; i++) notes[i - 1] = notes[i];
        n--;
    }
    stamp[0] = 0;
    if (date_str(stamp)) stamp[16] = 0; // "YYYY-MM-DD HH:MM"
    else strcpy(stamp, "-");
    snprintf(line, sizeof line, "%s|%.*s", stamp, LEN, text);
    notes[n++] = strdup(line);
    return save();
}

char *text_of(char *s) { char *bar = strchr(s, '|'); return bar ? bar + 1 : s; }

void when_of(char *s, char *out)
{
    char *bar = strchr(s, '|');
    int k = bar ? bar - s : 0;
    if (k > 16) k = 16;
    memcpy(out, s, k);
    out[k] = 0;
}

int has(char *s, char *w)
{
    int i, j;
    if (!w[0]) return 1;
    for (i = 0; s[i]; i++) {
        for (j = 0; w[j] && tolower(s[i + j]) == tolower(w[j]); j++) ;
        if (!w[j]) return 1;
    }
    return 0;
}

void print_all(char *word)
{
    int i, shown = 0;
    char when[20];
    for (i = 0; i < n; i++) {
        if (!has(text_of(notes[i]), word)) continue;
        when_of(notes[i], when);
        textcolor(GRAY);
        printf("%3d %s ", i + 1, when);
        textcolor(WHITE);
        printf("%s\n", text_of(notes[i]));
        shown++;
    }
    if (!shown) printf(word[0] ? "no notes match\n" : "no notes yet: notes add TEXT\n");
}

// the browser
int shown_idx[MAXN];
int nshown;

void bar(int y, char *s, int bg)
{
    gotoxy(0, y);
    textcolor(BLACK);
    textbackground(bg);
    printf(" %-*.*s", screen_cols() - 2, screen_cols() - 2, s);
    textbackground(BLACK);
    textcolor(WHITE);
}

void collect(void)
{
    int i;
    nshown = 0;
    for (i = n - 1; i >= 0; i--)        // newest first
        if (has(text_of(notes[i]), filter)) shown_idx[nshown++] = i;
}

void draw(int sel, int top)
{
    int r, rows = screen_rows() - 2, w = screen_cols(), i;
    char when[20], head[64];
    if (filter[0]) sprintf(head, "NOTES  %d of %d matching \"%s\"", nshown, n, filter);
    else sprintf(head, "NOTES  %d", n);
    bar(0, head, BRIGHT_CYAN);
    for (r = 0; r < rows; r++) {
        gotoxy(0, r + 1);
        i = top + r;
        if (i >= nshown) { printf("%*s", w, ""); continue; }
        when_of(notes[shown_idx[i]], when);
        textbackground(i == sel ? BLUE : BLACK);
        textcolor(GRAY);
        printf("%-5.5s ", when[0] == '-' ? "" : when + 5);
        textcolor(i == sel ? BRIGHT_WHITE : WHITE);
        printf("%-*.*s", w - 6, w - 6, text_of(notes[shown_idx[i]]));
        textbackground(BLACK);
    }
    if (!nshown) { gotoxy(2, 3); printf(n ? "nothing matches" : "No notes yet. Press A to add one."); }
    bar(screen_rows() - 1, "A add  Enter read  D delete  / filter", WHITE);
    refresh();
}

int ask(char *prompt, char *line, int max)
{
    bar(screen_rows() - 1, "", BRIGHT_YELLOW);   // (bars stop one short of the edge)
    gotoxy(1, screen_rows() - 1);
    textcolor(BLACK);
    textbackground(BRIGHT_YELLOW);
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

void read_note(int i)
{
    char when[20], *t = text_of(notes[i]);
    int w = screen_cols() - 2, y = 3, len = strlen(t), at = 0, k;
    cls();
    when_of(notes[i], when);
    bar(0, when, BRIGHT_CYAN);
    while (at < len && y < screen_rows() - 2) {      // word wrap
        k = len - at > w ? w : len - at;
        if (at + k < len) { int b = k; while (b > 0 && t[at + b] != ' ') b--; if (b > 0) k = b; }
        gotoxy(1, y++);
        printf("%.*s", k, t + at);
        at += k;
        while (t[at] == ' ') at++;
    }
    bar(screen_rows() - 1, "any key: back", WHITE);
    refresh();
    getkey();
}

void browse(void)
{
    int sel = 0, top = 0, k, rows = screen_rows() - 2, i;
    char line[LEN];
    cursor(0);
    cls();
    for (;;) {
        collect();
        if (sel >= nshown) sel = nshown - 1;
        if (sel < 0) sel = 0;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        draw(sel, top);
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_DOWN) sel++;
        else if (k == KEY_UP) sel--;
        else if (k == KEY_PGDN) sel += rows;
        else if (k == KEY_PGUP) sel -= rows;
        else if (k == KEY_HOME) sel = 0;
        else if (k == KEY_END) sel = nshown - 1;
        else if (k == KEY_ENTER && nshown) { read_note(shown_idx[sel]); cls(); }
        else if (k == 'a' || k == 'A') { if (ask("new: ", line, sizeof line)) { add(line); sel = 0; } }
        else if (k == '/') { ask("filter: ", filter, sizeof filter); sel = 0; }
        else if ((k == 'd' || k == 'D' || k == KEY_DEL) && nshown) {
            bar(screen_rows() - 1, "Delete this note? y/n", BRIGHT_RED);
            refresh();
            k = getkey();
            if (k == 'y' || k == 'Y') {
                i = shown_idx[sel];
                free(notes[i]);
                for (; i < n - 1; i++) notes[i] = notes[i + 1];
                n--;
                save();
            }
        }
    }
    textcolor(WHITE);
    textbackground(BLACK);
    cls();
    cursor(1);
}

int main(int argc, char **argv)
{
    char text[LEN + 1];
    int i;
    load();
    if (argc < 2) { browse(); return 0; }
    if (!strcmp(argv[1], "add") && argc > 2) {
        text[0] = 0;
        for (i = 2; i < argc; i++) {
            if (strlen(text) + strlen(argv[i]) + 1 >= LEN) break;
            if (i > 2) strcat(text, " ");
            strcat(text, argv[i]);
        }
        if (add(text)) printf("note %d saved\n", n);
        return 0;
    }
    if (!strcmp(argv[1], "list") || !strcmp(argv[1], "ls")) { print_all(""); return 0; }
    if (!strcmp(argv[1], "find") && argc > 2) { print_all(argv[2]); return 0; }
    printf("usage: notes | notes add TEXT | notes list | notes find WORD\n");
    return 1;
}

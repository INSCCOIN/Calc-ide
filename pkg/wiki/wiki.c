// wiki - linked notes. Each note is a text file in /files/wiki; write
// [[Another page]] in one and it becomes a link to that note.
//
//   wiki               open the Home note
//   wiki PAGE          open a note
//   wiki -s TEXT       search all the notes (prints what it finds)
//   wiki -p PAGE       print a note with its links and backlinks
//
// Keys: Tab / Left / Right pick a link, Enter follows it (a link to a
// note that isn't there yet - shown red - makes it), Backspace goes back,
// Up/Down scroll, E edits this note, S searches, G goes to a note by
// name, I lists every note, H goes home, Esc quits.
#include <picocalc.h>
#define DIR "/files/wiki"
#define MAXT 8192
#define MAXL 64          // links on a page

char page[64];           // the note on screen
char text[MAXT];         // its text, links shown as their names
char lk[MAXT];           // for each char of text: link number + 1, or 0
char ltarget[MAXL][48];
int lexists[MAXL], nlinks, tlen;
int lines[600], nlines;  // where each screen line starts in text
int top, sel = -1;
char hist[16][64];
int nhist;
int cols, rows;

void fname(char *out, char *name)   // "My page" -> /files/wiki/My_page.txt
{
    int i, n;
    strcpy(out, DIR "/");
    n = strlen(out);
    for (i = 0; name[i] && i < 47; i++) out[n++] = name[i] == ' ' || name[i] == '/' ? '_' : name[i];
    out[n] = 0;
    strcat(out, ".txt");
}

void title_of(char *out, char *file)   // My_page.txt -> My page
{
    int i;
    strncpy(out, file, 47);
    out[47] = 0;
    if (strlen(out) > 4 && !strcmp(out + strlen(out) - 4, ".txt")) out[strlen(out) - 4] = 0;
    for (i = 0; out[i]; i++) if (out[i] == '_') out[i] = ' ';
}

int exists(char *name)
{
    char p[100];
    int info[2];
    fname(p, name);
    return stat_path(p, info);
}

int read_note(char *name, char *buf, int max)
{
    char p[100];
    FILE *f;
    int n;
    fname(p, name);
    if (!(f = fopen(p, "r"))) { buf[0] = 0; return -1; }
    n = fread(buf, 1, max - 1, f);
    fclose(f);
    buf[n < 0 ? 0 : n] = 0;
    return n;
}

void make_home(void)
{
    FILE *f;
    char p[100];
    mkdir("/files");
    mkdir(DIR);
    if (exists("Home")) return;
    fname(p, "Home");
    if (!(f = fopen(p, "w"))) return;
    fputs("Welcome to your wiki.\n\nEvery note is a text file in /files/wiki. Write a page name in "
          "double square brackets and it becomes a link, like this: [[Ideas]] or [[Shopping list]].\n\n"
          "A red link goes to a note that isn't written yet: follow it and the editor opens to write it.\n\n"
          "Tab picks a link, Enter follows it, Backspace comes back. E edits this note, S searches every note, "
          "I lists them all.\n", f);
    fclose(f);
}

// read a note into text[], turning [[links]] into their names
void load(char *name)
{
    char *raw = malloc(MAXT), *p, *e;
    int i, n;
    strncpy(page, name, 63);
    tlen = 0; nlinks = 0; top = 0; sel = -1;
    if (!raw) return;
    if (read_note(name, raw, MAXT) < 0) strcpy(raw, "(this note is empty - press E to write it)\n");
    for (p = raw; *p && tlen < MAXT - 50; ) {
        if (p[0] == '[' && p[1] == '[' && (e = strstr(p + 2, "]]")) && e - p < 50 && nlinks < MAXL) {
            n = e - (p + 2);
            strncpy(ltarget[nlinks], p + 2, n);
            ltarget[nlinks][n] = 0;
            lexists[nlinks] = exists(ltarget[nlinks]);
            for (i = 0; i < n; i++) { text[tlen] = p[2 + i]; lk[tlen] = nlinks + 1; tlen++; }
            nlinks++;
            p = e + 2;
        } else {
            text[tlen] = *p == '\t' ? ' ' : *p;
            lk[tlen] = 0;
            tlen++;
            p++;
        }
    }
    text[tlen] = 0;
    free(raw);
    if (nlinks) sel = 0;
}

// split text into screen lines, breaking at spaces
void wrap(void)
{
    int i = 0, start, last_space, w = cols - 1;
    nlines = 0;
    while (i < tlen && nlines < 600) {
        start = i;
        last_space = -1;
        while (i < tlen && text[i] != '\n' && i - start < w) { if (text[i] == ' ') last_space = i; i++; }
        lines[nlines++] = start;
        if (i < tlen && text[i] == '\n') i++;
        else if (i < tlen && last_space > start && text[i] != ' ') i = last_space + 1;
        else while (i < tlen && text[i] == ' ') i++;
    }
    lines[nlines] = tlen;
}

int line_end(int l)
{
    int e = lines[l + 1];
    while (e > lines[l] && (text[e - 1] == '\n' || text[e - 1] == ' ')) e--;
    return e;
}

int line_of_link(int n)
{
    int l, i;
    for (l = 0; l < nlines; l++)
        for (i = lines[l]; i < lines[l + 1]; i++) if (lk[i] == n + 1) return l;
    return 0;
}

void draw(void)
{
    int l, i, k, y;
    char s[100];
    cls();
    setcolor(BLACK, CYAN);
    sprintf(s, " %s", page);
    printf("%-*.*s", cols, cols, s);
    for (y = 1; y < rows - 1; y++) {
        l = top + y - 1;
        if (l >= nlines) break;
        gotoxy(0, y);
        for (i = lines[l]; i < line_end(l); i++) {
            k = lk[i];
            if (!k) setcolor(WHITE, BLACK);
            else if (k - 1 == sel) setcolor(BLACK, lexists[k - 1] ? BRIGHT_CYAN : BRIGHT_RED);
            else setcolor(lexists[k - 1] ? BRIGHT_CYAN : BRIGHT_RED, BLACK);
            putchar(text[i]);
        }
    }
    gotoxy(0, rows - 1);
    setcolor(BLACK, WHITE);
    printf("%-*.*s", cols - 1, cols - 1, cols >= 64 ? " Tab link  Enter go  Bksp back  E edit  S search  I index  G go  Esc"
                                                     : " Tab Enter Bksp E edit S find I all");
    setcolor(WHITE, BLACK);
    refresh();
}

void go(char *name)
{
    if (nhist < 16) strcpy(hist[nhist++], page);
    else { memmove(hist[0], hist[1], 15 * 64); strcpy(hist[15], page); }
    load(name);
    wrap();
}

// write a little script that edits the note and comes back to it
void edit(char *name)
{
    char p[100], s[300];
    FILE *f;
    fname(p, name);
    if (!exists(name) && (f = fopen(p, "w"))) { fprintf(f, "%s\n\n", name); fclose(f); }
    if (!(f = fopen(DIR "/.edit.sh", "w"))) return;
    fprintf(f, "edit %s\nwiki %s\n", p, name);
    fclose(f);
    sprintf(s, "sh " DIR "/.edit.sh");
    exec_after(s);
}

int ask(char *prompt, char *buf, int max)
{
    int n = 0, k;
    gotoxy(0, rows - 1);
    setcolor(BLACK, BRIGHT_YELLOW);
    printf("%-*s", cols - 1, prompt);
    gotoxy(strlen(prompt), rows - 1);
    refresh();
    while (1) {
        k = getkey();
        if (k == KEY_ESC || k < 0) { setcolor(WHITE, BLACK); return 0; }
        if (k == KEY_ENTER) break;
        if (k == KEY_BACKSPACE) { if (n) { n--; printf("\b \b"); } continue; }
        if (k >= 32 && k < 127 && n < max - 1) { buf[n++] = k; putchar(k); refresh(); }
    }
    buf[n] = 0;
    setcolor(WHITE, BLACK);
    return n > 0;
}

int has_text(char *hay, char *needle)        // any case
{
    int n = strlen(needle), i, j;
    for (i = 0; hay[i]; i++) {
        for (j = 0; j < n && hay[i + j] && tolower(hay[i + j]) == tolower(needle[j]); j++) ;
        if (j == n) return i + 1;
    }
    return 0;
}

// every note's file name, into names (one a line); the count
int all_notes(char *names, int max)
{
    char *lst = malloc(6000), *p, *q;
    int n = 0, len = 0;
    names[0] = 0;
    if (!lst) return 0;
    if (listdir(DIR, lst, 6000) < 0) { free(lst); return 0; }
    for (p = lst; *p; p = q) {
        q = strchr(p, '\n');
        if (q) *q++ = 0; else q = p + strlen(p);
        if (p[0] != 'F') continue;
        p = strchr(p + 2, ' ');
        if (!p || p[1] == '.' || strlen(p + 1) < 5 || strcmp(p + strlen(p) - 4, ".txt")) continue;
        p++;
        if (len + strlen(p) + 2 >= max) break;
        strcpy(names + len, p);
        len += strlen(p);
        names[len++] = '\n';
        names[len] = 0;
        n++;
    }
    free(lst);
    return n;
}

int cmp_str(void *a, void *b) { return strcasecmp(*(char **)a, *(char **)b); }

// a list to pick from: items are lines; returns the picked index or -1
int pick(char *head, char **items, char **notes, int n)
{
    int s = 0, t = 0, k, i, h = rows - 3;
    while (1) {
        cls();
        setcolor(BLACK, CYAN);
        printf("%-*.*s", cols, cols, head);
        setcolor(WHITE, BLACK);
        if (s < t) t = s;
        if (s >= t + h) t = s - h + 1;
        for (i = t; i < n && i < t + h; i++) {
            gotoxy(0, 1 + i - t);
            if (i == s) setcolor(BLACK, BRIGHT_CYAN);
            printf("%-*.*s", cols - 1, cols - 1, items[i]);
            setcolor(WHITE, BLACK);
        }
        if (!n) { gotoxy(0, 2); printf("  nothing found"); }
        refresh();
        k = getkey();
        if (k == KEY_ESC || k == KEY_BACKSPACE || k < 0) return -1;
        if (k == KEY_UP && s > 0) s--;
        if (k == KEY_DOWN && s < n - 1) s++;
        if (k == KEY_PGDN) s = s + h < n ? s + h : n - 1;
        if (k == KEY_PGUP) s = s > h ? s - h : 0;
        if (k == KEY_ENTER && n) return s;
    }
}

// search: "Title: the line it is on" for every note with TEXT
int search(char *what, char **titles, char **lines_out, int max)
{
    char *names = malloc(4000), *buf = malloc(MAXT), *p, *q, *hit, t[48], l[120];
    int n = 0, at, s, e;
    if (!names || !buf) return 0;
    all_notes(names, 4000);
    for (p = names; *p && n < max; p = q) {
        q = strchr(p, '\n'); *q++ = 0;
        title_of(t, p);
        read_note(t, buf, MAXT);
        at = has_text(buf, what);
        if (!at && !has_text(t, what)) continue;
        l[0] = 0;
        if (at) {
            for (s = at - 1; s > 0 && buf[s - 1] != '\n' && at - s < 30; s--) ;
            for (e = at - 1; buf[e] && buf[e] != '\n' && e - s < 70; e++) ;
            hit = buf + s;
            hit[e - s] = 0;
            sprintf(l, "%s: %s", t, hit);
        } else sprintf(l, "%s", t);
        titles[n] = strdup(t);
        lines_out[n] = strdup(l);
        n++;
    }
    free(names);
    free(buf);
    return n;
}

void backlinks(char *name)
{
    char *names = malloc(4000), *buf = malloc(MAXT), *p, *q, t[48], want[56];
    int any = 0;
    if (!names || !buf) return;
    sprintf(want, "[[%s]]", name);
    all_notes(names, 4000);
    for (p = names; *p; p = q) {
        q = strchr(p, '\n'); *q++ = 0;
        title_of(t, p);
        read_note(t, buf, MAXT);
        if (has_text(buf, want)) { printf("%s%s", any ? ", " : "linked from: ", t); any = 1; }
    }
    if (any) printf("\n");
    free(names);
    free(buf);
}

int main(int argc, char **argv)
{
    int k, n, i, l;
    char s[64];
    char *titles[60], *found[60];
    char *names, *p, *q;
    cols = screen_cols();
    rows = screen_rows();
    make_home();
    if (argc > 2 && !strcmp(argv[1], "-s")) {
        n = search(argv[2], titles, found, 60);
        for (i = 0; i < n; i++) printf("%s\n", found[i]);
        if (!n) printf("nothing found\n");
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "-p")) {
        load(argv[2]);
        printf("%s\n", text);
        for (i = 0; i < nlinks; i++) printf("link: %s%s\n", ltarget[i], lexists[i] ? "" : " (not written yet)");
        backlinks(argv[2]);
        return 0;
    }
    load(argc > 1 ? argv[1] : "Home");
    wrap();
    cursor(0);
    while (1) {
        draw();
        k = getkey();
        if (k == KEY_ESC || k < 0) break;
        if (k == KEY_DOWN && top + rows - 2 < nlines) top++;
        else if (k == KEY_UP && top > 0) top--;
        else if (k == KEY_PGDN) { top += rows - 3; if (top > nlines - 1) top = nlines > 0 ? nlines - 1 : 0; }
        else if (k == KEY_PGUP) { top -= rows - 3; if (top < 0) top = 0; }
        else if ((k == KEY_TAB || k == KEY_RIGHT) && nlinks) {
            sel = (sel + 1) % nlinks;
            l = line_of_link(sel);
            if (l < top || l >= top + rows - 2) top = l;
        } else if (k == KEY_LEFT && nlinks) {
            sel = (sel + nlinks - 1) % nlinks;
            l = line_of_link(sel);
            if (l < top || l >= top + rows - 2) top = l;
        } else if (k == KEY_ENTER && sel >= 0) {
            if (!lexists[sel]) { edit(ltarget[sel]); break; }
            go(ltarget[sel]);
        } else if (k == KEY_BACKSPACE && nhist) { load(hist[--nhist]); wrap(); }
        else if (k == 'e' || k == 'E') { edit(page); break; }
        else if (k == 'h' || k == 'H') go("Home");
        else if (k == 'g' || k == 'G' || k == 'n' || k == 'N') {
            if (ask(" Go to (or make) the note: ", s, 48)) {
                if (!exists(s)) { edit(s); break; }
                go(s);
            }
        } else if (k == 's' || k == 'S' || k == '/') {
            if (ask(" Search for: ", s, 48)) {
                n = search(s, titles, found, 60);
                i = pick(" Search results  (Enter opens, Esc back)", found, 0, n);
                if (i >= 0) go(titles[i]);
                for (l = 0; l < n; l++) { free(titles[l]); free(found[l]); }
            }
        } else if (k == 'i' || k == 'I') {
            names = malloc(4000);
            if (!names) continue;
            n = 0;
            all_notes(names, 4000);
            for (p = names; *p && n < 60; p = q) {
                q = strchr(p, '\n'); *q++ = 0;
                title_of(s, p);
                titles[n++] = strdup(s);
            }
            qsort(titles, n, sizeof(char *), cmp_str);
            i = pick(" Every note  (Enter opens, Esc back)", titles, 0, n);
            if (i >= 0) go(titles[i]);
            for (l = 0; l < n; l++) free(titles[l]);
            free(names);
        }
    }
    cls();
    cursor(1);
    return 0;
}

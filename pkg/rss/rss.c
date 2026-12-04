// rss.c - headlines from a few RSS or Atom feeds.
//   rss            pick a feed, then a headline to read its summary
//   rss NAME|URL   headlines of one feed, printed
//   rss feeds      where the feed list is
//   rss check [WORD...]   new headlines that mention a keyword (from the
//                  settings, or the words given) are printed and sent with
//                  notify; for cron: cron add every 1h rss check
// Feeds: /bin/settings/rss.txt, one per line: name | url
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>
#include <notify.h>

#define CFG "/bin/settings/rss.cfg"
#define FEEDS "/bin/settings/rss.txt"
#define MAXF 16
#define MAXI 40

char fname[MAXF][24], furl[MAXF][120];
int nfeed, maxkb = 24, maxitems = 20, send = 1;
char keywords[160];
#define SEEN "/bin/settings/rss-seen.txt"
#define MAXSEEN 400
int seen[MAXSEEN], nseen;
char *buf;
char title[MAXI][100];
char *summ[MAXI];
int nitem;
char err[120];

void trim(char *s)
{
    int n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == '\t')) s[--n] = 0;
    while (*s == ' ' || *s == '\t') memmove(s, s + 1, strlen(s));
}

void load(void)
{
    char line[200], k[16], *a;
    int v;
    FILE *f = fopen(CFG, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (!strncmp(line, "keywords ", 9)) { strncpy(keywords, line + 9, 159); trim(keywords); continue; }
            if (sscanf(line, "%15s %d", k, &v) == 2) {
                if (!strcmp(k, "max") && v >= 4 && v <= 48) maxkb = v;
                if (!strcmp(k, "count") && v >= 5 && v <= MAXI) maxitems = v;
                if (!strcmp(k, "notify")) send = v;
            }
        }
        fclose(f);
    }
    f = fopen(FEEDS, "r");
    if (!f) {
        mkdir("/bin");
        mkdir("/bin/settings");
        if ((f = fopen(FEEDS, "w"))) {
            fprintf(f, "# rss feeds: name | url\n");
            fprintf(f, "BBC News | https://feeds.bbci.co.uk/news/rss.xml\n");
            fprintf(f, "Hacker News | https://hnrss.org/frontpage\n");
            fprintf(f, "NASA | https://www.nasa.gov/feed/\n");
            fclose(f);
        }
        f = fopen(FEEDS, "r");
    }
    nfeed = 0;
    if (!f) return;
    while (nfeed < MAXF && fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == '#' || !(a = strchr(line, '|'))) continue;
        *a++ = 0;
        trim(line);
        trim(a);
        strncpy(fname[nfeed], line, 23);
        strncpy(furl[nfeed], a, 119);
        nfeed++;
    }
    fclose(f);
}

// decode entities and CDATA, drop tags, squeeze spaces; in place
void clean(char *s)
{
    char *r = s, *w = s;
    int sp = 0;
    while (*r) {
        if (!strncmp(r, "<![CDATA[", 9)) { r += 9; continue; }
        if (!strncmp(r, "]]>", 3)) { r += 3; continue; }
        if (*r == '<') { while (*r && *r != '>') r++; if (*r) r++; if (!sp && w > s) { *w++ = ' '; sp = 1; } continue; }
        if (*r == '&') {
            char c = 0;
            int n = 0;
            if (!strncmp(r, "&amp;", 5)) { c = '&'; n = 5; }
            else if (!strncmp(r, "&lt;", 4)) { c = '<'; n = 4; }
            else if (!strncmp(r, "&gt;", 4)) { c = '>'; n = 4; }
            else if (!strncmp(r, "&quot;", 6)) { c = '"'; n = 6; }
            else if (!strncmp(r, "&apos;", 6) || !strncmp(r, "&#39;", 5) || !strncmp(r, "&#8217;", 7) || !strncmp(r, "&#8216;", 7)) {
                c = '\''; n = r[1] == 'a' ? 6 : r[2] == '3' ? 5 : 7;
            } else if (!strncmp(r, "&nbsp;", 6)) { c = ' '; n = 6; }
            else if (r[1] == '#') { char *e = strchr(r, ';'); if (e && e - r < 9) { c = '?'; n = e - r + 1; int v = r[2] == 'x' ? strtol(r + 3, 0, 16) : atoi(r + 2); if (v >= 32 && v < 127) c = v; else if (v == 8211 || v == 8212) c = '-'; else if (v == 8220 || v == 8221) c = '"'; } }
            if (n) {
                if (c == '<') {                 // escaped HTML: skip the tag
                    r += n;
                    while (*r && strncmp(r, "&gt;", 4)) r++;
                    if (*r) r += 4;
                    continue;
                }
                r += n;
                if (c == ' ' && sp) continue;
                *w++ = c;
                sp = c == ' ';
                continue;
            }
        }
        if ((unsigned char)*r >= 128) {         // UTF-8: one ? per character, quotes as '
            unsigned char b = *r;
            int n = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
            if (b == 0xE2 && (unsigned char)r[1] == 0x80) {
                unsigned char c = r[2];
                *w++ = c == 0x98 || c == 0x99 ? '\'' : c == 0x9C || c == 0x9D ? '"' : c == 0x93 || c == 0x94 ? '-' : c == 0xA6 ? '.' : '?';
            } else if (b == 0xC2 && (unsigned char)r[1] == 0xA0) *w++ = ' ';
            else *w++ = '?';
            sp = 0;
            while (n-- && *r) r++;
            continue;
        }
        if (*r == '\n' || *r == '\r' || *r == '\t') { r++; if (!sp && w > s) { *w++ = ' '; sp = 1; } continue; }
        if (*r == ' ' && sp) { r++; continue; }
        sp = *r == ' ';
        *w++ = *r++;
    }
    while (w > s && w[-1] == ' ') w--;
    *w = 0;
}

// the text inside <tag ...>...</tag> between p and end; NUL-terminates in place
char *inside(char *p, char *end, char *tag)
{
    char open[24], close[24], *a, *b;
    int n;
    sprintf(open, "<%s", tag);
    sprintf(close, "</%s>", tag);
    n = strlen(open);
    a = p;
    for (;;) {
        a = strstr(a, open);
        if (!a || a >= end) return 0;
        if (a[n] == '>' || a[n] == ' ' || a[n] == '\n' || a[n] == '\t') break;
        a += n;
    }
    a = strchr(a, '>');
    if (!a || a >= end) return 0;
    if (a[-1] == '/') return 0;
    a++;
    b = strstr(a, close);
    if (!b || b > end) return 0;
    *b = 0;
    return a;
}

// fetch a feed and pull out the items; returns the count or -1
int fetch(char *url)
{
    char *p, *e, *t, *d, *end;
    int n, atom;
    nitem = 0;
    n = http_get_str(url, buf, maxkb * 1024);
    if (n < 0) { net_error(err, sizeof err); return -1; }
    buf[n] = 0;
    atom = strstr(buf, "<entry") && !strstr(buf, "<item");
    p = buf;
    while (nitem < maxitems) {
        p = strstr(p, atom ? "<entry" : "<item");
        if (!p) break;
        e = strstr(p, atom ? "</entry>" : "</item>");
        if (!e) { e = buf + n; }                // cut off by the size limit
        *e = 0;
        end = e;
        t = inside(p, end, "title");
        d = 0;
        if (t) d = inside(t + strlen(t) + 1, end, atom ? "summary" : "description");
        if (!d && t) d = inside(t + strlen(t) + 1, end, atom ? "content" : "content:encoded");
        if (!d) { d = inside(p, end, atom ? "summary" : "description"); }
        if (t) {
            clean(t);
            strncpy(title[nitem], t, 99);
            title[nitem][99] = 0;
            if (d) clean(d);
            summ[nitem] = d ? d : "";
            nitem++;
        }
        if (e >= buf + n) break;
        p = e + 1;
    }
    return nitem;
}

void bar(char *s)
{
    textcolor(BLACK);
    textbackground(CYAN);
    printf(" %-38.38s \n", s);
    textbackground(BLACK);
    textcolor(WHITE);
}

// a scrolling list; returns the picked index or -1
int pick(char *head, char **lines, int n, int sel)
{
    int top = 0, rows = screen_rows() - 3, i, k;
    for (;;) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        cls();
        bar(head);
        for (i = top; i < n && i < top + rows; i++) {
            textcolor(i == sel ? BLACK : WHITE);
            textbackground(i == sel ? WHITE : BLACK);
            printf("%-39.39s\n", lines[i]);
            textbackground(BLACK);
        }
        gotoxy(0, screen_rows() - 1);
        textcolor(GRAY);
        printf(" Enter open  R reload  Esc back");
        textcolor(WHITE);
        refresh();
        k = getkey();
        if (k == KEY_ESC || k == 'q') return -1;
        if (k == 'r' || k == 'R') return -2;
        if (k == KEY_UP && sel > 0) sel--;
        if (k == KEY_DOWN && sel < n - 1) sel++;
        if (k == KEY_PGUP) sel = sel > rows ? sel - rows : 0;
        if (k == KEY_PGDN) sel = sel + rows < n ? sel + rows : n - 1;
        if (k == KEY_HOME) sel = 0;
        if (k == KEY_END) sel = n - 1;
        if ((k == KEY_ENTER || k == '\r' || k == '\n') && n) return sel;
    }
}

// word-wrapped text with paging
void show(char *head, char *text)
{
    int cols = 39, rows = screen_rows() - 3, line = 0, k, w;
    char *p = text;
    for (;;) {
        cls();
        bar(head);
        line = 0;
        while (*p && line < rows) {
            while (*p == ' ') p++;
            w = strlen(p) <= cols ? strlen(p) : cols;
            if (strlen(p) > cols) { int j = w; while (j > 0 && p[j] != ' ') j--; if (j > 0) w = j; }
            printf("%.*s\n", w, p);
            p += w;
            line++;
        }
        gotoxy(0, screen_rows() - 1);
        textcolor(GRAY);
        printf(*p ? " Space more  Esc back" : " (end)  Esc back");
        textcolor(WHITE);
        refresh();
        k = getkey();
        if (k == KEY_ESC || k == 'q' || k == KEY_BACKSPACE) return;
        if (!*p) return;
    }
}

int read_feed(int f)
{
    char *lines[MAXI], head[60];
    int i, sel = 0, r;
    for (;;) {
        cls();
        bar(fname[f]);
        printf("loading...\n");
        refresh();
        if (fetch(furl[f]) < 0) {
            printf("rss: %s\n\nany key", err);
            refresh();
            getkey();
            return 0;
        }
        for (i = 0; i < nitem; i++) lines[i] = title[i];
        if (!nitem) { lines[0] = "(no headlines)"; }
        for (;;) {
            sprintf(head, "%.24s  %d headlines", fname[f], nitem);
            r = pick(head, lines, nitem ? nitem : 1, sel);
            if (r == -1) return 0;
            if (r == -2) break;
            if (!nitem) continue;
            sel = r;
            show(title[r], summ[r][0] ? summ[r] : title[r]);
        }
    }
}

int hash(char *s)
{
    unsigned h = 5381;
    while (*s) h = h * 33 + (unsigned char)*s++;
    return h & 0x7FFFFFFF;
}

void load_seen(void)
{
    char line[24];
    FILE *f = fopen(SEEN, "r");
    nseen = 0;
    if (!f) return;
    while (nseen < MAXSEEN && fgets(line, sizeof line, f)) seen[nseen++] = strtol(line, 0, 16);
    fclose(f);
}

void save_seen(void)
{
    FILE *f = fopen(SEEN, "w");
    int i;
    if (!f) return;
    for (i = 0; i < nseen; i++) fprintf(f, "%x\n", seen[i]);
    fclose(f);
}

int was_seen(int h)
{
    int i;
    for (i = 0; i < nseen; i++) if (seen[i] == h) return 1;
    if (nseen == MAXSEEN) { memmove(seen, seen + 1, (MAXSEEN - 1) * sizeof(int)); nseen--; }
    seen[nseen++] = h;
    return 0;
}

// does text mention one of the words (space or comma separated)?
int mentions(char *text, char *words)
{
    char w[40], *p = words, low[100];
    int n, i;
    for (i = 0; text[i] && i < 99; i++) low[i] = tolower(text[i]);
    low[i] = 0;
    while (*p) {
        while (*p == ' ' || *p == ',') p++;
        n = 0;
        while (*p && *p != ' ' && *p != ',' && n < 39) w[n++] = tolower(*p++);
        w[n] = 0;
        if (n && strstr(low, w)) return 1;
    }
    return 0;
}

int check(char *words)
{
    int f, i, found = 0, sent = 0, failed = 0;
    char msg[160];
    if (!words[0]) {
        printf("rss check: no keywords. Set them in settings -> rss,\nor: rss check WORD [WORD...]\n");
        return 1;
    }
    load_seen();
    for (f = 0; f < nfeed; f++) {
        if (fetch(furl[f]) < 0) { printf("%s: %s\n", fname[f], err); failed++; continue; }
        for (i = 0; i < nitem; i++) {
            if (!mentions(title[i], words)) continue;
            if (was_seen(hash(title[i]))) continue;
            found++;
            textcolor(BRIGHT_GREEN);
            printf("%s: ", fname[f]);
            textcolor(WHITE);
            printf("%s\n", title[i]);
            if (send && sent < 5) {
                sprintf(msg, "RSS %.24s", fname[f]);
                if (notify_send(msg, title[i])) { printf("  (not sent: %s)\n", nt_err); send = 0; }
                else sent++;
            }
        }
    }
    save_seen();
    if (!found) printf("nothing new about: %s\n", words);
    else if (sent) printf("%d sent with notify\n", sent);
    return failed == nfeed ? 1 : 0;
}

int main(int argc, char **argv)
{
    int i, f, sel = 0;
    char *names[MAXF];
    load();
    if (argc >= 2 && !strcmp(argv[1], "feeds")) {
        printf("feeds are listed in %s (name | url)\nedit it with: edit %s\n", FEEDS, FEEDS);
        return 0;
    }
    buf = malloc(maxkb * 1024 + 1);
    if (!buf) { printf("rss: not enough memory\n"); return 1; }
    if (argc >= 2 && !strcmp(argv[1], "check")) {
        char words[160];
        words[0] = 0;
        for (i = 2; i < argc; i++) { if (i > 2) strcat(words, " "); strncat(words, argv[i], 150 - strlen(words)); }
        return check(words[0] ? words : keywords);
    }
    if (argc >= 2) {
        char *url = argv[1];
        for (i = 0; i < nfeed; i++) if (!strcasecmp(fname[i], argv[1])) url = furl[i];
        if (strncmp(url, "http", 4)) { printf("rss: no feed called %s (rss feeds)\n", argv[1]); return 1; }
        if (fetch(url) < 0) { printf("rss: %s\n", err); return 1; }
        for (i = 0; i < nitem; i++) printf("- %s\n", title[i]);
        if (!nitem) printf("no headlines\n");
        return 0;
    }
    if (!nfeed) { printf("no feeds: rss feeds\n"); return 1; }
    for (i = 0; i < nfeed; i++) names[i] = fname[i];
    for (;;) {
        f = pick("RSS feeds", names, nfeed, sel);
        if (f == -2) continue;
        if (f < 0) break;
        sel = f;
        read_feed(f);
    }
    cls();
    return 0;
}

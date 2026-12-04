// browse.c - a text web browser (Wi-Fi).
//   browse URL          read a page: links get numbers, [3]
//   browse              the home page from settings
//   browse -d URL       print the page as text (for scripts: browse -d URL > f)
//   browse -l URL       print its links
// Keys: Up/Down scroll, Space/PgDn and -/PgUp a page, Home/End,
//   a number + Enter follows that link, G opens a URL, B goes back,
//   / finds text and N finds the next, L lists the links, R reloads,
//   S saves the page as text in /files, Q or Esc quits.
// Pages are shown as text: no pictures, scripts or forms.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>
#include <ui.h>

#define TMP "/files/.browse.html"
#define CFG "/bin/settings/browse.cfg"
#define TPOOL 26000
#define MAXL 2200
#define LPOOL 9000
#define MAXA 300

char tpool[TPOOL];
int loff[MAXL], nlines, tused;
char lattr[MAXL];              // 1: a heading
char lpool[LPOOL];
int aoff[MAXA], nlinks, lused;
char title[80], url[300], home[200] = "http://text.npr.org/", cut;
char hist[10][300];
int nhist, cols, quiet;

// ---- building the page ----
char line[200], word[200];
int ll, wl, attr, pre, lastblank = 1;

void push_line(void)
{
    if (nlines >= MAXL || tused + ll + 1 > TPOOL) { cut = 1; ll = 0; return; }
    line[ll] = 0;
    loff[nlines] = tused;
    lattr[nlines] = attr;
    strcpy(tpool + tused, line);
    tused += ll + 1;
    nlines++;
    lastblank = ll == 0;
    ll = 0;
}

void flush_word(void)
{
    int i;
    if (!wl) return;
    if (ll && ll + 1 + wl > cols) push_line();
    if (ll && line[ll - 1] != ' ') line[ll++] = ' ';
    for (i = 0; i < wl; i++) {
        if (ll >= cols) push_line();
        line[ll++] = word[i];
    }
    wl = 0;
}

void newline(void)          // ends the line (if there is one)
{
    flush_word();
    if (ll) push_line();
}

void blank(void)            // a blank line between blocks
{
    newline();
    if (!lastblank && nlines) push_line();
}

void out(int c)
{
    if (pre) {
        if (c == '\n') { flush_word(); push_line(); return; }
        if (c == '\t') { do word[wl++] = ' '; while (wl % 4 && wl < 190); return; }
        if (wl < 190) word[wl++] = c;
        if (ll + wl >= cols) { int i; for (i = 0; i < wl; i++) line[ll++] = word[i]; wl = 0; push_line(); }
        return;
    }
    if (c == ' ' || c == '\n' || c == '\t' || c == '\r') { flush_word(); return; }
    if (wl < 190) word[wl++] = c;
}

void outs(char *s) { while (*s) out(*s++); }

// ---- URLs ----
void resolve(char *href, char *outu)
{
    char *s, *q;
    int n;
    while (*href == ' ') href++;
    if (!strncmp(href, "http://", 7) || !strncmp(href, "https://", 8)) { strncpy(outu, href, 299); outu[299] = 0; return; }
    if (href[0] == '/' && href[1] == '/') {
        s = strstr(url, "//");
        n = s ? s - url : 0;
        snprintf(outu, 300, "%.*s%s", n, url, href);
        return;
    }
    s = strstr(url, "//");
    s = s ? strchr(s + 2, '/') : 0;      // the path part
    if (href[0] == '/') {
        n = s ? s - url : strlen(url);
        snprintf(outu, 300, "%.*s%s", n, url, href);
        return;
    }
    // relative: the folder of the page
    q = strchr(url, '?');
    n = q ? q - url : strlen(url);
    if (s) { while (n > 0 && url[n - 1] != '/') n--; }
    else { snprintf(outu, 300, "%s/%s", url, href); return; }
    while (!strncmp(href, "../", 3)) {
        href += 3;
        if (n > 1 && s && url + n - 1 > s) { n--; while (n > 0 && url[n - 1] != '/') n--; }
    }
    if (!strncmp(href, "./", 2)) href += 2;
    snprintf(outu, 300, "%.*s%s", n, url, href);
}

int add_link(char *href)
{
    char full[300];
    int n;
    if (!*href || href[0] == '#' || !strncmp(href, "javascript:", 11) || !strncmp(href, "mailto:", 7)) return 0;
    resolve(href, full);
    n = strlen(full) + 1;
    if (nlinks >= MAXA || lused + n > LPOOL) return 0;
    aoff[nlinks] = lused;
    strcpy(lpool + lused, full);
    lused += n;
    return ++nlinks;
}

// ---- HTML ----
FILE *in;

int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// the value of attribute a in tag text t
int attrv(char *t, char *a, char *v, int max)
{
    int n = strlen(a), i = 0, q;
    char *s = t;
    while (*s) {
        if ((s == t || s[-1] == ' ' || s[-1] == '\t' || s[-1] == '\n') && !strncmp(s, a, n)) {
            char *e = s + n;
            while (*e == ' ') e++;
            if (*e == '=') {
                e++;
                while (*e == ' ') e++;
                q = *e == '"' || *e == '\'' ? *e++ : 0;
                while (*e && (q ? *e != q : (*e != ' ' && *e != '>')) && i < max - 1) v[i++] = *e++;
                v[i] = 0;
                return 1;
            }
        }
        s++;
    }
    return 0;
}

// &...; at the input
void entity(void)
{
    char e[12];
    int n = 0, c, v;
    while (n < 10 && (c = fgetc(in)) > 0 && c != ';' && c != ' ' && c != '<' && c != '&') e[n++] = c;
    e[n] = 0;
    if (c != ';') { out('&'); outs(e); if (c > 0) out(c == '<' ? ' ' : c); return; }
    if (e[0] == '#') {
        v = e[1] == 'x' || e[1] == 'X' ? strtol(e + 2, 0, 16) : atoi(e + 1);
        if (v == 160) out(' ');
        else if (v == 8217 || v == 8216) out('\'');
        else if (v == 8220 || v == 8221) out('"');
        else if (v == 8211 || v == 8212) out('-');
        else if (v == 8230) outs("...");
        else if (v >= 32 && v < 127) out(v);
        else if (v == 10) out(' ');
        else out('?');
        return;
    }
    if (!strcmp(e, "amp")) out('&');
    else if (!strcmp(e, "lt")) out('<');
    else if (!strcmp(e, "gt")) out('>');
    else if (!strcmp(e, "quot")) out('"');
    else if (!strcmp(e, "apos")) out('\'');
    else if (!strcmp(e, "nbsp")) out(' ');
    else if (!strcmp(e, "rsquo") || !strcmp(e, "lsquo")) out('\'');
    else if (!strcmp(e, "rdquo") || !strcmp(e, "ldquo")) out('"');
    else if (!strcmp(e, "mdash") || !strcmp(e, "ndash")) out('-');
    else if (!strcmp(e, "hellip")) outs("...");
    else if (!strcmp(e, "copy")) outs("(c)");
    else out('?');
}

// a UTF-8 sequence starting with byte c: the nearest ASCII
void utf8(int c)
{
    int c2 = fgetc(in), c3;
    if (c >= 0xE0) {
        c3 = fgetc(in);
        if (c >= 0xF0) { fgetc(in); out('?'); return; }
        if (c == 0xE2 && c2 == 0x80) {
            if (c3 == 0x98 || c3 == 0x99) out('\'');
            else if (c3 == 0x9C || c3 == 0x9D) out('"');
            else if (c3 == 0x93 || c3 == 0x94) out('-');
            else if (c3 == 0xA6) outs("...");
            else if (c3 == 0xA2) out('*');
            else out(' ');
            return;
        }
        out('?');
        return;
    }
    if (c == 0xC2 && c2 == 0xA0) { out(' '); return; }
    if (c == 0xC3 && c2 >= 0x80) {      // accented letters: the plain one
        char *map = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
        out(map[c2 - 0x80 < 64 ? c2 - 0x80 : 0]);
        return;
    }
    out('?');
}

char skipto[12];            // inside <script> or <style>: until its end tag
int in_title, tl, olist[8], depth_l;

void tag(void)
{
    char t[600], name[12];
    int n = 0, c, close = 0, i, q = 0;
    c = fgetc(in);
    if (c == '!') {         // a comment or <!DOCTYPE>
        int a = fgetc(in), b = fgetc(in), x = 0, y = 0;
        if (a == '-' && b == '-') { while ((c = fgetc(in)) > 0) { if (c == '>' && x == '-' && y == '-') break; x = y; y = c; } }
        else while (c > 0 && c != '>') c = fgetc(in);
        return;
    }
    while (c > 0 && (q || c != '>')) {
        if (q && c == q) q = 0;
        else if (!q && (c == '"' || c == '\'')) q = c;
        if (n < 599) t[n++] = c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
        c = fgetc(in);
    }
    t[n] = 0;
    i = 0;
    if (t[0] == '/') { close = 1; i = 1; }
    for (n = 0; t[i] && t[i] != ' ' && t[i] != '/' && n < 11; i++) name[n++] = lower(t[i]);
    name[n] = 0;
    if (skipto[0]) { if (close && !strcmp(name, skipto)) skipto[0] = 0; return; }
    if (!close && (!strcmp(name, "script") || !strcmp(name, "style") || !strcmp(name, "svg") || !strcmp(name, "noscript"))) { strcpy(skipto, name); return; }
    if (!strcmp(name, "title")) { in_title = !close; tl = strlen(title); return; }
    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && !name[2]) {
        blank();
        attr = !close;
        return;
    }
    if (!strcmp(name, "br")) { newline(); return; }
    if (!strcmp(name, "p") || !strcmp(name, "blockquote") || !strcmp(name, "table") || !strcmp(name, "ul")
        || !strcmp(name, "ol") || !strcmp(name, "dl") || !strcmp(name, "figure") || !strcmp(name, "section")
        || !strcmp(name, "article")) {
        blank();
        if (!strcmp(name, "ol") && depth_l < 8) { if (!close) olist[depth_l++] = 1; else if (depth_l) depth_l--; }
        if (!strcmp(name, "ul") && depth_l < 8) { if (!close) olist[depth_l++] = 0; else if (depth_l) depth_l--; }
        return;
    }
    if (!strcmp(name, "pre")) { blank(); pre = !close; return; }
    if (!strcmp(name, "li") && !close) {
        newline();
        if (depth_l && olist[depth_l - 1]) { char b[8]; sprintf(b, "%d.", olist[depth_l - 1]++); outs(b); }
        else out('*');
        flush_word();
        return;
    }
    if (!strcmp(name, "hr")) { newline(); for (i = 0; i < cols - 1 && i < 40; i++) out('-'); newline(); return; }
    if (!strcmp(name, "div") || !strcmp(name, "tr") || !strcmp(name, "dt") || !strcmp(name, "dd") || !strcmp(name, "header")
        || !strcmp(name, "footer") || !strcmp(name, "nav") || !strcmp(name, "form") || !strcmp(name, "main")
        || !strcmp(name, "aside") || !strcmp(name, "caption") || !strcmp(name, "li")) { newline(); return; }
    if ((!strcmp(name, "td") || !strcmp(name, "th")) && !close) { flush_word(); out(' '); return; }
    if (!strcmp(name, "a")) {
        char href[300];
        static int open_link;
        if (!close) { open_link = attrv(t + 1, "href", href, sizeof href) ? add_link(href) : 0; return; }
        if (open_link) { char b[8]; sprintf(b, "[%d]", open_link); outs(b); open_link = 0; }
        return;
    }
    if (!strcmp(name, "img") && !close) {
        char alt[80];
        if (attrv(t + 1, "alt", alt, sizeof alt) && alt[0]) { out('['); outs(alt); out(']'); out(' '); }
        return;
    }
    if (!strcmp(name, "input") || !strcmp(name, "button") || !strcmp(name, "select") || !strcmp(name, "textarea")) {
        char v[60];
        if (!close && attrv(t + 1, "value", v, sizeof v) && v[0] && strcmp(name, "textarea")) { out('['); outs(v); out(']'); out(' '); }
    }
}

void parse(void)
{
    int c;
    nlines = tused = nlinks = lused = 0;
    ll = wl = attr = pre = depth_l = 0;
    lastblank = 1;
    cut = 0;
    skipto[0] = 0;
    title[0] = 0;
    in_title = 0;
    while ((c = fgetc(in)) > 0 && !cut) {
        if (c == '<') { tag(); continue; }
        if (skipto[0]) continue;
        if (in_title) {
            if (c == '\n' || c == '\t' || c == '\r') c = ' ';
            if (tl < 78 && !(c == ' ' && (!tl || title[tl - 1] == ' '))) { title[tl++] = c; title[tl] = 0; }
            continue;
        }
        if (c == '&') entity();
        else if (c >= 0xC0) utf8(c);
        else if (c >= 0x80) ;
        else out(c);
    }
    newline();
    while (nlines && tpool[loff[nlines - 1]] == 0) nlines--;
}

char errmsg[120];

int fetch(char *u)
{
    int r;
    if (!quiet) { ui_status("loading..."); refresh(); }
    strncpy(url, u, 299);
    mkdir("/files");
    r = http_get(u, TMP);
    if (r < 0) { net_error(errmsg, sizeof errmsg); return 0; }
    in = fopen(TMP, "rb");
    if (!in) { strcpy(errmsg, "cannot read the page"); return 0; }
    parse();
    fclose(in);
    remove(TMP);
    if (!title[0]) strncpy(title, url, 79);
    return 1;
}

// ---- the screen ----
int top, found = -1;
char findw[40];

void draw(char *status)
{
    int rows = screen_rows() - 2, i, j, y;
    char bar[120];
    snprintf(bar, sizeof bar, " %s", title);
    ui_title(bar);
    for (y = 0; y < rows; y++) {
        gotoxy(0, y + 1);
        i = top + y;
        if (i < nlines) {
            char *s = tpool + loff[i];
            int link = 0;
            textbackground(i == found ? BLUE : BLACK);
            for (j = 0; s[j]; j++) {
                if (s[j] == '[' && s[j + 1] >= '0' && s[j + 1] <= '9') link = 1;
                textcolor(link ? BRIGHT_CYAN : lattr[i] ? BRIGHT_YELLOW : WHITE);
                putchar(s[j]);
                if (s[j] == ']') link = 0;
            }
            textbackground(BLACK);
            printf("%*s", cols - j, "");
        } else printf("%*s", cols, "");
    }
    if (!status) {
        snprintf(bar, sizeof bar, cols >= 60 ? "%d%%  0-9 Enter: link  G url  B back  / find  L links  Q quit" : "%d%% 0-9 link G url B back / L Q", nlines > rows ? (top + rows) * 100 / nlines : 100);
        status = bar;
    }
    ui_status(status);
    refresh();
}

int pick_link(int n)
{
    if (n < 1 || n > nlinks) return 0;
    if (nhist < 10) strcpy(hist[nhist++], url);
    else { memmove(hist[0], hist[1], 9 * 300); strcpy(hist[9], url); }
    return 1;
}

int go(char *u)
{
    top = 0;
    found = -1;
    if (!fetch(u)) return 0;
    return 1;
}

void find_next(int from)
{
    int i, j, n = strlen(findw);
    char *s;
    for (i = from; i < nlines; i++) {
        s = tpool + loff[i];
        for (; *s; s++) {
            for (j = 0; j < n && lower(s[j]) == lower(findw[j]); j++) ;
            if (j == n) { found = i; top = i > 2 ? i - 2 : 0; return; }
        }
    }
    found = -1;
}

void save_text(void)
{
    char p[60];
    FILE *f;
    int i, n = 1;
    do { sprintf(p, "/files/page%d.txt", n++); f = fopen(p, "r"); if (f) fclose(f); } while (f && n < 1000);
    f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "%s\n%s\n\n", title, url);
    for (i = 0; i < nlines; i++) fprintf(f, "%s\n", tpool + loff[i]);
    for (i = 0; i < nlinks; i++) fprintf(f, "[%d] %s\n", i + 1, lpool + aoff[i]);
    fclose(f);
    sprintf(errmsg, "saved %s", p);
}

void list_links(void)
{
    char *items[MAXA];
    int i, k;
    if (!nlinks) return;
    for (i = 0; i < nlinks; i++) items[i] = lpool + aoff[i];
    k = ui_list("Links - Enter opens", items, nlinks, 0, "");
    if (k >= 0 && pick_link(k + 1)) { char u[300]; strcpy(u, lpool + aoff[k]); if (!go(u)) { nhist--; go(hist[nhist]); } }
}

void viewer(void)
{
    int k, rows, num = 0;
    char st[100], u[300];
    errmsg[0] = 0;
    cursor(0);
    cls();
    for (;;) {
        rows = screen_rows() - 2;
        if (top > nlines - rows) top = nlines - rows;
        if (top < 0) top = 0;
        if (num) { sprintf(st, "link %d - Enter opens it", num); draw(st); }
        else draw(errmsg[0] ? errmsg : 0);
        errmsg[0] = 0;
        k = getkey();
        if (k >= '0' && k <= '9') { if (num < 1000) num = num * 10 + k - '0'; continue; }
        if (num && (k == KEY_ENTER || k == '\r')) {
            if (num > nlinks) sprintf(errmsg, "there is no link %d", num);
            else {
                strcpy(u, lpool + aoff[num - 1]);
                pick_link(num);
                if (!go(u)) { char e[120]; strcpy(e, errmsg); nhist--; go(hist[nhist]); strcpy(errmsg, e); }
            }
            num = 0;
            cls();
            continue;
        }
        if (num && k == KEY_BACKSPACE) { num /= 10; continue; }
        num = 0;
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == KEY_DOWN) top++;
        else if (k == KEY_UP) top--;
        else if (k == ' ' || k == KEY_PGDN) top += rows - 1;
        else if (k == '-' || k == KEY_PGUP) top -= rows - 1;
        else if (k == KEY_HOME) top = 0;
        else if (k == KEY_END) top = nlines;
        else if (k == 'b' || k == 'B' || k == KEY_LEFT) {
            if (nhist) { nhist--; strcpy(u, hist[nhist]); go(u); cls(); }
            else strcpy(errmsg, "nothing to go back to");
        } else if (k == 'g' || k == 'G') {
            strcpy(u, url);
            if (ui_input("URL", u, 299) == 1 && u[0]) {
                char full[300];
                if (!strstr(u, "://")) { snprintf(full, 300, "http://%s", u); strcpy(u, full); }
                if (nhist < 10) strcpy(hist[nhist++], url);
                if (!go(u)) { char e[120]; strcpy(e, errmsg); nhist--; go(hist[nhist]); strcpy(errmsg, e); }
            }
            cls();
        } else if (k == 'r' || k == 'R') { strcpy(u, url); go(u); cls(); }
        else if (k == '/') {
            if (ui_input("find", findw, 39) == 1 && findw[0]) { find_next(top); if (found < 0) sprintf(errmsg, "%s: not found", findw); }
        } else if ((k == 'n' || k == 'N') && findw[0]) {
            find_next(found + 1);
            if (found < 0) sprintf(errmsg, "no more %s", findw);
        } else if (k == 'l' || k == 'L') { list_links(); cls(); }
        else if (k == 's' || k == 'S') save_text();
    }
    cursor(1);
    cls();
}

void load_cfg(void)
{
    char l[220];
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        int n = strlen(l);
        while (n && (l[n - 1] == '\n' || l[n - 1] == '\r' || l[n - 1] == ' ')) l[--n] = 0;
        if (!strncmp(l, "home ", 5) && l[5]) strncpy(home, l + 5, 199);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    int i, dump = 0, links = 0;
    char *u = 0, full[300];
    load_cfg();
    cols = screen_cols();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d")) dump = 1;
        else if (!strcmp(argv[i], "-l")) links = 1;
        else u = argv[i];
    }
    if (!u) u = home;
    if (!strstr(u, "://")) { snprintf(full, 300, "http://%s", u); u = full; }
    if (dump || links) { cols = 79; quiet = 1; }
    if (!go(u)) { printf("browse: %s\n", errmsg); return 1; }
    if (dump || links) {
        if (dump) { printf("%s\n\n", title); for (i = 0; i < nlines; i++) printf("%s\n", tpool + loff[i]); }
        if (dump && links && nlinks) printf("\n");
        if (links) for (i = 0; i < nlinks; i++) printf("[%d] %s\n", i + 1, lpool + aoff[i]);
        if (cut) printf("(the page was cut: it is too long)\n");
        return 0;
    }
    viewer();
    return 0;
}

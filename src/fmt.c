/* fmt.c - `fmt`: tidy the layout of a C file.
 *
 *   fmt FILE.c [...]     format in place
 *   fmt -c FILE.c        only say whether it would change
 *
 * What it changes: indentation (by braces, `tabsize` spaces a level,
 * case labels at the level of their switch), a space after if/for/while/
 * switch/return and after commas, a space before an opening brace at the end
 * of a line, trailing spaces, more than two blank lines in a row.
 * Strings, comments, # lines and lines that continue a ( ... ) or an
 * initialiser { ... } (which are often lined up by hand) keep their layout.
 * The editor formats with F8 or Ctrl+L, and on every save when "Format on save"
 * is on in settings.
 */
#include "fmt.h"
#include "config.h"
#include "console.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct { char *p; int n, cap; } Buf;

static int put(Buf *b, const char *s, int n)
{
    if (b->n + n + 1 > b->cap) {
        int c = (b->n + n + 1) * 2;
        char *q = (char *)realloc(b->p, (size_t)c);
        if (!q) return 0;
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->n, s, (size_t)n);
    b->n += n;
    b->p[b->n] = 0;
    return 1;
}

static int is_word(const char *s, int n, const char *w)
{
    int l = (int)strlen(w);
    return n >= l && !strncmp(s, w, (size_t)l) && (n == l || !(isalnum((unsigned char)s[l]) || s[l] == '_'));
}

/* one line of code (no leading spaces) with the spacing tidied; comment
 * state carries over lines. lead_close: the line starts with } */
static void tidy(const char *s, int n, Buf *o, int *in_com, int *opens, int *closes, int *lead_close)
{
    int i = 0, in_str = 0, start = o->n;
    *opens = *closes = 0;
    *lead_close = 0;
    while (i < n) {
        char c = s[i];
        if (*in_com) {
            if (c == '*' && i + 1 < n && s[i + 1] == '/') { put(o, "*/", 2); i += 2; *in_com = 0; continue; }
            put(o, &c, 1); i++; continue;
        }
        if (in_str) {
            put(o, &c, 1);
            if (c == '\\' && i + 1 < n) { put(o, s + i + 1, 1); i += 2; continue; }
            if (c == in_str) in_str = 0;
            i++;
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '/') { put(o, s + i, n - i); break; }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') { put(o, "/*", 2); i += 2; *in_com = 1; continue; }
        if (c == '"' || c == '\'') { in_str = c; put(o, &c, 1); i++; continue; }
        if (c == '\t') c = ' ';
        if (c == ',') {
            while (o->n > start && o->p[o->n - 1] == ' ') o->n--;
            put(o, ",", 1);
            i++;
            if (i < n && s[i] != ' ' && s[i] != '\t' && s[i] != '\n') put(o, " ", 1);
            continue;
        }
        if (isalpha((unsigned char)c) && (o->n == start || !(isalnum((unsigned char)o->p[o->n - 1]) || o->p[o->n - 1] == '_'))) {
            static const char *kw[] = {"if", "for", "while", "switch", "return", 0};
            int k;
            for (k = 0; kw[k]; k++)
                if (is_word(s + i, n - i, kw[k])) {
                    int l = (int)strlen(kw[k]);
                    put(o, s + i, l);
                    i += l;
                    if (i < n && (s[i] == '(' || (s[i] == '-' && k == 4) || (s[i] == '"' && k == 4))) put(o, " ", 1);
                    break;
                }
            if (kw[k]) continue;
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_')) { put(o, s + i, 1); i++; }
            continue;
        }
        if (c == '{' && o->n > start && o->p[o->n - 1] == ')') put(o, " ", 1);
        put(o, &c, 1);
        i++;
    }
    while (o->n > start && o->p[o->n - 1] == ' ') o->n--;   /* trailing spaces */
    if (o->p) o->p[o->n] = 0;
    *lead_close = o->n > start && o->p[start] == '}';
}

#define MAXD 64

char *fmt_c(const char *in, int n, int tab, int *outlen)
{
    Buf o = {0, 0, 0}, line = {0, 0, 0};
    int i = 0, depth = 0, in_com = 0, blanks = 0, inner = 0;
    int body[MAXD], open[MAXD], isw[MAXD];   /* per brace depth: statement indent, the opener's indent, a switch */
    char kind[MAXD * 2];                     /* open braces/parens: 'b' block, 'i' inline brace, '(' */
    int nk = 0, pending_sw = 0, hang = 0, macro = 0, cont = 0;
    if (tab < 1 || tab > 8) tab = 4;
    if (!put(&o, "", 0)) return 0;
    body[0] = 0; open[0] = 0; isw[0] = 0;
    while (i < n) {
        int e = i, s, opens, closes, lead, ind, k, was_com = in_com, label, ee;
        while (e < n && in[e] != '\n') e++;
        s = i;
        while (s < e && (in[s] == ' ' || in[s] == '\t' || in[s] == '\r')) s++;
        ee = e;
        while (ee > s && in[ee - 1] == '\r') ee--;
        if (s == ee) {                           /* blank */
            if (!was_com && ++blanks > 2) { i = e + 1; continue; }
            put(&o, "\n", 1);
            i = e + 1;
            continue;
        }
        blanks = 0;
        if (was_com || in[s] == '#' || macro) {  /* inside a block comment, # lines and their \ lines: as they are */
            macro = (macro || in[s] == '#') && ee > s && in[ee - 1] == '\\';
            line.n = 0;
            if (was_com) tidy(in + i, ee - i, &line, &in_com, &opens, &closes, &lead);
            else { while (ee > i && in[ee - 1] == ' ') ee--; }
            put(&o, was_com ? in + i : in + s, ee - (was_com ? i : s));
            put(&o, "\n", 1);
            i = e + 1;
            continue;
        }
        line.n = 0;
        tidy(in + s, ee - s, &line, &in_com, &opens, &closes, &lead);
        if (inner || (cont && line.p[0] != '{' && line.p[0] != '}')) {   /* a continued line: keep its alignment */
            put(&o, in + i, s - i);
            ind = -1;
        } else {
            int d = depth < MAXD ? depth : MAXD - 1;
            label = (is_word(line.p, line.n, "case") || is_word(line.p, line.n, "default")) && isw[d];
            if (lead) ind = open[d];
            else if (label) ind = body[d] - 1;
            else if (hang && line.p[0] == '{') ind = body[d] + hang - 1;
            else ind = body[d] + hang;
            if (ind < 0) ind = 0;
            for (k = 0; k < ind * tab; k++) put(&o, " ", 1);
        }
        put(&o, line.p, line.n);
        put(&o, "\n", 1);
        {   /* braces and parens on this line */
            int j, q = 0, com = 0, sw = is_word(line.p, line.n, "switch") || strstr(line.p, " switch (") != 0;
            if (sw) pending_sw = 1;
            for (j = 0; j < line.n; j++) {
                char c = line.p[j];
                if (com) { if (c == '*' && line.p[j + 1] == '/') { com = 0; j++; } continue; }
                if (q) { if (c == '\\') j++; else if (c == q) q = 0; continue; }
                if (c == '/' && line.p[j + 1] == '/') break;
                if (c == '/' && line.p[j + 1] == '*') { com = 1; j++; continue; }
                if (c == '"' || c == '\'') { q = c; continue; }
                if (c == '(' || (c == '{' && (inner || j + 1 < line.n))) {
                    int rest = 0, t;              /* is there code after this { on the line? */
                    for (t = j + 1; t < line.n && line.p[t] == ' '; t++) ;
                    rest = t < line.n && !(line.p[t] == '/' && (line.p[t + 1] == '/' || line.p[t + 1] == '*'));
                    if (c == '{' && !inner && !rest) goto block;
                    if (nk < (int)sizeof kind) kind[nk++] = c == '(' ? '(' : 'i';
                    inner++;
                    continue;
                }
                if (c == ')' || (c == '}' && inner)) {
                    if (inner) { inner--; if (nk) nk--; }
                    continue;
                }
                if (c == '{') {
                  block:
                    if (depth + 1 < MAXD) {
                        int d = depth + 1, cur = ind < 0 ? body[depth < MAXD ? depth : MAXD - 1] : ind;
                        open[d] = cur;
                        body[d] = cur + 1;
                        isw[d] = pending_sw;
                    }
                    pending_sw = 0;
                    depth++;
                    if (nk < (int)sizeof kind) kind[nk++] = 'b';
                    continue;
                }
                if (c == '}') {
                    if (depth > 0) depth--;
                    if (nk) nk--;
                }
            }
        }
        {   /* does the next line hang under this one, or continue it? */
            int l = line.n, j, q = 0;
            char last;
            for (j = 0; j < line.n; j++) {       /* the code part, without a comment at the end */
                char c = line.p[j];
                if (q) { if (c == '\\') j++; else if (c == q) q = 0; continue; }
                if (c == '"' || c == '\'') q = c;
                else if (c == '/' && (line.p[j + 1] == '/' || line.p[j + 1] == '*')) { l = j; break; }
            }
            while (l > 0 && line.p[l - 1] == ' ') l--;
            last = l ? line.p[l - 1] : 0;
            {
                int ctl = is_word(line.p, l, "if") || is_word(line.p, l, "else") || is_word(line.p, l, "for")
                          || is_word(line.p, l, "while") || (l >= 6 && !strncmp(line.p, "} else", 6));
                int label = is_word(line.p, l, "case") || is_word(line.p, l, "default");
                if (inner) ;
                else if (ctl && last != ';' && last != '{' && last != '}') { hang++; cont = 0; }
                else {
                    hang = 0;
                    /* an unfinished statement: the next line continues it (not after a function head) */
                    cont = l && !label && last != ';' && last != '{' && last != '}' && last != ':' && last != ','
                           && !(last == ')' && depth == 0) && depth > 0 && line.p[0] != '}';
                }
            }
        }
        i = e + 1;
    }
    /* no more than one newline at the end */
    while (o.n > 1 && o.p[o.n - 1] == '\n' && o.p[o.n - 2] == '\n') o.n--;
    if (n && o.n && in[n - 1] != '\n' && o.p[o.n - 1] == '\n') o.n--;
    if (o.p) o.p[o.n] = 0;
    free(line.p);
    if (outlen) *outlen = o.n;
    return o.p;
}

int fmt_is_c(const char *path)
{
    size_t l = strlen(path);
    return l > 2 && path[l - 2] == '.' && (path[l - 1] == 'c' || path[l - 1] == 'h' || path[l - 1] == 'C' || path[l - 1] == 'H');
}

int c_fmt(int argc, char **argv)
{
    int i, check = 0, rc = 0, files = 0;
    for (i = 1; i < argc; i++) {
        char full[VFS_PATH], *in, *out;
        int n, m;
        if (!strcmp(argv[i], "-c")) { check = 1; continue; }
        files++;
        if (!vfs_resolve(argv[i], full) || !(in = vfs_load(full, &n, 0))) { con_printf("fmt: cannot read %s\n", argv[i]); rc = 1; continue; }
        out = fmt_c(in, n, g_conf.tabsize, &m);
        if (!out) { con_puts("fmt: out of memory\n"); free(in); return 1; }
        if (m == n && !memcmp(in, out, (size_t)n)) con_printf("%s: already tidy\n", argv[i]);
        else if (check) { con_printf("%s: would change\n", argv[i]); rc = 1; }
        else if (vfs_save(full, out, m)) con_printf("%s: formatted\n", argv[i]);
        else { con_printf("fmt: cannot write %s\n", argv[i]); rc = 1; }
        free(in);
        free(out);
    }
    if (!files) {
        con_puts("usage: fmt FILE.c [...]   tidy the indentation and spacing\n"
                 "       fmt -c FILE.c       only check\n"
                 "In the editor: F8 or Ctrl+L. Format on save: settings -> Editor.\n");
        return 1;
    }
    return rc;
}

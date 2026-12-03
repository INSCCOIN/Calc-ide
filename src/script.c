/* script.c - pipes, redirection and shell scripts.
 *
 * Command lines:
 *   ls | grep .c | sort         the output of each command feeds the next
 *   ls -l > files.txt           output to a file (>> appends)
 *   sort < names.txt            input from a file
 * The PicoCalc runs one thing at a time, so a pipe is a temporary file in
 * /bin/tmp: each command runs to the end before the next one starts.
 *
 * Scripts (.sh files, run as `NAME`, `NAME.sh` or `sh FILE [ARGS]`):
 *   # a comment
 *   NAME=value        $NAME ${NAME}, $1..$9, $0 (the script), $# (arguments),
 *                     $? (the last command's result, 0 = worked), $(command)
 *   let N = $N * 2 + 1     integer arithmetic
 *   read NAME [PROMPT]     a line from the keyboard
 *   if COND ... else ... end      (fi works too)
 *   while COND ... end            (done works too)
 *   for X in a b *.c ... end      (wildcards list files)
 *   for I in 1..10 ... end
 *   break, continue, shift, exit [N]
 * COND: A == B, A != B, A < B, A > B, A <= B, A >= B (numbers or text),
 * exists PATH, isdir PATH, ok / failed (the last command), not COND,
 * or any command (true if it worked). Ctrl+C or Brk stops a script.
 *
 * Filters for pipes: grep, head, tail, wc, sort (and cat/more read a pipe).
 */
#include "script.h"
#include "shell.h"
#include "console.h"
#include "lineedit.h"
#include "config.h"
#include "vfs.h"
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

#define TMP_DIR   "/bin/tmp"
#define LINE_MAX  256
#define MAX_VARS  32
#define MAX_DEPTH 6

int shell_dispatch(char *line);         /* shell.c: one simple command */
extern int shell_last_rc;

/* ------------------------------------------------------------------ */
/* command lines: | < > >>                                             */
/* ------------------------------------------------------------------ */

/* copies the word after a redirection sign (quotes allowed); returns
 * where the command continues */
static char *redir_word(char *p, char *out, int cap)
{
    int n = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') {
        p++;
        while (*p && *p != '"') { if (n < cap - 1) out[n++] = *p; p++; }
        if (*p) p++;
    } else
        while (*p && *p != ' ' && *p != '\t' && *p != '<' && *p != '>') { if (n < cap - 1) out[n++] = *p; p++; }
    out[n] = 0;
    return p;
}

/* takes < > >> out of a command; returns 0 on a syntax error */
static int take_redirs(char *cmd, char *in, char *out, int *append)
{
    char *s = cmd, *d = cmd, word[VFS_PATH];
    int q = 0;
    in[0] = out[0] = 0;
    *append = 0;
    while (*s) {
        if (*s == '"') q = !q;
        if (!q && (*s == '<' || *s == '>')) {
            char kind = *s++;
            int app = 0;
            if (kind == '>' && *s == '>') { app = 1; s++; }
            s = redir_word(s, word, sizeof word);
            if (!word[0]) { con_printf("sh: missing file name after %s\n", kind == '<' ? "<" : app ? ">>" : ">"); return 0; }
            if (kind == '<') strcpy(in, word);
            else { strcpy(out, word); *append = app; }
            continue;
        }
        *d++ = *s++;
    }
    *d = 0;
    return 1;
}

static int has_special(const char *s)
{
    int q = 0;
    for (; *s; s++) {
        if (*s == '"') q = !q;
        else if (!q && (*s == '|' || *s == '<' || *s == '>')) return 1;
    }
    return 0;
}

/* one command with its input and output files (paths resolved here) */
static int run_stage(char *cmd, const char *in, const char *out, int append)
{
    char p[VFS_PATH];
    vfile *fi = 0, *fo = 0;
    int rc;
    if (in && in[0]) {
        if (!vfs_resolve(in, p) || !(fi = vfs_open(p, "r"))) { con_printf("sh: cannot read %s: %s\n", in, vfs_error()); return 1; }
    }
    if (out && out[0]) {
        if (vfs_resolve(out, p)) {             /* > /new/folder/file makes the folder */
            char *sl = strrchr(p, '/');
            if (sl && sl > p) { *sl = 0; if (!vfs_stat(p, 0, 0)) vfs_mkdirs(p); *sl = '/'; }
        }
        if (!vfs_resolve(out, p) || !(fo = vfs_open(p, append ? "a" : "w"))) {
            con_printf("sh: cannot write %s: %s\n", out, vfs_error());
            if (fi) vfs_close(fi);
            return 1;
        }
    }
    {
        vfile *old_in = 0, *old_out = 0;
        if (fi) old_in = con_redirect_in(fi);
        if (fo) old_out = con_redirect_out(fo);
        rc = shell_dispatch(cmd);
        if (fo) { con_redirect_out(old_out); vfs_close(fo); }
        if (fi) { con_redirect_in(old_in); vfs_close(fi); }
    }
    return rc;
}

int script_exec_line(const char *line)
{
    char buf[LINE_MAX], *stages[8], *s;
    char in[VFS_PATH], out[VFS_PATH], tmp[2][VFS_PATH];
    int n = 0, i, q = 0, append, rc = 0;
    snprintf(buf, sizeof buf, "%s", line);
    if (!has_special(buf)) return shell_dispatch(buf);
    /* split at | outside quotes */
    stages[n++] = buf;
    for (s = buf; *s; s++) {
        if (*s == '"') q = !q;
        else if (!q && *s == '|') {
            if (n == 8) { con_puts("sh: at most 8 commands in a pipe\n"); return 1; }
            *s = 0;
            stages[n++] = s + 1;
        }
    }
    if (n > 1) {
        if (!vfs_mounted()) { con_puts("sh: pipes need the SD card\n"); return 1; }
        vfs_mkdirs(TMP_DIR);
    }
    for (i = 0; i < n; i++) {
        const char *src, *dst;
        snprintf(tmp[i & 1], VFS_PATH, TMP_DIR "/pipe%d.txt", i & 1);
        if (!take_redirs(stages[i], in, out, &append)) return 2;
        { char *t = stages[i]; while (*t == ' ') t++; if (!*t) { con_puts("sh: empty command in a pipe\n"); return 2; } }
        src = in[0] ? in : i > 0 ? tmp[(i - 1) & 1] : 0;
        dst = out[0] ? out : i < n - 1 ? tmp[i & 1] : 0;
        if (i < n - 1 && out[0]) {          /* "a > f | b": b gets nothing */
            vfs_save(tmp[i & 1], "", 0);
            rc = run_stage(stages[i], src, out, append);
            continue;
        }
        rc = run_stage(stages[i], src, dst, out[0] ? append : 0);
        if (con_poll_break()) break;
    }
    if (n > 1) { vfs_remove(TMP_DIR "/pipe0.txt"); vfs_remove(TMP_DIR "/pipe1.txt"); }
    return rc;
}

/* ------------------------------------------------------------------ */
/* filters                                                             */
/* ------------------------------------------------------------------ */

/* the file named by arg, or the redirected input */
static vfile *filter_in(const char *cmd, const char *arg, int *own)
{
    char p[VFS_PATH];
    vfile *f;
    *own = 0;
    if (!arg) {
        if (con_in_redirected()) return con_in_file();
        con_printf("%s: give a file, or use it in a pipe: ls | %s\n", cmd, cmd);
        return 0;
    }
    if (!vfs_resolve(arg, p) || !(f = vfs_open(p, "r"))) { con_printf("%s: cannot read %s: %s\n", cmd, arg, vfs_error()); return 0; }
    *own = 1;
    return f;
}

/* a line from a file; -1 at the end */
static int get_line(vfile *f, char *buf, int max)
{
    int n = 0, got = 0;
    char c;
    while (vfs_read(f, &c, 1) == 1) {
        got = 1;
        if (c == '\n') break;
        if (c != '\r' && n < max - 1) buf[n++] = c;
    }
    buf[n] = 0;
    return got ? n : -1;
}

static int contains(const char *hay, const char *w, int icase)
{
    size_t n = strlen(w);
    if (!n) return 1;
    for (; *hay; hay++) if (icase ? !strncasecmp(hay, w, n) : !strncmp(hay, w, n)) return 1;
    return 0;
}

int c_grep(int argc, char **argv)
{
    int i, icase = 0, invert = 0, count = 0, number = 0, quiet = 0, own, n = 0, ln = 0;
    const char *pat = 0, *file = 0;
    char line[LINE_MAX];
    vfile *f;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] && !pat) {
            const char *o;
            for (o = argv[i] + 1; *o; o++) {
                if (*o == 'i') icase = 1;
                else if (*o == 'v') invert = 1;
                else if (*o == 'c') count = 1;
                else if (*o == 'n') number = 1;
                else if (*o == 'q') quiet = 1;
            }
        } else if (!pat) pat = argv[i];
        else file = argv[i];
    }
    if (!pat) { con_puts("usage: grep [-i] [-v] [-c] [-n] [-q] TEXT [FILE]\n"); return 2; }
    if (!(f = filter_in("grep", file, &own))) return 2;
    while (get_line(f, line, sizeof line) >= 0) {
        ln++;
        if (contains(line, pat, icase) == invert) continue;
        n++;
        if (count || quiet) continue;
        if (number) con_printf("%d:", ln);
        con_printf("%s\n", line);
        if (con_poll_break()) break;
    }
    if (own) vfs_close(f);
    if (count) con_printf("%d\n", n);
    return n ? 0 : 1;
}

static int count_arg(int argc, char **argv, int *n, const char **file)
{
    int i;
    *n = 10;
    *file = 0;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && isdigit((unsigned char)argv[i][1])) *n = atoi(argv[i] + 1);
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) *n = atoi(argv[++i]);
        else *file = argv[i];
    }
    return 1;
}

int c_head(int argc, char **argv)
{
    int n, own, i = 0;
    const char *file;
    char line[LINE_MAX];
    vfile *f;
    count_arg(argc, argv, &n, &file);
    if (!(f = filter_in("head", file, &own))) return 2;
    while (i < n && get_line(f, line, sizeof line) >= 0) { con_printf("%s\n", line); i++; }
    if (own) vfs_close(f);
    return 0;
}

int c_tail(int argc, char **argv)
{
    int n, own, i, total = 0, start;
    const char *file;
    char line[LINE_MAX], **keep;
    vfile *f;
    count_arg(argc, argv, &n, &file);
    if (n < 1) n = 1;
    if (n > 500) n = 500;
    if (!(keep = calloc((size_t)n, sizeof *keep))) { con_puts("tail: out of memory\n"); return 2; }
    if (!(f = filter_in("tail", file, &own))) { free(keep); return 2; }
    while (get_line(f, line, sizeof line) >= 0) {
        free(keep[total % n]);
        keep[total % n] = strdup(line);
        total++;
    }
    if (own) vfs_close(f);
    start = total > n ? total - n : 0;
    for (i = start; i < total; i++) con_printf("%s\n", keep[i % n] ? keep[i % n] : "");
    for (i = 0; i < n; i++) free(keep[i]);
    free(keep);
    return 0;
}

static void wc_print(const char *mode, int lines, int words, long bytes, const char *name)
{
    if (mode && !strcmp(mode, "-l")) con_printf("%d", lines);
    else if (mode && !strcmp(mode, "-w")) con_printf("%d", words);
    else if (mode && !strcmp(mode, "-c")) con_printf("%ld", bytes);
    else con_printf("%d lines, %d words, %ld bytes", lines, words, bytes);
    con_printf(name ? "  %s\n" : "\n", name);
}

int c_wc(int argc, char **argv)
{
    int own, i, first = 1, nfiles, rc = 0, tl = 0, tw = 0;
    long tb = 0;
    char c;
    vfile *f;
    const char *mode = 0;
    if (argc > 1 && argv[1][0] == '-' && argv[1][1]) { mode = argv[1]; first = 2; }
    nfiles = argc - first;
    for (i = first; i < argc || (i == first && !nfiles); i++) {
        int lines = 0, words = 0, inword = 0;
        long bytes = 0;
        const char *file = nfiles ? argv[i] : 0;
        if (!(f = filter_in("wc", file, &own))) { rc = 2; continue; }
        while (vfs_read(f, &c, 1) == 1) {
            bytes++;
            if (c == '\n') lines++;
            if (isspace((unsigned char)c)) inword = 0;
            else if (!inword) { inword = 1; words++; }
        }
        if (own) vfs_close(f);
        wc_print(mode, lines, words, bytes, nfiles > 1 ? file : 0);
        tl += lines; tw += words; tb += bytes;
    }
    if (nfiles > 1) wc_print(mode, tl, tw, tb, "total");
    return rc;
}

static int sort_rev, sort_num, sort_icase;

static int sort_cmp(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int r;
    if (sort_num) {
        double dx = atof(x), dy = atof(y);
        r = dx < dy ? -1 : dx > dy;
    } else r = sort_icase ? strcasecmp(x, y) : strcmp(x, y);
    return sort_rev ? -r : r;
}

int c_sort(int argc, char **argv)
{
    int i, own, n = 0, cap = 64, uniq = 0;
    const char *file = 0;
    char line[LINE_MAX], **v;
    vfile *f;
    sort_rev = sort_num = sort_icase = 0;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            const char *o;
            for (o = argv[i] + 1; *o; o++) {
                if (*o == 'r') sort_rev = 1;
                else if (*o == 'n') sort_num = 1;
                else if (*o == 'f' || *o == 'i') sort_icase = 1;
                else if (*o == 'u') uniq = 1;
            }
        } else file = argv[i];
    }
    if (!(f = filter_in("sort", file, &own))) return 2;
    v = malloc((size_t)cap * sizeof *v);
    while (v && get_line(f, line, sizeof line) >= 0) {
        if (n == cap) {
            char **w = realloc(v, (size_t)cap * 2 * sizeof *v);
            if (!w) break;
            v = w;
            cap *= 2;
        }
        if (!(v[n] = strdup(line))) break;
        n++;
    }
    if (own) vfs_close(f);
    if (!v) { con_puts("sort: out of memory\n"); return 2; }
    qsort(v, (size_t)n, sizeof *v, sort_cmp);
    for (i = 0; i < n; i++) {
        if (!uniq || !i || strcmp(v[i], v[i - 1])) con_printf("%s\n", v[i]);
    }
    for (i = 0; i < n; i++) free(v[i]);
    free(v);
    return 0;
}

/* ------------------------------------------------------------------ */
/* scripts                                                             */
/* ------------------------------------------------------------------ */

typedef struct { char name[16]; char val[128]; } Var;

enum { B_IF, B_WHILE, B_FOR };

typedef struct {
    int type, start, end;
    char var[16];
    char **items;
    int nitems, item;
} Block;

typedef struct {
    char **lines;
    int n;
    Var vars[MAX_VARS];
    int nvars;
    char args[10][64];
    int nargs;                      /* $1..$nargs */
    char path[VFS_PATH];
    Block blk[16];
    int nblk;
} Script;

static int depth;

static Var *var_find(Script *sc, const char *name, int make)
{
    int i;
    for (i = 0; i < sc->nvars; i++) if (!strcmp(sc->vars[i].name, name)) return &sc->vars[i];
    if (!make || sc->nvars == MAX_VARS) return 0;
    snprintf(sc->vars[sc->nvars].name, sizeof sc->vars[0].name, "%s", name);
    sc->vars[sc->nvars].val[0] = 0;
    return &sc->vars[sc->nvars++];
}

static void var_set(Script *sc, const char *name, const char *val)
{
    Var *v = var_find(sc, name, 1);
    if (v) snprintf(v->val, sizeof v->val, "%s", val);
    else con_printf("%s: too many variables\n", sc->path);
}

static int valid_name(const char *s, int len)
{
    int i;
    if (len < 1 || len > 15 || !(isalpha((unsigned char)s[0]) || s[0] == '_')) return 0;
    for (i = 1; i < len; i++) if (!(isalnum((unsigned char)s[i]) || s[i] == '_')) return 0;
    return 1;
}

/* $(command): its output, newlines turned into spaces */
static void substitute(const char *cmd, char *out, int cap)
{
    char path[] = TMP_DIR "/subst.txt", *txt;
    vfile *f;
    int len, i;
    out[0] = 0;
    if (!vfs_mounted()) return;
    vfs_mkdirs(TMP_DIR);
    if (!(f = vfs_open(path, "w"))) return;
    {
        vfile *old = con_redirect_out(f);
        shell_last_rc = script_exec_line(cmd);
        con_redirect_out(old);
    }
    vfs_close(f);
    txt = vfs_load(path, &len, 0);
    vfs_remove(path);
    if (!txt) return;
    while (len > 0 && (txt[len - 1] == '\n' || txt[len - 1] == '\r' || txt[len - 1] == ' ')) txt[--len] = 0;
    for (i = 0; i < len; i++) if (txt[i] == '\n') txt[i] = ' '; else if (txt[i] == '\r') txt[i] = ' ';
    snprintf(out, (size_t)cap, "%s", txt);
    free(txt);
}

static void expand(Script *sc, const char *in, char *out, int cap)
{
    int n = 0;
    char name[16], val[256];
    while (*in && n < cap - 1) {
        const char *v = 0;
        if (in[0] == '\\' && in[1] == '$') { out[n++] = '$'; in += 2; continue; }
        if (*in != '$') { out[n++] = *in++; continue; }
        in++;
        if (*in == '(') {                          /* $(command) */
            char cmd[LINE_MAX];
            int k = 0, lvl = 1;
            in++;
            while (*in && k < (int)sizeof cmd - 1) {
                if (*in == '(') lvl++;
                if (*in == ')' && !--lvl) break;
                cmd[k++] = *in++;
            }
            cmd[k] = 0;
            if (*in == ')') in++;
            {
                char ex[LINE_MAX];
                expand(sc, cmd, ex, sizeof ex);
                substitute(ex, val, sizeof val);
            }
            v = val;
        } else if (isdigit((unsigned char)*in)) {
            int k = *in++ - '0';
            v = k == 0 ? sc->path : k <= sc->nargs ? sc->args[k] : "";
        } else if (*in == '#') { in++; snprintf(val, sizeof val, "%d", sc->nargs); v = val; }
        else if (*in == '?') { in++; snprintf(val, sizeof val, "%d", shell_last_rc); v = val; }
        else {
            int k = 0, brace = *in == '{';
            Var *var;
            if (brace) in++;
            while ((isalnum((unsigned char)*in) || *in == '_') && k < 15) name[k++] = *in++;
            name[k] = 0;
            if (brace && *in == '}') in++;
            if (!k) { out[n++] = '$'; continue; }
            var = var_find(sc, name, 0);
            v = var ? var->val : "";
        }
        while (*v && n < cap - 1) out[n++] = *v++;
    }
    out[n] = 0;
}

/* split into words; "quoted words" keep spaces (and may be empty) */
static int words(char *s, char **w, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (*s == '"') {
            w[n++] = ++s;
            while (*s && *s != '"') s++;
        } else {
            w[n++] = s;
            while (*s && *s != ' ' && *s != '\t') s++;
        }
        if (*s) *s++ = 0;
    }
    return n;
}

/* integer expressions for let */
static const char *ep;
static int eerr;
static long e_sum(void);

static void e_skip(void) { while (*ep == ' ') ep++; }

static long e_atom(void)
{
    long v;
    e_skip();
    if (*ep == '(') { ep++; v = e_sum(); e_skip(); if (*ep == ')') ep++; else eerr = 1; return v; }
    if (*ep == '-') { ep++; return -e_atom(); }
    if (*ep == '+') { ep++; return e_atom(); }
    if (isdigit((unsigned char)*ep)) return strtol(ep, (char **)&ep, 0);
    eerr = 1;
    return 0;
}

static long e_prod(void)
{
    long v = e_atom(), r;
    for (;;) {
        e_skip();
        if (*ep != '*' && *ep != '/' && *ep != '%') return v;
        {
            char op = *ep++;
            r = e_atom();
            if (op == '*') v *= r;
            else if (!r) { eerr = 2; return 0; }
            else if (op == '/') v /= r;
            else v %= r;
        }
    }
}

static long e_sum(void)
{
    long v = e_prod();
    for (;;) {
        e_skip();
        if (*ep == '+') { ep++; v += e_prod(); }
        else if (*ep == '-') { ep++; v -= e_prod(); }
        else return v;
    }
}

static int is_number(const char *s, long *v)
{
    char *e;
    if (!*s) return 0;
    *v = strtol(s, &e, 0);
    return *e == 0;
}

static int cond(Script *sc, const char *raw)
{
    char ex[LINE_MAX], *w[8];
    int n, r;
    long a, b;
    expand(sc, raw, ex, sizeof ex);
    n = words(ex, w, 8);
    if (n >= 1 && !strcmp(w[0], "not")) {
        char rest[LINE_MAX];
        const char *p = raw;
        while (*p == ' ') p++;
        p += 3;
        snprintf(rest, sizeof rest, "%s", p);
        return !cond(sc, rest);
    }
    if (n == 0) return 0;
    if (n == 1) {
        if (!strcmp(w[0], "true")) return 1;
        if (!strcmp(w[0], "ok")) return shell_last_rc == 0;
        if (!strcmp(w[0], "failed")) return shell_last_rc != 0;
        if (!strcmp(w[0], "false") || !strcmp(w[0], "0")) return 0;
        if (is_number(w[0], &a)) return a != 0;
    }
    if (n == 2 && (!strcmp(w[0], "exists") || !strcmp(w[0], "isdir") || !strcmp(w[0], "isfile"))) {
        char p[VFS_PATH];
        int isdir = 0;
        if (!vfs_resolve(w[1], p) || !vfs_stat(p, &isdir, 0)) return 0;
        return w[0][2] == 'd' ? isdir : w[0][2] == 'f' ? !isdir : 1;
    }
    if (n == 3) {
        const char *op = w[1];
        if (!strcmp(op, "==") || !strcmp(op, "=") || !strcmp(op, "!=") || !strcmp(op, "<") ||
            !strcmp(op, ">") || !strcmp(op, "<=") || !strcmp(op, ">=")) {
            if (is_number(w[0], &a) && is_number(w[2], &b)) r = a < b ? -1 : a > b;
            else r = strcmp(w[0], w[2]);
            if (op[0] == '=') return r == 0;
            if (op[0] == '!') return r != 0;
            if (!strcmp(op, "<")) return r < 0;
            if (!strcmp(op, ">")) return r > 0;
            if (!strcmp(op, "<=")) return r <= 0;
            return r >= 0;
        }
    }
    /* a command: true if it worked */
    expand(sc, raw, ex, sizeof ex);
    shell_last_rc = script_exec_line(ex);
    return shell_last_rc == 0;
}

static const char *first_word(const char *s, char *w, int cap)
{
    int n = 0;
    while (*s == ' ' || *s == '\t') s++;
    while (*s && *s != ' ' && *s != '\t' && n < cap - 1) w[n++] = *s++;
    w[n] = 0;
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static int opens(const char *w) { return !strcmp(w, "if") || !strcmp(w, "while") || !strcmp(w, "for"); }
static int closes(const char *w) { return !strcmp(w, "end") || !strcmp(w, "fi") || !strcmp(w, "done"); }

/* the end of the block starting at line `from`; *els gets its else */
static int block_end(Script *sc, int from, int *els)
{
    int i, lvl = 0;
    char w[16];
    if (els) *els = -1;
    for (i = from + 1; i < sc->n; i++) {
        first_word(sc->lines[i], w, sizeof w);
        if (opens(w)) lvl++;
        else if (closes(w)) { if (!lvl--) return i; }
        else if (!strcmp(w, "else") && !lvl && els && *els < 0) *els = i;
    }
    return -1;
}

static int wild(const char *p, const char *s)
{
    for (; *p; p++, s++) {
        if (*p == '*') {
            for (p++; ; s++) { if (wild(p, s)) return 1; if (!*s) return 0; }
        }
        if (!*s || (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*s))) return 0;
    }
    return !*s;
}

static void add_item(Block *b, const char *s, int *cap)
{
    if (b->nitems == *cap) {
        char **v = realloc(b->items, (size_t)(*cap * 2 + 8) * sizeof *v);
        if (!v) return;
        b->items = v;
        *cap = *cap * 2 + 8;
    }
    b->items[b->nitems++] = strdup(s);
}

static void for_items(Script *sc, Block *b, const char *list)
{
    char ex[LINE_MAX], *w[64];
    int i, n, cap = 0;
    long lo, hi, k;
    expand(sc, list, ex, sizeof ex);
    n = words(ex, w, 64);
    b->items = 0;
    b->nitems = 0;
    for (i = 0; i < n; i++) {
        char *dots = strstr(w[i], "..");
        if (dots) {
            char a[24];
            snprintf(a, sizeof a, "%.*s", (int)(dots - w[i]), w[i]);
            if (is_number(a, &lo) && is_number(dots + 2, &hi) && labs(hi - lo) < 10000) {
                for (k = lo; lo <= hi ? k <= hi : k >= hi; k += lo <= hi ? 1 : -1) {
                    char num[16];
                    snprintf(num, sizeof num, "%ld", k);
                    add_item(b, num, &cap);
                }
                continue;
            }
        }
        if (strchr(w[i], '*') || strchr(w[i], '?')) {
            char dir[VFS_PATH], pre[VFS_PATH] = "";
            const char *pat = w[i], *sl = strrchr(w[i], '/');
            void *d;
            vdirent e;
            int found = 0;
            if (sl) { snprintf(pre, sizeof pre, "%.*s", (int)(sl - w[i] + 1), w[i]); pat = sl + 1; }
            if (vfs_resolve(pre[0] ? pre : ".", dir) && (d = vfs_opendir(dir))) {
                while (vfs_readdir(d, &e) == 1) {
                    char full[VFS_PATH];
                    if (!wild(pat, e.name)) continue;
                    snprintf(full, sizeof full, "%s%s", pre, e.name);
                    add_item(b, full, &cap);
                    found = 1;
                }
                vfs_closedir(d);
            }
            if (found) continue;
        }
        add_item(b, w[i], &cap);
    }
}

static void free_block(Block *b)
{
    int i;
    for (i = 0; i < b->nitems; i++) free(b->items[i]);
    free(b->items);
    b->items = 0;
    b->nitems = 0;
}

static void serr(Script *sc, int line, const char *msg)
{
    con_set_fg(9);
    con_printf("%s:%d: %s\n", vfs_basename(sc->path), line + 1, msg);
    con_default_color();
}

static int run(Script *sc)
{
    int pc = 0, rc = 0, i;
    char w[16], ex[LINE_MAX];
    const char *rest;
    while (pc < sc->n) {
        const char *line = sc->lines[pc];
        Block *top = sc->nblk ? &sc->blk[sc->nblk - 1] : 0;
        if (con_poll_break()) { con_puts("^C (script stopped)\n"); rc = 130; break; }
        rest = first_word(line, w, sizeof w);
        if (!w[0] || w[0] == '#') { pc++; continue; }
        if (!strcmp(w, "if") || !strcmp(w, "while")) {
            int els, end = block_end(sc, pc, &els), c;
            if (end < 0) { serr(sc, pc, "no 'end' for this"); return 2; }
            if (!strcmp(w, "while")) els = -1;
            c = cond(sc, rest);
            if (c || els >= 0) {
                if (sc->nblk == 16) { serr(sc, pc, "blocks nested too deeply"); return 2; }
                sc->blk[sc->nblk].type = w[0] == 'i' ? B_IF : B_WHILE;
                sc->blk[sc->nblk].start = pc;
                sc->blk[sc->nblk].end = end;
                sc->blk[sc->nblk].items = 0;
                sc->blk[sc->nblk].nitems = 0;
                sc->nblk++;
                pc = c ? pc + 1 : els + 1;
            } else pc = end + 1;
            continue;
        }
        if (!strcmp(w, "else")) {                   /* end of the true branch */
            if (!top || top->type != B_IF) { serr(sc, pc, "'else' without 'if'"); return 2; }
            pc = top->end + 1;
            sc->nblk--;
            continue;
        }
        if (closes(w) || !strcmp(w, "continue")) {
            if (!strcmp(w, "continue")) {
                while (sc->nblk && sc->blk[sc->nblk - 1].type == B_IF) sc->nblk--;
                top = sc->nblk ? &sc->blk[sc->nblk - 1] : 0;
                if (!top) { serr(sc, pc, "'continue' outside a loop"); return 2; }
            }
            if (!top) { serr(sc, pc, "'end' without 'if', 'while' or 'for'"); return 2; }
            if (top->type == B_IF) { sc->nblk--; pc++; continue; }
            if (top->type == B_WHILE) { pc = top->start; sc->nblk--; continue; }
            if (++top->item < top->nitems) {
                var_set(sc, top->var, top->items[top->item]);
                pc = top->start + 1;
            } else {
                pc = top->end + 1;
                free_block(top);
                sc->nblk--;
            }
            continue;
        }
        if (!strcmp(w, "break")) {
            while (sc->nblk && sc->blk[sc->nblk - 1].type == B_IF) sc->nblk--;
            if (!sc->nblk) { serr(sc, pc, "'break' outside a loop"); return 2; }
            top = &sc->blk[--sc->nblk];
            pc = top->end + 1;
            free_block(top);
            continue;
        }
        if (!strcmp(w, "for")) {
            char v[16];
            const char *list = first_word(rest, v, sizeof v), *in;
            Block *b;
            int end = block_end(sc, pc, 0);
            char inw[8];
            if (end < 0) { serr(sc, pc, "no 'end' for this"); return 2; }
            in = first_word(list, inw, sizeof inw);
            if (!valid_name(v, (int)strlen(v)) || strcmp(inw, "in")) { serr(sc, pc, "use: for NAME in WORDS..."); return 2; }
            if (sc->nblk == 16) { serr(sc, pc, "blocks nested too deeply"); return 2; }
            b = &sc->blk[sc->nblk];
            b->type = B_FOR;
            b->start = pc;
            b->end = end;
            b->item = 0;
            snprintf(b->var, sizeof b->var, "%s", v);
            for_items(sc, b, in);
            if (!b->nitems) { free_block(b); pc = end + 1; continue; }
            sc->nblk++;
            var_set(sc, v, b->items[0]);
            pc++;
            continue;
        }
        pc++;
        if (!strcmp(w, "exit")) {
            expand(sc, rest, ex, sizeof ex);
            rc = ex[0] ? atoi(ex) : shell_last_rc;
            break;
        }
        if (!strcmp(w, "shift")) {
            for (i = 1; i < sc->nargs; i++) strcpy(sc->args[i], sc->args[i + 1]);
            if (sc->nargs) sc->nargs--;
            continue;
        }
        if (!strcmp(w, "let")) {
            char name[16];
            const char *eq;
            long v;
            int k = 0;
            while (rest[k] && rest[k] != '=' && rest[k] != ' ' && k < 15) { name[k] = rest[k]; k++; }
            name[k] = 0;
            eq = strchr(rest, '=');
            if (!valid_name(name, k) || !eq) { serr(sc, pc - 1, "use: let NAME = EXPRESSION"); return 2; }
            expand(sc, eq + 1, ex, sizeof ex);
            ep = ex;
            eerr = 0;
            v = e_sum();
            e_skip();
            if (eerr || *ep) { serr(sc, pc - 1, eerr == 2 ? "division by zero" : "bad expression"); return 2; }
            snprintf(ex, sizeof ex, "%ld", v);
            var_set(sc, name, ex);
            continue;
        }
        if (!strcmp(w, "read")) {
            char name[16], buf[128];
            const char *prompt = first_word(rest, name, sizeof name);
            if (!valid_name(name, (int)strlen(name))) { serr(sc, pc - 1, "use: read NAME [PROMPT]"); return 2; }
            expand(sc, prompt, ex, sizeof ex);
            if (ex[0] && !con_in_redirected()) con_printf("%s ", ex);
            if (le_readline(buf, sizeof buf, "", 0) < 0) { buf[0] = 0; shell_last_rc = 1; }
            else shell_last_rc = 0;
            var_set(sc, name, buf);
            continue;
        }
        /* NAME=value */
        {
            const char *eq = strchr(line, '=');
            const char *s = line;
            while (*s == ' ') s++;
            if (eq && valid_name(s, (int)(eq - s))) {
                char name[16];
                snprintf(name, sizeof name, "%.*s", (int)(eq - s), s);
                expand(sc, eq + 1, ex, sizeof ex);
                {   /* strip one pair of quotes */
                    int l = (int)strlen(ex);
                    if (l >= 2 && ex[0] == '"' && ex[l - 1] == '"') { ex[l - 1] = 0; var_set(sc, name, ex + 1); }
                    else var_set(sc, name, ex);
                }
                continue;
            }
        }
        expand(sc, line, ex, sizeof ex);
        shell_last_rc = script_exec_line(ex);
        con_flush();
    }
    while (sc->nblk) free_block(&sc->blk[--sc->nblk]);
    return rc;
}

int script_run(const char *path, int argc, char **argv)
{
    Script *sc;
    char *txt, *p;
    int len, i, rc, cap = 64;
    if (depth >= MAX_DEPTH) { con_printf("sh: scripts nested too deeply (%s)\n", path); return 2; }
    if (!(txt = vfs_load(path, &len, 0))) { con_printf("sh: cannot read %s: %s\n", path, vfs_error()); return 2; }
    if (!(sc = calloc(1, sizeof *sc)) || !(sc->lines = malloc((size_t)cap * sizeof *sc->lines))) {
        free(sc);
        free(txt);
        con_puts("sh: out of memory\n");
        return 2;
    }
    snprintf(sc->path, sizeof sc->path, "%s", path);
    for (p = txt; *p; ) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        if (nl > p && nl[-1] == '\r') nl[-1] = 0;
        if (sc->n == cap) {
            char **v = realloc(sc->lines, (size_t)cap * 2 * sizeof *v);
            if (!v) break;
            sc->lines = v;
            cap *= 2;
        }
        sc->lines[sc->n++] = p;
        if (!nl) break;
        p = nl + 1;
    }
    for (i = 1; i < argc && i < 10; i++) snprintf(sc->args[i], sizeof sc->args[i], "%s", argv[i]);
    sc->nargs = argc > 10 ? 9 : argc - 1;
    depth++;
    rc = run(sc);
    depth--;
    free(sc->lines);
    free(sc);
    free(txt);
    return rc;
}

/* sh FILE [ARGS] */
int c_sh(int argc, char **argv)
{
    char p[VFS_PATH];
    if (argc < 2) {
        con_puts("usage: sh SCRIPT [ARGS...]   (or just type its name)\n"
                 "  if/else/end, while, for X in ..., let, read, $1 $? $(cmd)\n"
                 "  commands: CMD | CMD,  CMD > FILE,  CMD >> FILE,  CMD < FILE\n");
        return 2;
    }
    if (!vfs_resolve(argv[1], p) || !vfs_stat(p, 0, 0)) {
        char q[VFS_PATH];
        snprintf(q, sizeof q, "%s.sh", argv[1]);
        if (!vfs_resolve(q, p) || !vfs_stat(p, 0, 0)) { con_printf("sh: no such script: %s\n", argv[1]); return 2; }
    }
    return script_run(p, argc - 1, argv + 1);
}

/* the shell's fallback: NAME or NAME.sh here or in a script_path folder */
int script_find(const char *name, char *out)
{
    char q[VFS_PATH];
    int isdir = 0;
    size_t l = strlen(name);
    if (!vfs_mounted()) return 0;
    if (l > 3 && !strcasecmp(name + l - 3, ".sh")) snprintf(q, sizeof q, "%s", name);
    else snprintf(q, sizeof q, "%s.sh", name);
    if (vfs_resolve(q, out) && vfs_stat(out, &isdir, 0) && !isdir) return 1;
    if (strchr(q, '/')) return 0;
    {
        /* then each folder in script_path (set script_path /bin:/scripts) */
        char list[sizeof g_conf.script_path], *d;
        snprintf(list, sizeof list, "%s", g_conf.script_path[0] ? g_conf.script_path : "/bin");
        for (d = strtok(list, ":; "); d; d = strtok(0, ":; ")) {
            char dir[VFS_PATH];
            if (!vfs_resolve(d, dir)) continue;
            snprintf(out, VFS_PATH, "%.80s%s%.60s", dir, dir[strlen(dir) - 1] == '/' ? "" : "/", q);
            if (vfs_stat(out, &isdir, 0) && !isdir) return 1;
        }
    }
    return 0;
}

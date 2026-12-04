/* repl.c - `c`: a C prompt. Type a line of C and it runs at once.
 *
 *   c> int x = 6 * 7;          a variable (it keeps its value)
 *   c> x / 2                   an expression: its value is shown
 *   c> for (int i = 0; i < 3; i++) printf("%d ", i);
 *   c> int sq(int n) { return n * n; }      a function, kept
 *   c> sq(x)
 *   c> #include <ui.h>          kept for every line after it
 *
 * Each line is compiled into a small program with everything kept so far
 * (includes, functions, global variables) and run. Numbers, arrays and
 * structs keep their values from line to line; pointers do not (a char *
 * would point into the last program). Lines with an open { continue on
 * the next line. Commands: .list .save FILE .clear .help .quit (or exit).
 */
#include "repl.h"
#include "cc.h"
#include "vm.h"
#include "shell.h"
#include "console.h"
#include "lineedit.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define REPL_SRC "/files/.c-prompt.c"
#define REPL_CBC "/files/.c-prompt.cbc"
#define DEFS_MAX 16384

static char *defs;              /* the kept part: includes, globals, functions */
static int ndefs;
static char errbuf[400];
static int nerr;

static int cap_hook(const char *s, int n)
{
    if (nerr + n < (int)sizeof errbuf - 1) { memcpy(errbuf + nerr, s, (size_t)n); nerr += n; errbuf[nerr] = 0; }
    return n;
}

static int add_def(const char *s)
{
    int n = (int)strlen(s);
    if (ndefs + n + 2 > DEFS_MAX) { con_puts("c: too much kept (.clear starts again)\n"); return 0; }
    memcpy(defs + ndefs, s, (size_t)n);
    ndefs += n;
    defs[ndefs++] = '\n';
    defs[ndefs] = 0;
    return 1;
}

/* writes the program: the kept part plus main running body; extra goes before main */
static int write_prog(const char *extra, const char *body)
{
    static const char head[] = "#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <math.h>\n#include <picocalc.h>\n";
    int cap = (int)sizeof head + ndefs + (int)strlen(body) + (extra ? (int)strlen(extra) : 0) + 64, n, ok;
    char *p = (char *)malloc((size_t)cap);
    if (!p) { con_puts("c: out of memory\n"); return 0; }
    n = snprintf(p, (size_t)cap, "%s%s\n%s\nint main(void)\n{\n%s\nreturn 0;\n}\n", head, defs, extra ? extra : "", body);
    vfs_mkdir("/files");
    ok = vfs_save(REPL_SRC, p, n);
    free(p);
    if (!ok) con_puts("c: cannot write " REPL_SRC "\n");
    return ok;
}

/* compiles quietly; 1 if it worked (the errors are in errbuf) */
static int compile(void)
{
    char *av[6] = {"cc", REPL_SRC, "-o", REPL_CBC, "-g", 0};
    int rc;
    nerr = 0;
    errbuf[0] = 0;
    cc_out_hook = cap_hook;
    rc = cc_compile(5, av);
    cc_out_hook = 0;
    return rc == 0;
}

/* the compiler's first error without the generated file's name and line */
static void show_error(void)
{
    char *e = strstr(errbuf, "error:"), *nl;
    if (!e) e = errbuf;
    nl = strchr(e, '\n');
    if (nl) *nl = 0;
    con_set_fg(9);
    con_printf("%s\n", e);
    con_default_color();
}

static int run(void)
{
    char *av[2] = {"c", 0};
    int rc;
    clock_run();
    vm_repl = 1;
    rc = vm_run_file(REPL_CBC, 1, av);
    vm_repl = 0;
    clock_idle();
    con_default_color();
    if (con_x()) con_putc('\n');
    return rc;
}

static int starts_word(const char *s, const char *w)
{
    size_t n = strlen(w);
    return !strncmp(s, w, n) && !(isalnum((unsigned char)s[n]) || s[n] == '_');
}

static int is_type_start(const char *s)
{
    static const char *t[] = {"int", "char", "short", "long", "float", "double", "unsigned", "signed",
                              "const", "static", "void", "struct", "union", "enum", "uint8_t", "uint16_t",
                              "uint32_t", "int8_t", "int16_t", "int32_t", "size_t", "FILE", 0};
    int i;
    for (i = 0; t[i]; i++) if (starts_word(s, t[i])) return 1;
    return 0;
}

/* the first c of s outside strings, ( ), [ ] and { } (depth 0) */
static const char *top_char(const char *s, char c)
{
    int d = 0, q = 0;
    for (; *s; s++) {
        if (q) { if (*s == '\\' && s[1]) s++; else if (*s == q) q = 0; continue; }
        if (*s == '"' || *s == '\'') { q = *s; continue; }
        if (*s == c && d == 0) return s;
        if (*s == '(' || *s == '[' || *s == '{') d++;
        else if ((*s == ')' || *s == ']' || *s == '}') && d) d--;
    }
    return 0;
}

/* `T a = 1, b[4], *c = x;` -> kept `T a, b[4], *c;` and run `a = 1; c = x;`.
 * An initialiser in { } stays in the kept part. 0: not a plain declaration */
static int split_decl(const char *line, char *keep, char *body, int cap)
{
    const char *s = line, *e;
    char type[80], one[300];
    int kn, bn = 0, tl;
    /* the type: the words before the first declarator */
    e = s;
    for (;;) {
        const char *w = e;
        while (*w == ' ') w++;
        if (!(isalpha((unsigned char)*w) || *w == '_')) break;
        { const char *x = w; while (isalnum((unsigned char)*x) || *x == '_') x++;
          const char *y = x; while (*y == ' ') y++;
          if (!(isalpha((unsigned char)*y) || *y == '_' || *y == '*')) break;   /* w is the name */
          if (*y == '*' && !is_type_start(w) && w != s) break;
          e = x; }
    }
    tl = (int)(e - s);
    if (tl <= 0 || tl >= (int)sizeof type) return 0;
    memcpy(type, s, (size_t)tl);
    type[tl] = 0;
    snprintf(keep, (size_t)cap, "%s", type);
    kn = (int)strlen(keep);
    body[0] = 0;
    s = e;
    while (*s && *s != ';') {
        const char *end = top_char(s, ','), *semi = top_char(s, ';'), *eq;
        int n;
        if (!end || (semi && semi < end)) end = semi ? semi : s + strlen(s);
        n = (int)(end - s);
        if (n >= (int)sizeof one) return 0;
        memcpy(one, s, (size_t)n);
        one[n] = 0;
        eq = top_char(one, '=');
        if (eq && eq[1] != '=') {
            const char *v = eq + 1;
            while (*v == ' ') v++;
            if (*v == '{' || strchr(one, '[')) {
                kn += snprintf(keep + kn, (size_t)(cap - kn), "%s%s", kn > tl ? "," : "", one);
            } else {
                char name[80], *p;
                int nl2 = (int)(eq - one);
                if (nl2 >= (int)sizeof name) return 0;
                while (nl2 && one[nl2 - 1] == ' ') nl2--;
                memcpy(name, one, (size_t)nl2);
                name[nl2] = 0;
                kn += snprintf(keep + kn, (size_t)(cap - kn), "%s%s", kn > tl ? "," : "", name);
                for (p = name; *p == ' ' || *p == '*'; p++) ;
                bn += snprintf(body + bn, (size_t)(cap - bn), "%s = %s;\n", p, v);
            }
        } else kn += snprintf(keep + kn, (size_t)(cap - kn), "%s%s", kn > tl ? "," : "", one);
        if (kn >= cap || bn >= cap) return 0;
        s = end;
        if (*s == ',') s++;
    }
    if (kn + 2 < cap) { keep[kn++] = ';'; keep[kn] = 0; }
    return 1;
}

static void do_line(char *line)
{
    char *s = line, keep[600], body[600];
    int n;
    while (*s == ' ' || *s == '\t') s++;
    n = (int)strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    if (!n) return;

    /* kept as it is: # lines, types, functions, prototypes */
    if (*s == '#' || starts_word(s, "typedef")
        || ((starts_word(s, "struct") || starts_word(s, "union") || starts_word(s, "enum")) && s[n - 1] == ';' && top_char(s, '{') && !top_char(s, '='))
        || (is_type_start(s) && top_char(s, '(') && (s[n - 1] == '}' || (s[n - 1] == ';' && !top_char(s, '='))) && (!top_char(s, '=') || top_char(s, '(') < top_char(s, '=')))) {
        int keep_n = ndefs;
        if (!add_def(s)) return;
        if (!write_prog(0, "") || compile()) return;
        show_error();
        ndefs = keep_n;         /* it did not compile: forget it */
        defs[ndefs] = 0;
        return;
    }

    /* a declaration: kept as a global; the initialisers run now */
    if (is_type_start(s) && s[n - 1] == ';') {
        int keep_n = ndefs;
        if (!split_decl(s, keep, body, sizeof keep)) { con_puts("c: cannot read that declaration\n"); return; }
        if (!add_def(keep)) return;
        if (!write_prog(0, body) || !compile()) { show_error(); ndefs = keep_n; defs[ndefs] = 0; return; }
        run();
        return;
    }

    /* a statement */
    if (s[n - 1] == ';' || s[n - 1] == '}') {
        if (!write_prog(0, s) || !compile()) { show_error(); return; }
        run();
        return;
    }

    /* an expression: its value, as a number or a string */
    {
        static const char *quiet[] = {"printf", "puts", "putchar", "cls", "gotoxy", "beep", "delay", "free",
                                      "srand", "setcolor", "textcolor", "refresh", 0};
        char b[700];
        int i;
        for (i = 0; quiet[i]; i++)
            if (starts_word(s, quiet[i])) {
                snprintf(b, sizeof b, "%s;", s);
                if (!write_prog(0, b) || !compile()) { show_error(); return; }
                run();
                return;
            }
        snprintf(b, sizeof b, "double __v = (double)(%s);\n"
                              "if (__v == (long long)__v && __v < 1e15 && __v > -1e15) printf(\"%%lld\\n\", (long long)__v);\n"
                              "else printf(\"%%.10g\\n\", __v);", s);
        if (write_prog(0, b) && compile()) { run(); return; }
        snprintf(b, sizeof b, "char *__s = (%s);\nif (__s) printf(\"\\\"%%s\\\"\\n\", __s); else printf(\"NULL\\n\");", s);
        if (write_prog(0, b) && compile()) { run(); return; }
        snprintf(b, sizeof b, "%s;", s);         /* a void call */
        if (write_prog(0, b) && compile()) { run(); return; }
        show_error();
    }
}

static int depth_of(const char *s)
{
    int d = 0, q = 0;
    for (; *s; s++) {
        if (q) { if (*s == '\\' && s[1]) s++; else if (*s == q) q = 0; continue; }
        if (*s == '"' || *s == '\'') q = *s;
        else if (*s == '{' || *s == '(') d++;
        else if (*s == '}' || *s == ')') d--;
    }
    return d;
}

int c_repl(int argc, char **argv)
{
    char line[160], *buf;
    static LeHistory hist;
    int n;
    (void)argc; (void)argv;
    if (!hist.max) hist.max = 50;
    if (!defs && !(defs = (char *)malloc(DEFS_MAX))) { con_puts("c: out of memory\n"); return 1; }
    buf = (char *)malloc(4096);
    if (!buf) return 1;
    if (!ndefs) defs[0] = 0;
    con_puts("C prompt: type C and it runs. .help for more, .quit to leave\n");
    for (;;) {
        buf[0] = 0;
        n = 0;
        do {
            line[0] = 0;
            con_set_fg(10);
            if (le_readline(line, sizeof line, n ? "...> " : "c> ", &hist) < 0) { con_default_color(); free(buf); return 0; }
            con_default_color();
            if (line[0]) le_history_add(&hist, line);
            if ((int)strlen(buf) + (int)strlen(line) + 2 >= 4096) break;
            if (n) strcat(buf, "\n");
            strcat(buf, line);
            n++;
        } while (depth_of(buf) > 0);
        if (!strcmp(buf, ".quit") || !strcmp(buf, ".q") || !strcmp(buf, "exit") || !strcmp(buf, "quit")) break;
        if (!strcmp(buf, ".help")) {
            con_puts("int x = 5;    a variable (kept)     x * 2   shows the value\n"
                     "int f(int a) { return a + 1; }       a function (kept)\n"
                     "#include <x.h>   kept     statements;   run once\n"
                     ".list  what is kept   .save FILE  as a .c file   .clear  forget all\n");
            continue;
        }
        if (!strcmp(buf, ".list")) { con_puts(ndefs ? defs : "(nothing kept yet)\n"); continue; }
        if (!strcmp(buf, ".clear")) { ndefs = 0; defs[0] = 0; vm_repl_forget(); con_puts("forgotten\n"); continue; }
        if (!strncmp(buf, ".save", 5)) {
            char *f = buf + 5;
            while (*f == ' ') f++;
            if (!*f) { con_puts("usage: .save FILE.c\n"); continue; }
            if (write_prog(0, "") && vfs_copy(REPL_SRC, f)) con_printf("saved %s\n", f);
            else con_printf("c: cannot write %s\n", f);
            continue;
        }
        do_line(buf);
    }
    free(buf);
    return 0;
}

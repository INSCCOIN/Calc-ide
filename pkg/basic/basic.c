// basic.c - a classic line-numbered BASIC.
//   basic              the BASIC prompt (BYE leaves)
//   basic FILE.bas     run a program
// At the prompt: a numbered line stores it (a number alone deletes it),
// anything else runs at once. RUN, LIST [a-b], NEW, LOAD "f", SAVE "f".
// The break key (settings) stops a running program.
// Statements: PRINT (? ; ,)  INPUT ["prompt";] V  LET  IF c THEN s|n [ELSE s|n]
//   GOTO n  GOSUB n  RETURN  FOR V=a TO b [STEP c] / NEXT [V]  DIM A(n)
//   END  STOP  REM (')  CLS  RANDOMIZE  several statements with :
// Functions: ABS INT SQR SIN COS TAN ATN EXP LOG RND SGN LEN VAL ASC
//   STR$ CHR$ LEFT$ RIGHT$ MID$ INKEY$; operators + - * / ^ MOD
//   = <> < > <= >= AND OR NOT; strings join with +.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <picocalc.h>

#define MAXL 600
#define POOL 30000
#define SLEN 128
#define NV 120

int lnum[MAXL], loff[MAXL], nl, used;
char pool[POOL];

char vname[NV][4], sval[NV][SLEN];
double nval[NV];
int nvars;
double *arr[NV];
int asize[NV];

char *p;                // where the interpreter is reading
int cur;                // the line running (-1: the prompt line)
int running, err, stopped, jumped, open_line;
char errmsg[80];

int fstack_var[16], fstack_line[16];
char *fstack_p[16];
double fstack_to[16], fstack_step[16];
int nfor;
int gstack_line[32];
char *gstack_p[32];
int ngos;

void fail(char *m)
{
    if (err) return;
    err = 1;
    if (cur >= 0) snprintf(errmsg, sizeof errmsg, "%s in line %d", m, lnum[cur]);
    else snprintf(errmsg, sizeof errmsg, "%s", m);
}

// ---- the program text ----
int find(int n)        // index of line n, or -(where it would go)-1
{
    int i;
    for (i = 0; i < nl; i++) {
        if (lnum[i] == n) return i;
        if (lnum[i] > n) return -i - 1;
    }
    return -nl - 1;
}

void compact(void)     // drops text no line uses
{
    char *np = malloc(POOL);
    int i, u = 0, l;
    if (!np) return;
    for (i = 0; i < nl; i++) {
        l = strlen(pool + loff[i]) + 1;
        memcpy(np + u, pool + loff[i], l);
        loff[i] = u;
        u += l;
    }
    memcpy(pool, np, u);
    used = u;
    free(np);
}

// upper case outside strings and REMs
void upper(char *s)
{
    int q = 0;
    for (; *s; s++) {
        if (*s == '"') q = !q;
        if (!q && (!strncmp(s, "rem", 3) || !strncmp(s, "REM", 3) || *s == '\'')) {
            if (*s != '\'') { s[0] = 'R'; s[1] = 'E'; s[2] = 'M'; }
            return;
        }
        if (!q && *s >= 'a' && *s <= 'z') *s -= 32;
    }
}

int store(int n, char *text)
{
    int i = find(n), l = strlen(text) + 1, k;
    if (i >= 0) {                   // replace or delete
        for (k = i; k < nl - 1; k++) { lnum[k] = lnum[k + 1]; loff[k] = loff[k + 1]; }
        nl--;
    } else i = -i - 1;
    if (!*text) return 1;
    if (used + l > POOL) compact();
    if (nl >= MAXL || used + l > POOL) { printf("?program too big\n"); return 0; }
    for (k = nl; k > i; k--) { lnum[k] = lnum[k - 1]; loff[k] = loff[k - 1]; }
    lnum[i] = n;
    loff[i] = used;
    strcpy(pool + used, text);
    used += l;
    nl++;
    return 1;
}

// ---- reading ----
void sp(void) { while (*p == ' ' || *p == '\t') p++; }

int kw(char *w)        // the keyword w is next: skip it
{
    int n = strlen(w);
    sp();
    if (strncmp(p, w, n)) return 0;
    if (w[n - 1] >= 'A' && w[n - 1] <= 'Z' && ((p[n] >= 'A' && p[n] <= 'Z') || p[n] == '$')
        && strcmp(w, "TO") && strcmp(w, "THEN") && strcmp(w, "STEP") && strcmp(w, "ELSE")) return 0;
    p += n;
    return 1;
}

int ch(int c) { sp(); if (*p == c) { p++; return 1; } return 0; }

int isletter(int c) { return c >= 'A' && c <= 'Z'; }
int isdig(int c) { return c >= '0' && c <= '9'; }

char *kwords[] = {"PRINT", "INPUT", "LET", "IF", "THEN", "ELSE", "GOTO", "GOSUB", "RETURN", "FOR", "TO",
                  "STEP", "NEXT", "DIM", "END", "STOP", "REM", "CLS", "AND", "OR", "NOT", "MOD", "RANDOMIZE", 0};

// a variable name at p (A, AB, A1, A$); 0 if there is none
int varname(char *out)
{
    int n = 0, k;
    sp();
    if (!isletter(*p)) return 0;
    for (k = 0; kwords[k]; k++) {        // FORI=1TO9 style: a name never starts a keyword
        int l = strlen(kwords[k]);
        if (!strncmp(p, kwords[k], l)) return 0;
    }
    out[n++] = *p++;
    if (isletter(*p) || isdig(*p)) {
        int is_kw = 0;
        for (k = 0; kwords[k]; k++) if (!strncmp(p, kwords[k], strlen(kwords[k]))) is_kw = 1;
        if (!is_kw) out[n++] = *p++;
    }
    while ((isletter(*p) || isdig(*p)) && !(*p == 'T' && p[1] == 'O') && !(*p == 'T' && p[1] == 'H')) p++;  // longer names: the first two count
    if (*p == '$') out[n++] = *p++;
    out[n] = 0;
    return 1;
}

int var(char *name)
{
    int i;
    for (i = 0; i < nvars; i++) if (!strcmp(vname[i], name)) return i;
    if (nvars >= NV) { fail("?too many variables"); return 0; }
    strcpy(vname[nvars], name);
    nval[nvars] = 0;
    sval[nvars][0] = 0;
    arr[nvars] = 0;
    return nvars++;
}

int strname(char *n) { return n[strlen(n) - 1] == '$'; }

// ---- expressions ----
double expr(void);
void sexpr(char *out);

// does a string expression start here?
int isstr(void)
{
    char *s = p, n[4];
    int r;
    sp();
    if (*p == '"') return 1;
    if (!strncmp(p, "STR$", 4) || !strncmp(p, "CHR$", 4) || !strncmp(p, "LEFT$", 5) || !strncmp(p, "RIGHT$", 6)
        || !strncmp(p, "MID$", 4) || !strncmp(p, "INKEY$", 6)) return 1;
    r = varname(n) && strname(n);
    p = s;
    return r;
}

double func1(void) { double v; if (!ch('(')) fail("?( expected"); v = expr(); if (!ch(')')) fail("?) expected"); return v; }

int rnd_seed = 12345;

double primary(void)
{
    char n[4], s[SLEN];
    double v;
    int i;
    sp();
    if (err) return 0;
    if (isdig(*p) || *p == '.') { char *e; v = strtod(p, &e); p = e; return v; }
    if (ch('(')) { v = expr(); if (!ch(')')) fail("?) expected"); return v; }
    if (kw("ABS")) return fabs(func1());
    if (kw("INT")) return floor(func1());
    if (kw("SQR")) { v = func1(); if (v < 0) fail("?negative SQR"); return sqrt(v); }
    if (kw("SIN")) return sin(func1());
    if (kw("COS")) return cos(func1());
    if (kw("TAN")) return tan(func1());
    if (kw("ATN")) return atan(func1());
    if (kw("EXP")) return exp(func1());
    if (kw("LOG")) { v = func1(); if (v <= 0) fail("?LOG of 0 or less"); return log(v); }
    if (kw("SGN")) { v = func1(); return v > 0 ? 1 : v < 0 ? -1 : 0; }
    if (kw("RND")) {
        v = func1();
        rnd_seed = rnd_seed * 1103515245 + 12345;
        v = ((rnd_seed >> 8) & 0xFFFFFF) / 16777216.0;
        return v;
    }
    if (kw("LEN")) { ch('('); sexpr(s); ch(')'); return strlen(s); }
    if (kw("VAL")) { ch('('); sexpr(s); ch(')'); return atof(s); }
    if (kw("ASC")) { ch('('); sexpr(s); ch(')'); return (unsigned char)s[0]; }
    if (varname(n)) {
        if (strname(n)) { fail("?type mismatch"); return 0; }
        i = var(n);
        if (ch('(')) {
            int k = (int)expr();
            ch(')');
            if (!arr[i]) { fail("?DIM it first"); return 0; }
            if (k < 0 || k > asize[i]) { fail("?index out of range"); return 0; }
            return arr[i][k];
        }
        return nval[i];
    }
    fail("?syntax error");
    return 0;
}

double power(void)
{
    double v = primary();
    while (ch('^')) v = pow(v, primary());
    return v;
}

double unary(void)
{
    if (ch('-')) return -unary();
    if (ch('+')) return unary();
    return power();
}

double term(void)
{
    double v = unary(), r;
    for (;;) {
        if (ch('*')) v *= unary();
        else if (ch('/')) { r = unary(); if (r == 0) { fail("?division by zero"); return 0; } v /= r; }
        else if (kw("MOD")) { r = unary(); if (r == 0) { fail("?division by zero"); return 0; } v = fmod(v, r); }
        else return v;
    }
}

double sum(void)
{
    double v = term();
    for (;;) {
        if (ch('+')) v += term();
        else if (ch('-')) v -= term();
        else return v;
    }
}

// a comparison operator: 1 = 2 <> 3 < 4 > 5 <= 6 >=
int relop(void)
{
    sp();
    if (p[0] == '<' && p[1] == '>') { p += 2; return 2; }
    if (p[0] == '<' && p[1] == '=') { p += 2; return 5; }
    if (p[0] == '>' && p[1] == '=') { p += 2; return 6; }
    if (*p == '=') { p++; return 1; }
    if (*p == '<') { p++; return 3; }
    if (*p == '>') { p++; return 4; }
    return 0;
}

int test(int op, double c)
{
    if (op == 1) return c == 0;
    if (op == 2) return c != 0;
    if (op == 3) return c < 0;
    if (op == 4) return c > 0;
    if (op == 5) return c <= 0;
    return c >= 0;
}

double compare(void)
{
    double a, b;
    int op;
    if (isstr()) {
        char x[SLEN], y[SLEN];
        sexpr(x);
        op = relop();
        if (!op) { fail("?type mismatch"); return 0; }
        sexpr(y);
        return test(op, strcmp(x, y)) ? -1 : 0;
    }
    a = sum();
    while ((op = relop())) {
        b = sum();
        a = test(op, a - b) ? -1 : 0;
    }
    return a;
}

double notx(void) { if (kw("NOT")) return notx() ? 0 : -1; return compare(); }

double andx(void)
{
    double v = notx();
    while (kw("AND")) { double w = notx(); v = (v != 0 && w != 0) ? -1 : 0; }
    return v;
}

double expr(void)
{
    double v = andx();
    while (kw("OR")) { double w = andx(); v = (v != 0 || w != 0) ? -1 : 0; }
    return v;
}

void numstr(double v, char *out)
{
    if (v == floor(v) && fabs(v) < 1e15) sprintf(out, "%.0f", v);
    else sprintf(out, "%.9g", v);
}

void satom(char *out)
{
    char n[4], a[SLEN];
    int k, l;
    sp();
    out[0] = 0;
    if (err) return;
    if (*p == '"') {
        int i = 0;
        p++;
        while (*p && *p != '"') { if (i < SLEN - 1) out[i++] = *p; p++; }
        out[i] = 0;
        if (*p == '"') p++;
        return;
    }
    if (kw("STR$")) { numstr(func1(), out); return; }
    if (kw("CHR$")) { out[0] = (int)func1(); out[1] = 0; return; }
    if (kw("INKEY$")) { k = inkey(); if (k > 0 && k < 256) { out[0] = k; out[1] = 0; } return; }
    if ((k = kw("LEFT$")) || kw("RIGHT$")) {
        int left = k;
        ch('('); sexpr(a); ch(',');
        k = (int)expr(); ch(')');
        l = strlen(a);
        if (k < 0) k = 0;
        if (k > l) k = l;
        if (left) { strncpy(out, a, k); out[k] = 0; } else strcpy(out, a + l - k);
        return;
    }
    if (kw("MID$")) {
        int st, n2 = SLEN;
        ch('('); sexpr(a); ch(',');
        st = (int)expr();
        if (ch(',')) n2 = (int)expr();
        ch(')');
        l = strlen(a);
        if (st < 1) st = 1;
        if (st > l) { out[0] = 0; return; }
        if (n2 < 0) n2 = 0;
        strncpy(out, a + st - 1, n2);
        out[n2 < l - st + 1 ? n2 : l - st + 1] = 0;
        return;
    }
    if (varname(n) && strname(n)) { strcpy(out, sval[var(n)]); return; }
    fail("?type mismatch");
}

void sexpr(char *out)
{
    char t[SLEN];
    satom(out);
    while (ch('+')) {
        satom(t);
        if (strlen(out) + strlen(t) < SLEN) strcat(out, t);
        else fail("?string too long");
    }
}

// ---- statements ----
void gotoline(int n)
{
    int i = find(n);
    if (i < 0) { fail("?no such line"); return; }
    cur = i;
    p = pool + loff[i];
    running = 1;
    jumped = 1;
}

void st_print(void)
{
    char s[SLEN];
    int nl2 = 1, col = 0;
    for (;;) {
        sp();
        if (!*p || *p == ':' || !strncmp(p, "ELSE", 4)) break;
        nl2 = 1;
        if (ch(';')) { nl2 = 0; continue; }
        if (ch(',')) { printf("        " + (col % 8)); col += 8 - col % 8; nl2 = 0; continue; }
        if (isstr()) sexpr(s);
        else { double v = expr(); numstr(v, s); if (v >= 0) { char t[SLEN]; t[0] = ' '; strcpy(t + 1, s); strcpy(s, t); } }
        if (err) return;
        printf("%s", s);
        col += strlen(s);
    }
    if (nl2) printf("\n");
    open_line = !nl2;
}

void assign(char *n)
{
    int i = var(n), k = -1;
    if (ch('(')) { k = (int)expr(); ch(')'); }
    if (!ch('=')) { fail("?= expected"); return; }
    if (strname(n)) { char t[SLEN]; sexpr(t); strcpy(sval[i], t); return; }
    if (k >= 0 || arr[i]) {
        double v = expr();
        if (!arr[i]) { fail("?DIM it first"); return; }
        if (k < 0 || k > asize[i]) { fail("?index out of range"); return; }
        arr[i][k] = v;
        return;
    }
    nval[i] = expr();
}

void st_input(void)
{
    char n[4], line[SLEN];
    int i;
    sp();
    if (*p == '"') { char s[SLEN]; satom(s); printf("%s", s); if (ch(';')) printf("? "); else ch(','); }
    else printf("? ");
    do {
        if (!varname(n)) { fail("?variable expected"); return; }
        i = var(n);
        refresh();
        if (!gets(line)) { stopped = 1; return; }
        if (strname(n)) strncpy(sval[i], line, SLEN - 1);
        else nval[i] = atof(line);
    } while (ch(',') && printf("?? "));
}

void statement(void);

void branch(void)      // after THEN or ELSE: a line number or statements
{
    sp();
    if (isdig(*p)) gotoline(atoi(p));
    else statement();
}

void skip_to_else(void)
{
    int q = 0;
    for (; *p; p++) {
        if (*p == '"') q = !q;
        if (!q && !strncmp(p, "ELSE", 4)) { p += 4; branch(); return; }
    }
}

void st_for(void)
{
    char n[4];
    int i;
    if (!varname(n) || strname(n)) { fail("?FOR needs a number variable"); return; }
    i = var(n);
    if (!ch('=')) { fail("?= expected"); return; }
    nval[i] = expr();
    if (!kw("TO")) { fail("?TO expected"); return; }
    {
        double to = expr(), step = 1;
        int k;
        if (kw("STEP")) step = expr();
        for (k = 0; k < nfor; k++) if (fstack_var[k] == i) { nfor = k; break; }   // FOR again: restart it
        if (nfor >= 16) { fail("?too many FORs"); return; }
        fstack_var[nfor] = i; fstack_to[nfor] = to; fstack_step[nfor] = step;
        fstack_line[nfor] = cur; fstack_p[nfor] = p;
        nfor++;
    }
}

void st_next(void)
{
    char n[4];
    int k = nfor - 1, i;
    if (varname(n)) {
        i = var(n);
        while (k >= 0 && fstack_var[k] != i) k--;
    }
    if (k < 0) { fail("?NEXT without FOR"); return; }
    nfor = k + 1;
    i = fstack_var[k];
    nval[i] += fstack_step[k];
    if (fstack_step[k] >= 0 ? nval[i] <= fstack_to[k] : nval[i] >= fstack_to[k]) {
        cur = fstack_line[k];
        p = fstack_p[k];
    } else nfor = k;
}

void clear(void)
{
    int i;
    for (i = 0; i < nvars; i++) if (arr[i]) free(arr[i]);
    nvars = nfor = ngos = 0;
}

void statement(void)
{
    char n[4];
    sp();
    if (!*p || *p == ':' || err) return;
    if (kw("REM") || *p == '\'') { p += strlen(p); return; }
    if (kw("PRINT") || ch('?')) { st_print(); return; }
    if (kw("INPUT")) { st_input(); return; }
    if (kw("LET")) { if (varname(n)) assign(n); else fail("?variable expected"); return; }
    if (kw("IF")) {
        double c = expr();
        if (!kw("THEN") && !kw("GOTO")) { fail("?THEN expected"); return; }
        if (c != 0) branch(); else skip_to_else();
        return;
    }
    if (kw("ELSE")) { p += strlen(p); return; }       // the THEN part ran: skip the rest
    if (kw("GOTO")) { gotoline((int)expr()); return; }
    if (kw("GOSUB")) {
        int t = (int)expr();
        if (ngos >= 32) { fail("?too many GOSUBs"); return; }
        gstack_line[ngos] = cur; gstack_p[ngos] = p; ngos++;
        gotoline(t);
        return;
    }
    if (kw("RETURN")) {
        if (!ngos) { fail("?RETURN without GOSUB"); return; }
        ngos--;
        cur = gstack_line[ngos]; p = gstack_p[ngos];
        return;
    }
    if (kw("FOR")) { st_for(); return; }
    if (kw("NEXT")) { st_next(); return; }
    if (kw("DIM")) {
        do {
            int i, k;
            if (!varname(n) || strname(n) || !ch('(')) { fail("?DIM A(n)"); return; }
            i = var(n);
            k = (int)expr();
            ch(')');
            if (k < 0 || k > 5000) { fail("?bad size"); return; }
            if (arr[i]) free(arr[i]);
            arr[i] = malloc((k + 1) * sizeof(double));
            if (!arr[i]) { fail("?out of memory"); return; }
            memset(arr[i], 0, (k + 1) * sizeof(double));
            asize[i] = k;
        } while (ch(','));
        return;
    }
    if (kw("END")) { running = 0; cur = nl; return; }
    if (kw("STOP")) { if (cur >= 0) printf("stopped in line %d\n", lnum[cur]); running = 0; cur = nl; return; }
    if (kw("CLS")) { cls(); return; }
    if (kw("RANDOMIZE")) { rnd_seed = time(0) + (millis() & 0xFFFF); return; }
    if (varname(n)) { assign(n); return; }
    fail("?syntax error");
}

// runs from the current p to the end of the program
void exec(void)
{
    stopped = 0;
    for (;;) {
        jumped = 0;
        statement();
        if (err || stopped) break;
        if (jumped) continue;
        sp();
        if (*p == ':') { p++; continue; }
        if (*p && strncmp(p, "ELSE", 4)) { fail("?syntax error"); break; }
        if (!running) break;
        // the next line
        if (cur + 1 >= nl) break;
        cur++;
        p = pool + loff[cur];
    }
    running = 0;
}

void run_prog(int from)
{
    clear();
    err = 0;
    if (!nl) return;
    cur = 0;
    if (from) { cur = find(from); if (cur < 0) { printf("?no such line\n"); return; } }
    p = pool + loff[cur];
    running = 1;
    exec();
}

void list(char *a)
{
    int i, lo = 0, hi = 2000000000;
    char *d;
    while (*a == ' ') a++;
    if (*a) {
        lo = atoi(a);
        d = strchr(a, '-');
        if (d) hi = d[1] ? atoi(d + 1) : hi; else hi = lo;
    }
    for (i = 0; i < nl; i++)
        if (lnum[i] >= lo && lnum[i] <= hi) printf("%d %s\n", lnum[i], pool + loff[i]);
}

// a quoted or bare file name; adds .bas if there is no dot
void fname(char *a, char *out)
{
    int n = 0;
    while (*a == ' ' || *a == '"') a++;
    while (*a && *a != '"' && n < 90) out[n++] = *a++;
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    if (!strchr(out, '.')) strcat(out, ".bas");
}

int load(char *f)
{
    char line[300], *s;
    FILE *fp = fopen(f, "r");
    int n;
    if (!fp) { printf("?cannot read %s\n", f); return 0; }
    nl = used = 0;
    clear();
    while (fgets(line, sizeof line, fp)) {
        n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        s = line;
        while (*s == ' ') s++;
        if (!isdig(*s)) continue;
        n = atoi(s);
        while (isdig(*s)) s++;
        while (*s == ' ') s++;
        upper(s);
        if (!store(n, s)) break;
    }
    fclose(fp);
    return 1;
}

void save(char *f)
{
    FILE *fp = fopen(f, "w");
    int i;
    if (!fp) { printf("?cannot write %s\n", f); return; }
    for (i = 0; i < nl; i++) fprintf(fp, "%d %s\n", lnum[i], pool + loff[i]);
    fclose(fp);
    printf("saved %s (%d lines)\n", f, nl);
}

// a line typed at the prompt; 0 to leave
int command(char *line)
{
    char f[100], *s = line;
    while (*s == ' ') s++;
    if (!*s) return 1;
    if (isdig(*s)) {
        int n = atoi(s);
        while (isdig(*s)) s++;
        if (*s == ' ') s++;
        upper(s);
        store(n, s);
        return 1;
    }
    upper(s);
    if (!strcmp(s, "BYE") || !strcmp(s, "QUIT") || !strcmp(s, "EXIT")) return 0;
    if (!strncmp(s, "RUN", 3)) { run_prog(atoi(s + 3)); }
    else if (!strncmp(s, "LIST", 4)) list(s + 4);
    else if (!strcmp(s, "NEW")) { nl = used = 0; clear(); }
    else if (!strncmp(s, "LOAD", 4)) { fname(line + (s - line) + 4, f); if (load(f)) printf("loaded %s (%d lines)\n", f, nl); }
    else if (!strncmp(s, "SAVE", 4)) { fname(line + (s - line) + 4, f); save(f); }
    else if (!strcmp(s, "HELP")) {
        printf("RUN LIST [a-b] NEW LOAD \"f\" SAVE \"f\" BYE\n"
               "PRINT INPUT LET IF/THEN/ELSE GOTO GOSUB RETURN FOR/NEXT DIM END REM CLS\n"
               "a numbered line is stored; anything else runs now\n");
    } else {
        cur = -1;
        err = 0;
        p = s;
        running = 0;
        exec();
    }
    if (open_line) printf("\n");
    open_line = 0;
    if (err) printf("%s\n", errmsg);
    err = 0;
    return 1;
}

int main(int argc, char **argv)
{
    char line[300];
    if (argc > 1) {
        char f[100];
        fname(argv[1], f);
        if (!load(f)) return 1;
        run_prog(0);
        if (err) { printf("%s\n", errmsg); return 1; }
        return 0;
    }
    printf("CalcIDE BASIC - HELP for the commands, BYE to leave\n");
    for (;;) {
        printf("> ");
        refresh();
        if (!gets(line)) break;
        if (!command(line)) break;
    }
    return 0;
}

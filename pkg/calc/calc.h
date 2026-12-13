// calc.h - an expression evaluator with variables.      #include <calc.h>
// Installed to /include by the calc package (pkg install calc).
//
//   double v = ce_eval("2 * sin(pi / 6) + x ^ 2", &err);   err 0 if it worked
//   ce_set("x", 3);  ce_get("x")      variables (letters, digits and _)
//   ce_deg = 1;                       sin, cos, tan and their inverses in degrees
//   ce_error                          what went wrong, as text
//
// Numbers: 12, 1.5e3, 0x1F, 0b1010, 0o17. Operators, lowest first:
//   =  (x = 5 sets x)    |  ^^ (xor)  &    << >>    + -    * / %    unary - ~ !
//   ^  (power, right to left)    n!  (factorial)
// Functions: sin cos tan asin acos atan sinh cosh tanh sqrt cbrt exp ln log
//   log2 abs floor ceil round int frac sign min(a,b) max(a,b) atan2(y,x)
//   hypot(a,b) mod(a,b) nCr(n,r) nPr(n,r) gcd(a,b) lcm(a,b) rand()
// Constants: pi e phi.  ans is the last answer (calc sets it).
#ifndef CALC_H
#define CALC_H
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <math.h>

#define CE_VARS 40
char ce_names[CE_VARS][16];
double ce_vals[CE_VARS];
int ce_nvars, ce_deg;
char ce_error[48];
static char *ce__p;
static int ce__err;

static void ce__fail(char *m)
{
    if (!ce__err) snprintf(ce_error, sizeof ce_error, "%s", m);
    ce__err = 1;
}

int ce_find(char *name)
{
    int i;
    for (i = 0; i < ce_nvars; i++) if (!strcmp(ce_names[i], name)) return i;
    return -1;
}

void ce_set(char *name, double v)
{
    int i = ce_find(name);
    if (i < 0) {
        if (ce_nvars >= CE_VARS) { ce__fail("too many variables"); return; }
        i = ce_nvars++;
        snprintf(ce_names[i], 16, "%s", name);
    }
    ce_vals[i] = v;
}

double ce_get(char *name) { int i = ce_find(name); return i < 0 ? 0 : ce_vals[i]; }

static void ce__sp(void) { while (*ce__p == ' ' || *ce__p == '\t') ce__p++; }

static double ce__expr(void);

static double ce__fact(double n)
{
    double r = 1;
    int i;
    if (n < 0 || n != floor(n)) { ce__fail("n! needs a whole number"); return 0; }
    if (n > 170) return 1.0 / 0.0;
    for (i = 2; i <= (int)n; i++) r *= i;
    return r;
}

static double ce__gcd(double a, double b)
{
    long long x = (long long)fabs(a), y = (long long)fabs(b), t;
    while (y) { t = x % y; x = y; y = t; }
    return (double)x;
}

static double ce__ang(double a) { return ce_deg ? a * 3.14159265358979323846 / 180.0 : a; }
static double ce__deg(double a) { return ce_deg ? a * 180.0 / 3.14159265358979323846 : a; }

static double ce__call(char *f, double *a, int n)
{
    int need = 1;
    if (!strcmp(f, "min") || !strcmp(f, "max") || !strcmp(f, "atan2") || !strcmp(f, "hypot") || !strcmp(f, "mod")
        || !strcmp(f, "nCr") || !strcmp(f, "nPr") || !strcmp(f, "gcd") || !strcmp(f, "lcm") || !strcmp(f, "pow")) need = 2;
    if (!strcmp(f, "rand")) need = 0;
    if (n != need) { snprintf(ce_error, sizeof ce_error, "%s takes %d value%s", f, need, need == 1 ? "" : "s"); ce__err = 1; return 0; }
    if (!strcmp(f, "sin")) return sin(ce__ang(a[0]));
    if (!strcmp(f, "cos")) return cos(ce__ang(a[0]));
    if (!strcmp(f, "tan")) return tan(ce__ang(a[0]));
    if (!strcmp(f, "asin")) return ce__deg(asin(a[0]));
    if (!strcmp(f, "acos")) return ce__deg(acos(a[0]));
    if (!strcmp(f, "atan")) return ce__deg(atan(a[0]));
    if (!strcmp(f, "atan2")) return ce__deg(atan2(a[0], a[1]));
    if (!strcmp(f, "sinh")) return (exp(a[0]) - exp(-a[0])) / 2;
    if (!strcmp(f, "cosh")) return (exp(a[0]) + exp(-a[0])) / 2;
    if (!strcmp(f, "tanh")) { double p = exp(2 * a[0]); return (p - 1) / (p + 1); }
    if (!strcmp(f, "sqrt")) { if (a[0] < 0) ce__fail("sqrt of a negative number"); return sqrt(a[0]); }
    if (!strcmp(f, "cbrt")) return a[0] < 0 ? -pow(-a[0], 1.0 / 3) : pow(a[0], 1.0 / 3);
    if (!strcmp(f, "exp")) return exp(a[0]);
    if (!strcmp(f, "ln")) { if (a[0] <= 0) ce__fail("ln of a number <= 0"); return log(a[0]); }
    if (!strcmp(f, "log")) { if (a[0] <= 0) ce__fail("log of a number <= 0"); return log10(a[0]); }
    if (!strcmp(f, "log2")) { if (a[0] <= 0) ce__fail("log2 of a number <= 0"); return log(a[0]) / log(2.0); }
    if (!strcmp(f, "abs")) return fabs(a[0]);
    if (!strcmp(f, "floor")) return floor(a[0]);
    if (!strcmp(f, "ceil")) return ceil(a[0]);
    if (!strcmp(f, "round")) return floor(a[0] + 0.5);
    if (!strcmp(f, "int")) return a[0] < 0 ? ceil(a[0]) : floor(a[0]);
    if (!strcmp(f, "frac")) return a[0] - (a[0] < 0 ? ceil(a[0]) : floor(a[0]));
    if (!strcmp(f, "sign")) return a[0] > 0 ? 1 : a[0] < 0 ? -1 : 0;
    if (!strcmp(f, "min")) return a[0] < a[1] ? a[0] : a[1];
    if (!strcmp(f, "max")) return a[0] > a[1] ? a[0] : a[1];
    if (!strcmp(f, "hypot")) return sqrt(a[0] * a[0] + a[1] * a[1]);
    if (!strcmp(f, "pow")) return pow(a[0], a[1]);
    if (!strcmp(f, "mod")) { if (a[1] == 0) { ce__fail("mod by 0"); return 0; } return a[0] - a[1] * floor(a[0] / a[1]); }
    if (!strcmp(f, "nCr") || !strcmp(f, "nPr")) {
        double r = 1;
        int i, k = (int)a[1];
        if (a[1] < 0 || a[1] > a[0]) return 0;
        if (f[1] == 'C' && k > a[0] - k) k = (int)(a[0] - k);
        for (i = 0; i < k; i++) r = r * (a[0] - i) / (f[1] == 'C' ? i + 1 : 1);
        return floor(r + 0.5);
    }
    if (!strcmp(f, "gcd")) return ce__gcd(a[0], a[1]);
    if (!strcmp(f, "lcm")) { double g = ce__gcd(a[0], a[1]); return g ? fabs(a[0] * a[1]) / g : 0; }
    if (!strcmp(f, "rand")) return (double)rand() / 32768.0;
    snprintf(ce_error, sizeof ce_error, "no function %s()", f);
    ce__err = 1;
    return 0;
}

static double ce__number(void)
{
    double v = 0;
    char *e;
    if (ce__p[0] == '0' && (ce__p[1] == 'x' || ce__p[1] == 'X' || ce__p[1] == 'b' || ce__p[1] == 'B' || ce__p[1] == 'o' || ce__p[1] == 'O')) {
        int base = ce__p[1] == 'x' || ce__p[1] == 'X' ? 16 : ce__p[1] == 'b' || ce__p[1] == 'B' ? 2 : 8, d, any = 0;
        ce__p += 2;
        for (;;) {
            int c = tolower(*ce__p);
            d = isdigit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
            if (d >= base) break;
            v = v * base + d;
            ce__p++;
            any = 1;
        }
        if (!any) ce__fail("a number is missing its digits");
        return v;
    }
    v = strtod(ce__p, &e);
    if (e == ce__p) { ce__fail("expected a number"); return 0; }
    ce__p = e;
    return v;
}

static double ce__primary(void)
{
    double v;
    ce__sp();
    if (*ce__p == '(') {
        ce__p++;
        v = ce__expr();
        ce__sp();
        if (*ce__p == ')') ce__p++; else ce__fail("a ) is missing");
        return v;
    }
    if (isdigit(*ce__p) || *ce__p == '.') return ce__number();
    if (isalpha(*ce__p) || *ce__p == '_') {
        char name[16];
        int n = 0;
        while ((isalnum(*ce__p) || *ce__p == '_') && n < 15) name[n++] = *ce__p++;
        name[n] = 0;
        while (isalnum(*ce__p) || *ce__p == '_') ce__p++;
        ce__sp();
        if (*ce__p == '(') {
            double a[4];
            int na = 0;
            ce__p++;
            ce__sp();
            if (*ce__p != ')')
                for (;;) {
                    double x = ce__expr();
                    if (na < 4) a[na] = x;
                    na++;
                    ce__sp();
                    if (*ce__p == ',') { ce__p++; continue; }
                    break;
                }
            if (*ce__p == ')') ce__p++; else ce__fail("a ) is missing");
            return ce__call(name, a, na);
        }
        if (!strcmp(name, "pi")) return 3.14159265358979323846;
        if (!strcmp(name, "e")) return 2.71828182845904523536;
        if (!strcmp(name, "phi")) return 1.61803398874989484820;
        if (ce_find(name) < 0) { snprintf(ce_error, sizeof ce_error, "%s has no value yet", name); ce__err = 1; return 0; }
        return ce_get(name);
    }
    if (*ce__p) snprintf(ce_error, sizeof ce_error, "unexpected '%c'", *ce__p);
    else snprintf(ce_error, sizeof ce_error, "the expression ends too soon");
    ce__err = 1;
    return 0;
}

static double ce__postfix(void)
{
    double v = ce__primary();
    for (;;) {
        ce__sp();
        if (*ce__p == '!' && ce__p[1] != '=') { ce__p++; v = ce__fact(v); }
        else return v;
    }
}

static double ce__unary(void);

static double ce__power(void)
{
    double b = ce__postfix();
    ce__sp();
    if (*ce__p == '^' && ce__p[1] != '^') {
        ce__p++;
        return pow(b, ce__unary());     // right to left: 2^3^2 = 2^9
    }
    return b;
}

static double ce__unary(void)
{
    ce__sp();
    if (*ce__p == '-') { ce__p++; return -ce__unary(); }
    if (*ce__p == '+') { ce__p++; return ce__unary(); }
    if (*ce__p == '~') { ce__p++; return (double)~(long long)ce__unary(); }
    return ce__power();
}

static double ce__mul(void)
{
    double v = ce__unary(), r;
    for (;;) {
        ce__sp();
        if (*ce__p == '*') { ce__p++; v *= ce__unary(); }
        else if (*ce__p == '/') { ce__p++; r = ce__unary(); if (r == 0) ce__fail("divide by 0"); else v /= r; }
        else if (*ce__p == '%') { ce__p++; r = ce__unary(); if (r == 0) ce__fail("divide by 0"); else v = fmod(v, r); }
        else if (*ce__p == '(' || isalpha(*ce__p)) v *= ce__unary();      // 2pi, 3(4+1), 2x
        else return v;
    }
}

static double ce__add(void)
{
    double v = ce__mul();
    for (;;) {
        ce__sp();
        if (*ce__p == '+') { ce__p++; v += ce__mul(); }
        else if (*ce__p == '-') { ce__p++; v -= ce__mul(); }
        else return v;
    }
}

static double ce__shift(void)
{
    double v = ce__add();
    for (;;) {
        ce__sp();
        if (ce__p[0] == '<' && ce__p[1] == '<') { ce__p += 2; v = (double)((long long)v << (int)ce__add()); }
        else if (ce__p[0] == '>' && ce__p[1] == '>') { ce__p += 2; v = (double)((long long)v >> (int)ce__add()); }
        else return v;
    }
}

static double ce__bits(void)
{
    double v = ce__shift();
    for (;;) {
        ce__sp();
        if (*ce__p == '&') { ce__p++; v = (double)((long long)v & (long long)ce__shift()); }
        else if (ce__p[0] == '^' && ce__p[1] == '^') { ce__p += 2; v = (double)((long long)v ^ (long long)ce__shift()); }
        else if (*ce__p == '|') { ce__p++; v = (double)((long long)v | (long long)ce__shift()); }
        else return v;
    }
}

static double ce__expr(void) { return ce__bits(); }

// evaluate a line: "expr" or "name = expr"
double ce_eval(char *s, int *err)
{
    char name[16];
    double v;
    int n = 0;
    char *q = s;
    ce__err = 0;
    ce_error[0] = 0;
    while (*q == ' ') q++;
    if (isalpha(*q) || *q == '_') {               // an assignment?
        char *r = q;
        while ((isalnum(*r) || *r == '_') && n < 15) name[n++] = *r++;
        name[n] = 0;
        while (*r == ' ') r++;
        if (*r == '=' && r[1] != '=') {
            if (!strcmp(name, "pi") || !strcmp(name, "e") || !strcmp(name, "phi")) { ce__fail("that name is a constant"); *err = 1; return 0; }
            ce__p = r + 1;
            v = ce__expr();
            ce__sp();
            if (*ce__p && !ce__err) { snprintf(ce_error, sizeof ce_error, "unexpected '%c'", *ce__p); ce__err = 1; }
            if (!ce__err) ce_set(name, v);
            *err = ce__err;
            return v;
        }
    }
    ce__p = s;
    v = ce__expr();
    ce__sp();
    if (*ce__p && !ce__err) {
        if (*ce__p == ')') ce__fail("a ( is missing");
        else { snprintf(ce_error, sizeof ce_error, "unexpected '%c'", *ce__p); ce__err = 1; }
    }
    *err = ce__err;
    return v;
}

// a number as short text: 12, 0.5, 1.2345e+20
void ce_format(double v, char *out, int max)
{
    if (v != v) { snprintf(out, max, "not a number"); return; }
    if (v > 1e300 || v < -1e300) { snprintf(out, max, v > 0 ? "infinity" : "-infinity"); return; }
    if (v == floor(v) && fabs(v) < 1e15) { snprintf(out, max, "%.0f", v); return; }
    snprintf(out, max, "%.10g", v);
}

// the whole-number part in base 2, 8 or 16
void ce_base(double v, int base, char *out, int max)
{
    unsigned long long u = (unsigned long long)(long long)v;
    char t[72];
    int n = 0;
    if (base == 16) { snprintf(out, max, "0x%llX", u); return; }
    do { t[n++] = (char)('0' + (int)(u % (unsigned)base)); u /= (unsigned)base; } while (u && n < 70);
    t[n] = 0;
    {
        int i;
        char *o = out;
        snprintf(o, max, base == 2 ? "0b" : "0o");
        o += 2;
        for (i = n - 1; i >= 0 && o - out < max - 1; i--) *o++ = t[i];
        *o = 0;
    }
}
#endif

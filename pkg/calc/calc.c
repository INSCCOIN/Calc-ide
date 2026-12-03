// calc.c - a scientific calculator: type an expression, get the answer.
//   calc               interactive (empty line or "quit" leaves)
//   calc 2^10 / 3      work out one expression
// + - * / % ^ ! ( ), functions sin cos tan asin acos atan sqrt cbrt
// ln log exp abs floor ceil round, constants pi e, "ans" is the last
// answer, and "x = 2*pi" makes a variable. "deg" / "rad" switch angles,
// "vars" lists variables, "help" shows this.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <picocalc.h>

#define MAXV 24
char vname[MAXV][16];
double vval[MAXV];
int nv;
char *p;                // where the parser is
char err[64];
int degrees = 0;

void fail(char *msg) { if (!err[0]) strcpy(err, msg); }

double *var(char *name, int make)
{
    int i;
    for (i = 0; i < nv; i++) if (!strcmp(vname[i], name)) return &vval[i];
    if (!make) return 0;
    if (nv == MAXV) { fail("too many variables"); return 0; }
    strcpy(vname[nv], name);
    vval[nv] = 0;
    return &vval[nv++];
}

void skip(void) { while (*p == ' ') p++; }

double expr(void);

double angle_in(double x) { return degrees ? x * M_PI / 180 : x; }
double angle_out(double x) { return degrees ? x * 180 / M_PI : x; }

double call(char *f, double x)
{
    if (!strcmp(f, "sin")) return sin(angle_in(x));
    if (!strcmp(f, "cos")) return cos(angle_in(x));
    if (!strcmp(f, "tan")) return tan(angle_in(x));
    if (!strcmp(f, "asin")) return angle_out(asin(x));
    if (!strcmp(f, "acos")) return angle_out(acos(x));
    if (!strcmp(f, "atan")) return angle_out(atan(x));
    if (!strcmp(f, "sqrt")) { if (x < 0) fail("sqrt of a negative number"); return sqrt(x); }
    if (!strcmp(f, "cbrt")) return x < 0 ? -pow(-x, 1.0 / 3) : pow(x, 1.0 / 3);
    if (!strcmp(f, "ln")) { if (x <= 0) fail("ln needs a positive number"); return log(x); }
    if (!strcmp(f, "log")) { if (x <= 0) fail("log needs a positive number"); return log10(x); }
    if (!strcmp(f, "exp")) return exp(x);
    if (!strcmp(f, "abs")) return fabs(x);
    if (!strcmp(f, "floor")) return floor(x);
    if (!strcmp(f, "ceil")) return ceil(x);
    if (!strcmp(f, "round")) return round(x);
    sprintf(err, "unknown function %s", f);
    return 0;
}

double primary(void)
{
    double v, *pv;
    char name[16];
    int n = 0;
    skip();
    if (*p == '(') {
        p++;
        v = expr();
        skip();
        if (*p != ')') fail("missing )");
        else p++;
        return v;
    }
    if (*p == '-') { p++; return -primary(); }
    if (*p == '+') { p++; return primary(); }
    if (isdigit(*p) || *p == '.') {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) return strtol(p + 2, &p, 16);
        if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) return strtol(p + 2, &p, 2);
        return strtod(p, &p);
    }
    if (isalpha(*p) || *p == '_') {
        while ((isalnum(*p) || *p == '_') && n < 15) name[n++] = *p++;
        name[n] = 0;
        skip();
        if (*p == '(') return call(name, primary());
        if (!strcmp(name, "pi")) return M_PI;
        if (!strcmp(name, "e")) return M_E;
        if ((pv = var(name, 0))) return *pv;
        sprintf(err, "%s is not set", name);
        return 0;
    }
    if (*p) sprintf(err, "unexpected '%c'", *p);
    else fail("the expression ends too soon");
    return 0;
}

double factorial(double x)
{
    double r = 1;
    int i;
    if (x < 0 || x != floor(x)) { fail("! needs a whole number"); return 0; }
    if (x > 170) { fail("too big for !"); return 0; }
    for (i = 2; i <= x; i++) r *= i;
    return r;
}

double postfix(void)
{
    double v = primary();
    skip();
    while (*p == '!') { p++; v = factorial(v); skip(); }
    return v;
}

double power(void)
{
    double v = postfix();
    skip();
    if (*p == '^') { p++; return pow(v, power()); }   // right to left: 2^3^2 = 2^9
    return v;
}

double term(void)
{
    double v = power(), r;
    char op;
    for (;;) {
        skip();
        op = *p;
        if (op != '*' && op != '/' && op != '%') return v;
        p++;
        r = power();
        if (op == '*') v *= r;
        else if (r == 0) { fail("division by zero"); return 0; }
        else if (op == '/') v /= r;
        else v = fmod(v, r);
    }
}

double expr(void)
{
    double v = term();
    for (;;) {
        skip();
        if (*p == '+') { p++; v += term(); }
        else if (*p == '-') { p++; v -= term(); }
        else return v;
    }
}

void show(double v)
{
    long long n;
    textcolor(BRIGHT_GREEN);
    if (v == floor(v) && fabs(v) < 1e15) {
        n = (long long)v;
        printf("= %lld", n);
        textcolor(GRAY);
        if (n >= 0 && n < 0x7FFFFFFF && n > 9) printf("   0x%X", (int)n);
    } else
        printf("= %.12g", v);
    textcolor(WHITE);
    printf("\n");
}

void help(void)
{
    printf("+ - * / %% ^ ! ( )   0x1F 0b101 1.5e3\n");
    printf("sin cos tan asin acos atan sqrt cbrt\n");
    printf("ln log exp abs floor ceil round\n");
    printf("pi e ans   x = 2*pi   deg rad vars\n");
}

// one line; returns 0 to stop
int line(char *s, int quiet)
{
    double v, *dst = 0;
    char name[16], *q;
    int n = 0;
    while (*s == ' ') s++;
    if (!*s || !strcmp(s, "quit") || !strcmp(s, "exit") || !strcmp(s, "q")) return 0;
    if (!strcmp(s, "help") || !strcmp(s, "?")) { help(); return 1; }
    if (!strcmp(s, "deg")) { degrees = 1; printf("angles in degrees\n"); return 1; }
    if (!strcmp(s, "rad")) { degrees = 0; printf("angles in radians\n"); return 1; }
    if (!strcmp(s, "vars")) {
        for (n = 0; n < nv; n++) printf("%-10s %.12g\n", vname[n], vval[n]);
        if (!nv) printf("no variables yet\n");
        return 1;
    }
    // NAME = expression ?
    q = s;
    if (isalpha(*q)) {
        while ((isalnum(*q) || *q == '_') && n < 15) name[n++] = *q++;
        name[n] = 0;
        while (*q == ' ') q++;
        if (*q == '=' && q[1] != '=') {
            if (!strcmp(name, "pi") || !strcmp(name, "e")) { printf("%s cannot be changed\n", name); return 1; }
            s = q + 1;
            dst = var(name, 1);
        }
    }
    err[0] = 0;
    p = s;
    v = expr();
    skip();
    if (!err[0] && *p) sprintf(err, "unexpected '%c'", *p);
    if (err[0]) {
        textcolor(BRIGHT_RED);
        printf("%s\n", err);
        textcolor(WHITE);
        return 1;
    }
    *var("ans", 1) = v;
    if (dst) *dst = v;
    if (dst && quiet) return 1;
    if (dst) { textcolor(GRAY); printf("%s ", name); textcolor(WHITE); }
    show(v);
    return 1;
}

int main(int argc, char **argv)
{
    char buf[160];
    int i;
    if (argc > 1) {                     // calc 2 + 3 * 4
        buf[0] = 0;
        for (i = 1; i < argc; i++) {
            if (strlen(buf) + strlen(argv[i]) + 2 >= sizeof buf) break;
            strcat(buf, argv[i]);
            strcat(buf, " ");
        }
        line(buf, 0);
        return 0;
    }
    textcolor(BRIGHT_CYAN);
    printf("calc - type 'help', empty line quits\n");
    textcolor(WHITE);
    for (;;) {
        textcolor(BRIGHT_YELLOW);
        printf(degrees ? "deg> " : "> ");
        textcolor(WHITE);
        if (!gets(buf) || !line(buf, 0)) break;
    }
    return 0;
}

// units.c - a calculator that knows units (calc and convert in one).
//   units                 interactive (empty line or "quit" leaves)
//   units 2^10 / 3        work out an expression
//   units 5 km in mi      convert (also "to", or just "5 km mi")
//   units 72 f            72 F in every temperature unit
//   units list            the units
// + - * / % ^ ! ( ), sin cos tan asin acos atan sqrt cbrt ln log exp abs
// floor ceil round, pi e, "ans" is the last answer, "x = 2*pi" makes a
// variable, "deg"/"rad" switch angles, "vars" lists variables.
// The left side of a conversion can be an expression: (3 + 4) * 2 ft in cm.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <picocalc.h>

struct unit { char *name; char *kind; double factor; double offset; char *long_name; };

// value in the base unit = (value + offset) * factor
struct unit units[] = {
    {"mm", "length", 0.001, 0, "millimetres"},   {"cm", "length", 0.01, 0, "centimetres"},
    {"m", "length", 1, 0, "metres"},             {"km", "length", 1000, 0, "kilometres"},
    {"in", "length", 0.0254, 0, "inches"},       {"ft", "length", 0.3048, 0, "feet"},
    {"yd", "length", 0.9144, 0, "yards"},        {"mi", "length", 1609.344, 0, "miles"},
    {"nmi", "length", 1852, 0, "nautical miles"},
    {"mg", "mass", 0.000001, 0, "milligrams"},   {"g", "mass", 0.001, 0, "grams"},
    {"kg", "mass", 1, 0, "kilograms"},           {"t", "mass", 1000, 0, "tonnes"},
    {"oz", "mass", 0.028349523125, 0, "ounces"}, {"lb", "mass", 0.45359237, 0, "pounds"},
    {"st", "mass", 6.35029318, 0, "stone"},
    {"ml", "volume", 0.001, 0, "millilitres"},   {"l", "volume", 1, 0, "litres"},
    {"tsp", "volume", 0.00492892159375, 0, "US teaspoons"},
    {"tbsp", "volume", 0.01478676478125, 0, "US tablespoons"},
    {"floz", "volume", 0.0295735295625, 0, "US fluid ounces"},
    {"cup", "volume", 0.2365882365, 0, "US cups"}, {"pt", "volume", 0.473176473, 0, "US pints"},
    {"qt", "volume", 0.946352946, 0, "US quarts"}, {"gal", "volume", 3.785411784, 0, "US gallons"},
    {"c", "temp", 1, 0, "Celsius"},              {"f", "temp", 0.5555555555555556, -32, "Fahrenheit"},
    {"k", "temp", 1, -273.15, "kelvin"},
    {"m/s", "speed", 1, 0, "metres per second"}, {"kmh", "speed", 0.2777777777777778, 0, "km per hour"},
    {"mph", "speed", 0.44704, 0, "miles per hour"}, {"kn", "speed", 0.5144444444444444, 0, "knots"},
    {"m2", "area", 1, 0, "square metres"},       {"km2", "area", 1000000, 0, "square km"},
    {"ft2", "area", 0.09290304, 0, "square feet"}, {"acre", "area", 4046.8564224, 0, "acres"},
    {"ha", "area", 10000, 0, "hectares"},        {"mi2", "area", 2589988.110336, 0, "square miles"},
    {"s", "time", 1, 0, "seconds"},              {"min", "time", 60, 0, "minutes"},
    {"h", "time", 3600, 0, "hours"},             {"day", "time", 86400, 0, "days"},
    {"week", "time", 604800, 0, "weeks"},        {"year", "time", 31557600, 0, "years (365.25 days)"},
    {"b", "data", 1, 0, "bytes"},                {"kb", "data", 1024, 0, "KB (1024 bytes)"},
    {"mb", "data", 1048576, 0, "MB"},            {"gb", "data", 1073741824, 0, "GB"},
    {"bit", "data", 0.125, 0, "bits"},
};
int nunits = sizeof units / sizeof units[0];

int find(char *s)
{
    int i;
    char low[16];
    for (i = 0; s[i] && i < 15; i++) low[i] = tolower(s[i]);
    low[i] = 0;
    // a few other spellings
    if (!strcmp(low, "km/h") || !strcmp(low, "kph")) strcpy(low, "kmh");
    if (!strcmp(low, "inch") || !strcmp(low, "inches")) strcpy(low, "in");
    if (!strcmp(low, "feet") || !strcmp(low, "foot")) strcpy(low, "ft");
    if (!strcmp(low, "miles") || !strcmp(low, "mile")) strcpy(low, "mi");
    if (!strcmp(low, "lbs")) strcpy(low, "lb");
    if (!strcmp(low, "kg") || !strcmp(low, "kgs")) strcpy(low, "kg");
    if (!strcmp(low, "litre") || !strcmp(low, "liter") || !strcmp(low, "litres")) strcpy(low, "l");
    if (!strcmp(low, "sec")) strcpy(low, "s");
    if (!strcmp(low, "hr") || !strcmp(low, "hour") || !strcmp(low, "hours")) strcpy(low, "h");
    for (i = 0; i < nunits; i++) if (!strcmp(units[i].name, low)) return i;
    return -1;
}

double to_base(int u, double v) { return (v + units[u].offset) * units[u].factor; }
double from_base(int u, double v) { return v / units[u].factor - units[u].offset; }

void number(double v) { printf("%.6g", v); }

int convert(double v, char *from, char *to)
{
    int a = find(from), b, i;
    if (a < 0) { printf("unknown unit: %s (type list)\n", from); return 1; }
    if (to && to[0]) {
        b = find(to);
        if (b < 0) { printf("unknown unit: %s (type list)\n", to); return 1; }
        if (strcmp(units[a].kind, units[b].kind)) {
            printf("cannot turn %s (%s) into %s (%s)\n", units[a].name, units[a].kind, units[b].name, units[b].kind);
            return 1;
        }
        number(v);
        printf(" %s = ", units[a].name);
        textcolor(BRIGHT_GREEN);
        number(from_base(b, to_base(a, v)));
        printf(" %s\n", units[b].name);
        textcolor(WHITE);
        return 0;
    }
    number(v);
    printf(" %s is:\n", units[a].long_name);
    for (i = 0; i < nunits; i++) {
        if (i == a || strcmp(units[i].kind, units[a].kind)) continue;
        textcolor(BRIGHT_GREEN);
        printf("  %12.6g ", from_base(i, to_base(a, v)));
        textcolor(WHITE);
        printf("%s\n", units[i].long_name);
    }
    return 0;
}

void list(void)
{
    int i, col = 0;
    char *kind = "";
    for (i = 0; i < nunits; i++) {
        if (strcmp(kind, units[i].kind)) {
            kind = units[i].kind;
            textcolor(BRIGHT_CYAN);
            printf("%s%-7s", col ? "\n" : "", kind);
            textcolor(WHITE);
            col = 7;
        }
        if (col + strlen(units[i].name) + 1 > screen_cols() - 1) { printf("\n%7s", ""); col = 7; }
        printf(" %s", units[i].name);
        col += strlen(units[i].name) + 1;
    }
    printf("\n");
}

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
    printf("5 km in mi   72 f to c   3 cup   list\n");
}


// the unit at the end of s ("5 km", "5km", "2*3 m/s"); cuts it off. -1 if none
int cut_unit(char *s)
{
    int n = strlen(s), k, u;
    while (n > 0 && s[n - 1] == ' ') s[--n] = 0;
    k = n;
    while (k > 0 && s[k - 1] != ' ' && (isalpha(s[k - 1]) || s[k - 1] == '/' || (isdigit(s[k - 1]) && k < n))) k--;
    while (k < n && isdigit(s[k])) k++;          // "5km": the number stays
    if (k >= n || !isalpha(s[k])) return -1;
    u = find(s + k);
    if (u < 0 || var(s + k, 0)) return -1;        // a variable wins over a unit
    if (k > 0 && (isalpha(s[k - 1]) || s[k - 1] == '_')) return -1;
    s[k] = 0;
    return u;
}

double eval(char *s)
{
    err[0] = 0;
    p = s;
    double v = expr();
    skip();
    if (!err[0] && *p) sprintf(err, "unexpected '%c'", *p);
    return v;
}

void bad(void)
{
    textcolor(BRIGHT_RED);
    printf("%s\n", err);
    textcolor(WHITE);
}

// "EXPR UNIT in|to UNIT", "EXPR UNIT UNIT", "EXPR UNIT"; 1 if it was one
int try_convert(char *s, double *result)
{
    char left[160], *w;
    int a, b = -1, n;
    double v;
    strncpy(left, s, 159);
    left[159] = 0;
    n = strlen(left);
    while (n > 0 && left[n - 1] == ' ') left[--n] = 0;
    // the target unit
    w = strrchr(left, ' ');
    if (w && (b = find(w + 1)) >= 0 && !var(w + 1, 0)) {
        *w = 0;
        n = strlen(left);
        while (n > 0 && left[n - 1] == ' ') left[--n] = 0;
        if (n > 3 && (!strcmp(left + n - 3, " in") || !strcmp(left + n - 3, " to"))) {
            char save[160];
            strcpy(save, left);
            left[n - 3] = 0;
            if (cut_unit(left) < 0) {            // "5 cm in": "in" was the unit
                strcpy(left, save);
            } else strcpy(left, save), left[n - 3] = 0;
        }
    } else b = -1;
    a = cut_unit(left);
    if (a < 0) {
        if (b < 0) return 0;
        // "5 km" read as number + target: then it is "EXPR UNIT" with no target
        strncpy(left, s, 159);
        a = cut_unit(left);
        if (a < 0) return 0;
        b = -1;
    }
    for (w = left; *w == ' '; w++) ;
    if (!*w) return 0;
    v = eval(left);
    if (err[0]) { bad(); return 1; }
    convert(v, units[a].name, b >= 0 ? units[b].name : 0);
    *result = b >= 0 ? from_base(b, to_base(a, v)) : v;
    return 1;
}

// one line; returns 0 to stop
int line(char *s, int quiet)
{
    double v, *dst = 0;
    char name[16], *q;
    int n = 0;
    while (*s == ' ') s++;
    n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\n')) s[--n] = 0;
    n = 0;
    if (!*s || !strcmp(s, "quit") || !strcmp(s, "exit") || !strcmp(s, "q")) return 0;
    if (!strcmp(s, "help") || !strcmp(s, "?")) { help(); return 1; }
    if (!strcmp(s, "list")) { list(); return 1; }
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
    if (try_convert(s, &v)) {
        if (!err[0]) { *var("ans", 1) = v; if (dst) *dst = v; }
        return 1;
    }
    v = eval(s);
    if (err[0]) { bad(); return 1; }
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
    if (argc > 1) {                     // units 2 + 3 * 4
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
    printf("units - 2^10, 5 km in mi, 72 f to c\n");
    printf("help, list; empty line quits\n");
    textcolor(WHITE);
    for (;;) {
        textcolor(BRIGHT_YELLOW);
        printf(degrees ? "deg> " : "> ");
        textcolor(WHITE);
        if (!gets(buf) || !line(buf, 0)) break;
    }
    return 0;
}

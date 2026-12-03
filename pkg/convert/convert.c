// convert.c - unit conversion.
//   convert 5 km mi        one conversion
//   convert 72 f           72 F in every temperature unit
//   convert                interactive: type "5 km mi", "list", or nothing to quit
// Length, mass, volume, temperature, speed, area, time and data sizes.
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

// "5 km mi", "5km mi", "5 km to mi", "5 km"
int line(char *s)
{
    char a[16], b[16], c[16], *end;
    double v;
    int n = strlen(s);
    while (n > 0 && s[n - 1] == ' ') s[--n] = 0;
    while (*s == ' ') s++;
    if (!strcmp(s, "list") || !strcmp(s, "help") || !strcmp(s, "?")) { list(); return 0; }
    v = strtod(s, &end);
    if (end == s) { printf("start with a number, e.g. 5 km mi\n"); return 1; }
    a[0] = b[0] = c[0] = 0;
    n = sscanf(end, "%15s %15s %15s", a, b, c);
    if (n < 1) { printf("which unit? e.g. 5 km mi\n"); return 1; }
    if (!strcmp(b, "to") || !strcmp(b, "in")) {
        if (!strcmp(b, "in") && find("in") >= 0 && !c[0]) return convert(v, a, b);  // "5 cm in"
        return convert(v, a, c);
    }
    return convert(v, a, b);
}

int main(int argc, char **argv)
{
    char buf[80];
    int i;
    if (argc > 1) {
        buf[0] = 0;
        for (i = 1; i < argc && strlen(buf) + strlen(argv[i]) + 2 < sizeof buf; i++) {
            strcat(buf, argv[i]);
            strcat(buf, " ");
        }
        return line(buf);
    }
    textcolor(BRIGHT_CYAN);
    printf("convert - e.g. 5 km mi, 72 f c, 3 cup ml\n");
    printf("list shows the units, empty line quits\n");
    textcolor(WHITE);
    for (;;) {
        textcolor(BRIGHT_YELLOW);
        printf("> ");
        textcolor(WHITE);
        if (!gets(buf) || !buf[0]) break;
        line(buf);
    }
    return 0;
}

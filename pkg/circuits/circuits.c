// circuits - sums for building circuits.
//
//   circuits                         the menu
//   circuits code brown black red    a resistor's colours -> its value
//   circuits bands 4k7               a value -> its colours
//   circuits ohm v=5 r=220           Ohm's law: give two of v, i, r, p
//   circuits led 5 2.0 20            LED resistor: supply V, LED V, mA
//   circuits div 5 10k 4k7           voltage divider: Vin, R1 (top), R2
//   circuits div 5 3.3               two resistors that make 3.3 V from 5 V
//
// Values take k, M, m and u: 4k7 = 4.7k = 4700, 20m = 0.02.
#include <picocalc.h>
#include <math.h>

char *cname[12] = {"black", "brown", "red", "orange", "yellow", "green", "blue", "violet", "grey", "white", "gold", "silver"};
int crgb[36] = {0, 0, 0, 140, 80, 30, 220, 0, 0, 255, 140, 0, 255, 230, 0, 0, 170, 0, 0, 80, 255,
                150, 0, 200, 128, 128, 128, 255, 255, 255, 212, 175, 55, 192, 192, 192};
char *tolname[12] = {"", "1%", "2%", "", "", "0.5%", "0.25%", "0.1%", "0.05%", "", "5%", "10%"};
int e12[12] = {10, 12, 15, 18, 22, 27, 33, 39, 47, 56, 68, 82};
int e24[24] = {10, 11, 12, 13, 15, 16, 18, 20, 22, 24, 27, 30, 33, 36, 39, 43, 47, 51, 56, 62, 68, 75, 82, 91};

// "4k7", "4.7k", "220", "20m" -> a number; returns 0 if it isn't one
int parse(char *s, double *v)
{
    char *e, *k;
    double x, mult = 1;
    char t[32];
    int i, j = 0;
    if (!s || !*s) return 0;
    // 4k7 style: the letter is the decimal point
    for (i = 0; s[i] && j < 30; i++) {
        if (strchr("kKMmuUR", s[i]) && s[i + 1] && isdigit(s[i + 1])) {
            mult = s[i] == 'k' || s[i] == 'K' ? 1e3 : s[i] == 'M' ? 1e6 : s[i] == 'm' ? 1e-3 : s[i] == 'R' ? 1 : 1e-6;
            t[j++] = '.';
        } else t[j++] = s[i];
    }
    t[j] = 0;
    x = strtod(t, &e);
    if (e == t) return 0;
    k = e;
    while (*k == ' ') k++;
    if (*k == 'k' || *k == 'K') mult = 1e3;
    else if (*k == 'M') mult = 1e6;
    else if (*k == 'm') mult = 1e-3;
    else if (*k == 'u' || *k == 'U') mult = 1e-6;
    *v = x * mult;
    return 1;
}

// 4700 -> "4.7 k"
char *eng(double v, char *unit)
{
    static char bufs[4][32];
    static int which;
    char *b = bufs[which++ & 3], *pre = "";
    double a = fabs(v);
    if (a >= 1e6) { v /= 1e6; pre = "M"; }
    else if (a >= 1e3) { v /= 1e3; pre = "k"; }
    else if (a > 0 && a < 1e-3) { v *= 1e6; pre = "u"; }
    else if (a > 0 && a < 1) { v *= 1e3; pre = "m"; }
    sprintf(b, "%.4g %s%s", v, pre, unit);
    return b;
}

int colour_of(char *s)
{
    int i;
    for (i = 0; i < 12; i++) if (!strncasecmp(s, cname[i], 3)) return i;
    if (!strcasecmp(s, "gray")) return 8;
    if (!strcasecmp(s, "purple")) return 7;
    return -1;
}

int strncasecmp(char *a, char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (tolower(a[i]) != tolower(b[i])) return tolower(a[i]) - tolower(b[i]);
        if (!a[i]) return 0;
    }
    return 0;
}

// bands -> ohms; tol = the tolerance band or -1
double value_of(int *b, int n, int *tol)
{
    int digits = n >= 5 ? 3 : 2, i;
    double v = 0, mul;
    for (i = 0; i < digits; i++) v = v * 10 + b[i];
    mul = b[digits] == 10 ? 0.1 : b[digits] == 11 ? 0.01 : pow(10, b[digits]);
    *tol = n > digits + 1 ? b[digits + 1] : -1;
    return v * mul;
}

// ohms -> 4 bands (2 digits, multiplier, gold); 0 if it can't be shown
int bands_of(double ohms, int *b)
{
    int e = 0;
    double m = ohms;
    if (ohms < 0.1 || ohms >= 1e10) return 0;
    while (m >= 99.5) { m /= 10; e++; }
    while (m < 9.95) { m *= 10; e--; }
    m = floor(m + 0.5);
    if (m >= 100) { m /= 10; e++; }
    b[0] = (int)m / 10; b[1] = (int)m % 10;
    b[2] = e >= 0 ? e : e == -1 ? 10 : 11;
    b[3] = 10;
    return e >= -2 && e <= 9;
}

double nearest(double v, int series, int above)
{
    int *s = series == 24 ? e24 : e12, n = series == 24 ? 24 : 12, i;
    double dec = 1, best = 0, c;
    while (dec * 10 <= v) dec *= 10;
    while (dec > v && dec > 0.1) dec /= 10;
    for (i = 0; i <= n; i++) {
        c = i < n ? s[i] * dec / 10 : dec * 10;
        if (above) { if (c >= v * 0.999) return c; }
        else if (!best || fabs(c - v) < fabs(best - v)) best = c;
    }
    return best;
}

// a resistor drawn in pixels with its bands
void draw_resistor(int *b, int n, int y)
{
    int x0 = 80, w = 160, i, bx, c;
    fillrect(0, y - 6, 320, 66, 0);                                 // what was drawn here before
    fillrect(30, y + 18, 290 - 30, 4, rgb(180, 180, 180));          // the wires
    fillrect(x0, y, w, 40, rgb(225, 200, 150));                    // the body
    fillrect(x0 + 4, y - 3, 30, 46, rgb(225, 200, 150));
    fillrect(x0 + w - 34, y - 3, 30, 46, rgb(225, 200, 150));
    for (i = 0; i < n; i++) {
        c = b[i];
        bx = i == n - 1 && n > 3 ? x0 + w - 28 : x0 + 14 + i * 18;
        fillrect(bx, i == n - 1 && n > 3 ? y - 3 : y, 10, i == n - 1 && n > 3 ? 46 : 40, rgb(crgb[c * 3], crgb[c * 3 + 1], crgb[c * 3 + 2]));
    }
}

void show_value(int *b, int n)
{
    int tol;
    double v = value_of(b, n, &tol);
    printf("%s", eng(v, "ohm"));
    if (tol >= 0 && tolname[tol][0]) printf("  +-%s", tolname[tol]);
    printf("\n");
}

void print_bands(int *b, int n)
{
    int i;
    for (i = 0; i < n; i++) printf("%s%s", i ? " " : "", cname[b[i]]);
    printf("\n");
}

// ---- the calculations, printed ----

int ohm(double v, double i, double r, double p)
{
    int have = (v > 0) + (i > 0) + (r > 0) + (p > 0);
    if (have < 2) { printf("give two of v (volts), i (amps), r (ohms), p (watts)\n"); return 1; }
    if (v > 0 && i > 0) { r = v / i; p = v * i; }
    else if (v > 0 && r > 0) { i = v / r; p = v * i; }
    else if (i > 0 && r > 0) { v = i * r; p = v * i; }
    else if (p > 0 && v > 0) { i = p / v; r = v / i; }
    else if (p > 0 && i > 0) { v = p / i; r = v / i; }
    else if (p > 0 && r > 0) { i = sqrt(p / r); v = i * r; }
    printf("V = %s   I = %s   R = %s   P = %s\n", eng(v, "V"), eng(i, "A"), eng(r, "ohm"), eng(p, "W"));
    return 0;
}

int led(double vs, double vf, double ma)
{
    double r, rr, i, p;
    if (vs <= vf) { printf("the supply (%.2f V) must be more than the LED's %.2f V\n", vs, vf); return 1; }
    r = (vs - vf) / (ma / 1000);
    rr = nearest(r, 12, 1);
    i = (vs - vf) / rr;
    p = i * i * rr;
    printf("exactly %s; use %s (E12, the next one up)\n", eng(r, "ohm"), eng(rr, "ohm"));
    printf("the LED then gets %s; the resistor turns %s into heat", eng(i, "A"), eng(p, "W"));
    printf(p > 0.2 ? " - use a 1/2 W one\n" : " - a 1/4 W one is fine\n");
    return 0;
}

int divider(double vin, double r1, double r2)
{
    double vout = vin * r2 / (r1 + r2), i = vin / (r1 + r2);
    printf("Vout = %s   current %s   (R1 %s on top, R2 %s to ground)\n", eng(vout, "V"), eng(i, "A"), eng(r1, "ohm"), eng(r2, "ohm"));
    return 0;
}

int divider_find(double vin, double vout)
{
    int a, b, d1, d2;
    double r1, r2, v, err, best = 1e9, b1 = 0, b2 = 0;
    if (vout <= 0 || vout >= vin) { printf("Vout must be between 0 and Vin\n"); return 1; }
    // R2 from 1k to 82k, R1 from 1k to 820k (E12): the closest pair
    for (d2 = 1000; d2 <= 10000; d2 *= 10)
        for (b = 0; b < 12; b++)
            for (d1 = 100; d1 <= 100000; d1 *= 10)
                for (a = 0; a < 12; a++) {
                    r1 = e12[a] * d1 / 10.0 * 10; r2 = e12[b] * d2 / 10.0;
                    v = vin * r2 / (r1 + r2);
                    err = fabs(v - vout);
                    if (err < best - 1e-9) { best = err; b1 = r1; b2 = r2; }
                }
    printf("R1 = %s (top), R2 = %s (to ground): %s\n", eng(b1, "ohm"), eng(b2, "ohm"), eng(vin * b2 / (b1 + b2), "V"));
    return 0;
}

// ---- the interactive screens ----

int readval(char *prompt, double *v)
{
    char s[40];
    int n = 0, k;
    printf("%s", prompt);
    refresh();
    while (1) {
        k = getkey();
        if (k == KEY_ESC || k < 0) { printf("\n"); return -1; }
        if (k == KEY_ENTER) break;
        if (k == KEY_BACKSPACE) { if (n) { n--; printf("\b \b"); } continue; }
        if (k >= 32 && k < 127 && n < 38) { s[n++] = k; putchar(k); refresh(); }
    }
    s[n] = 0;
    printf("\n");
    if (!n) return 0;
    if (!parse(s, v)) { printf("  (not a number)\n"); return 0; }
    return 1;
}

void title(char *t)
{
    cls();
    textcolor(BRIGHT_CYAN);
    printf("%s\n\n", t);
    textcolor(WHITE);
}

void wait_key(void)
{
    textcolor(GRAY);
    printf("\nany key: back");
    textcolor(WHITE);
    getkey();
}

void colours_screen(void)
{
    int b[5] = {1, 0, 2, 10, 1}, n = 4, sel = 0, k, i, tol;
    double v;
    while (1) {
        title("Resistor colour code");
        printf("Left/Right pick a band, Up/Down change it,\n5 for 5 bands, 4 for 4, Esc back\n\n");
        for (i = 0; i < n; i++) {
            if (i == sel) textcolor(BRIGHT_YELLOW);
            printf("%s%s", cname[b[i]], i < n - 1 ? "  " : "");
            textcolor(WHITE);
        }
        printf("\n\n");
        textcolor(BRIGHT_WHITE);
        v = value_of(b, n, &tol);
        printf("  = %s", eng(v, "ohm"));
        if (tol >= 0 && tolname[tol][0]) printf("  +-%s", tolname[tol]);
        printf("\n");
        textcolor(WHITE);
        draw_resistor(b, n, 150);
        fillrect(80 + 14 + (sel == n - 1 && n > 3 ? 160 - 28 - 14 - 0 : sel * 18), 205, 10, 3, rgb(255, 255, 0));
        refresh();
        k = getkey();
        if (k == KEY_ESC || k < 0) return;
        if (k == KEY_LEFT && sel > 0) sel--;
        if (k == KEY_RIGHT && sel < n - 1) sel++;
        if (k == '5' && n == 4) { b[4] = b[3]; b[3] = b[2]; b[2] = 0; n = 5; }
        if (k == '4' && n == 5) { b[2] = b[3]; b[3] = b[4]; n = 4; if (sel > 3) sel = 3; }
        if (k == KEY_UP || k == KEY_DOWN) {
            int d = k == KEY_UP ? 1 : 11, digits = n >= 5 ? 3 : 2;
            do b[sel] = (b[sel] + d) % 12;
            while ((sel < digits && b[sel] > 9) || (sel == n - 1 && n > 3 && !tolname[b[sel]][0]));
        }
    }
}

void bands_screen(void)
{
    double v;
    int b[4];
    title("Value to colours");
    if (readval("Resistance (like 4k7 or 220): ", &v) <= 0) return;
    if (!bands_of(v, b)) { printf("that can't be shown with colour bands\n"); wait_key(); return; }
    printf("\n");
    print_bands(b, 4);
    printf("(that is %s", eng(value_of(b, 4, &v) , "ohm"));
    printf("; the nearest E12 value is %s)\n", eng(nearest(value_of(b, 4, &v), 12, 0), "ohm"));
    draw_resistor(b, 4, 170);
    wait_key();
}

void ohm_screen(void)
{
    double v = 0, i = 0, r = 0, p = 0;
    title("Ohm's law: V = I x R, P = V x I");
    printf("Fill in any two (Enter to skip one):\n\n");
    if (readval("V volts: ", &v) < 0) return;
    if (readval("I amps (20m = 20 mA): ", &i) < 0) return;
    if (readval("R ohms: ", &r) < 0) return;
    if (readval("P watts: ", &p) < 0) return;
    printf("\n");
    ohm(v, i, r, p);
    wait_key();
}

void led_screen(void)
{
    double vs = 5, vf = 2, ma = 20;
    title("LED resistor");
    printf("LEDs drop about 2 V (red, yellow) or 3 V (blue,\ngreen, white). 20 mA is bright, 5 mA is enough.\n\n");
    if (readval("Supply volts: ", &vs) < 0) return;
    if (readval("LED volts (Enter = 2): ", &vf) < 0) return;
    if (readval("mA (Enter = 20): ", &ma) < 0) return;
    printf("\n");
    led(vs, vf, ma);
    wait_key();
}

void div_screen(void)
{
    double vin = 0, r1 = 0, r2 = 0, vout = 0;
    int r;
    title("Voltage divider: Vout = Vin x R2 / (R1 + R2)");
    if (readval("Vin volts: ", &vin) <= 0) return;
    r = readval("R1 (top; Enter to find R1 and R2 for a Vout): ", &r1);
    if (r < 0) return;
    if (r == 0) {
        if (readval("Vout wanted: ", &vout) <= 0) return;
        printf("\n");
        divider_find(vin, vout);
    } else {
        if (readval("R2 (to ground): ", &r2) <= 0) return;
        printf("\n");
        divider(vin, r1, r2);
    }
    wait_key();
}

int main(int argc, char **argv)
{
    int b[6], i, n, k;
    double v, w, x, vv = 0, ii = 0, rr = 0, pp = 0;
    if (argc > 1) {
        if (!strcmp(argv[1], "code") && argc >= 5) {
            for (n = 0; n + 2 < argc && n < 5; n++)
                if ((b[n] = colour_of(argv[n + 2])) < 0) { printf("circuits: '%s' is not a colour\n", argv[n + 2]); return 1; }
            show_value(b, n);
            return 0;
        }
        if (!strcmp(argv[1], "bands") && argc > 2 && parse(argv[2], &v)) {
            if (!bands_of(v, b)) { printf("circuits: can't show that with bands\n"); return 1; }
            print_bands(b, 4);
            return 0;
        }
        if (!strcmp(argv[1], "ohm")) {
            for (i = 2; i < argc; i++) {
                if (strlen(argv[i]) < 3 || argv[i][1] != '=' || !parse(argv[i] + 2, &v)) continue;
                k = tolower(argv[i][0]);
                if (k == 'v') vv = v; else if (k == 'i') ii = v; else if (k == 'r') rr = v; else if (k == 'p') pp = v;
            }
            return ohm(vv, ii, rr, pp);
        }
        if (!strcmp(argv[1], "led") && argc > 2 && parse(argv[2], &v)) {
            w = 2; x = 20;
            if (argc > 3) parse(argv[3], &w);
            if (argc > 4) parse(argv[4], &x);
            return led(v, w, x);
        }
        if (!strcmp(argv[1], "div") && argc > 4 && parse(argv[2], &v) && parse(argv[3], &w) && parse(argv[4], &x))
            return divider(v, w, x);
        if (!strcmp(argv[1], "div") && argc == 4 && parse(argv[2], &v) && parse(argv[3], &w))
            return divider_find(v, w);
        printf("usage: circuits [code COLOURS | bands VALUE | ohm v=.. i=.. r=.. p=.. | led VS [VF] [MA] | div VIN R1 R2 | div VIN VOUT]\n");
        return 1;
    }
    cursor(0);
    while (1) {
        title("Circuits");
        printf("  1  resistor colour code\n  2  value to colours\n  3  Ohm's law\n  4  LED resistor\n  5  voltage divider\n\n  Esc  quit\n");
        refresh();
        k = getkey();
        if (k == KEY_ESC || k < 0) break;
        if (k == '1') colours_screen();
        else if (k == '2') bands_screen();
        else if (k == '3') ohm_screen();
        else if (k == '4') led_screen();
        else if (k == '5') div_screen();
    }
    cls();
    cursor(1);
    return 0;
}

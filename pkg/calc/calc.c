// calc - a scientific and programmer's calculator.
//   calc            the calculator          calc 2^10 + 1   one answer, at the prompt
// Type an expression and press Enter. x = 5 makes a variable; ans is the
// last answer. Up/Down bring back earlier lines.
//   F1 help   F2 programmer view (hex, binary, octal)   F3 degrees/radians
//   F4 variables   Esc quit
// Variables, the mode and the last 40 lines are kept in /bin/settings/calc.txt.
#include <calc.h>
#include <picocalc.h>

#define SAVE "/bin/settings/calc.txt"
#define NH 40

char hin[NH][80], hout[NH][80];      // what was typed, what came back
int nh, prog, cols, rows;

void save(void)
{
    FILE *f = fopen(SAVE, "w");
    int i;
    if (!f) return;
    fprintf(f, "mode %d %d\n", ce_deg, prog);
    for (i = 0; i < ce_nvars; i++) fprintf(f, "var %s %.17g\n", ce_names[i], ce_vals[i]);
    for (i = 0; i < nh; i++) fprintf(f, "in %s\nout %s\n", hin[i], hout[i]);
    fclose(f);
}

void load(void)
{
    FILE *f = fopen(SAVE, "r");
    char line[100], name[16];
    double v;
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        { char *nl = strchr(line, 10); if (nl) *nl = 0; }
        if (!strncmp(line, "mode ", 5)) sscanf(line + 5, "%d %d", &ce_deg, &prog);
        else if (!strncmp(line, "var ", 4) && sscanf(line + 4, "%15s %lf", name, &v) == 2) ce_set(name, v);
        else if (!strncmp(line, "in ", 3) && nh < NH) snprintf(hin[nh], 80, "%s", line + 3);
        else if (!strncmp(line, "out ", 4) && nh < NH) { snprintf(hout[nh], 80, "%s", line + 4); nh++; }
    }
    fclose(f);
}

void add(char *in, char *out)
{
    if (nh == NH) {
        memmove(hin[0], hin[1], sizeof hin[0] * (NH - 1));
        memmove(hout[0], hout[1], sizeof hout[0] * (NH - 1));
        nh--;
    }
    snprintf(hin[nh], 80, "%s", in);
    snprintf(hout[nh], 80, "%s", out);
    nh++;
}

// the answer as text, with the other bases in programmer view
void answer(double v, char *out, int max)
{
    char d[40], h[40], b[72], o[40];
    ce_format(v, d, sizeof d);
    if (!prog || v != floor(v) || fabs(v) > 9.2e18) { snprintf(out, max, "%s", d); return; }
    ce_base(v, 16, h, sizeof h);
    ce_base(v, 2, b, sizeof b);
    ce_base(v, 8, o, sizeof o);
    snprintf(out, max, "%s  %s  %s  %s", d, h, o, b);
}

void bar(int y, char *s, int fg, int bg)
{
    int i;
    gotoxy(0, y);
    setcolor(fg, bg);
    for (i = 0; i < cols; i++) putchar(i < (int)strlen(s) ? s[i] : ' ');
}

void draw(char *buf, int pos)
{
    int i, y, top = rows - 3, n = nh;
    char t[80];
    snprintf(t, sizeof t, " calc   %s   %s", ce_deg ? "DEG" : "RAD", prog ? "PROG (hex oct bin)" : "");
    bar(0, t, BLACK, CYAN);
    setcolor(WHITE, BLACK);
    // history, newest at the bottom: two rows each
    for (y = 1; y < top; y++) { gotoxy(0, y); for (i = 0; i < cols; i++) putchar(' '); }
    y = top - 2;
    for (i = n - 1; i >= 0 && y >= 1; i--, y -= 2) {
        gotoxy(1, y);
        setcolor(WHITE, BLACK);
        printf("%.*s", cols - 2, hin[i]);
        gotoxy(1, y + 1);
        if (hout[i][0] == '!') setcolor(BRIGHT_RED, BLACK);
        else setcolor(BRIGHT_YELLOW, BLACK);
        {
            int l = (int)strlen(hout[i]);
            if (l > cols - 2) gotoxy(1, y + 1);
            else gotoxy(cols - 1 - l, y + 1);
            printf("%.*s", cols - 2, hout[i]);
        }
    }
    gotoxy(0, top);
    setcolor(BRIGHT_WHITE, BLACK);
    for (i = 0; i < cols; i++) putchar(' ');
    gotoxy(0, top);
    printf("> %.*s", cols - 3, buf);
    bar(rows - 1, " F1 help F2 prog F3 deg/rad F4 vars Esc", BLACK, CYAN);
    gotoxy(2 + pos, top);
    setcolor(BRIGHT_WHITE, BLACK);
}

void help(void)
{
    char *t[] = {
        "calc", "",
        "Type an expression, then Enter.",
        "  2 * (3 + 4)    2^10    5!    7 % 3",
        "  x = 12   then   x / 4   (ans: last)",
        "  0x1F  0b101  0o17   & | ^^ ~ << >>",
        "  2pi  3x  (multiply without a *)", "",
        "Functions: sin cos tan asin acos atan",
        "  atan2 sinh cosh tanh sqrt cbrt exp",
        "  ln log log2 abs floor ceil round int",
        "  frac sign min max hypot mod nCr nPr",
        "  gcd lcm rand()",
        "Constants: pi e phi", "",
        "Up/Down  earlier lines",
        "F2  hex, octal and binary answers",
        "F3  degrees or radians",
        "F4  the variables",
        "Esc quit (everything is kept)", "",
        "any key", 0};
    int i;
    setcolor(WHITE, BLACK);
    cls();
    for (i = 0; t[i]; i++) { gotoxy(1, i); if (!i) setcolor(BRIGHT_YELLOW, BLACK); printf("%s", t[i]); setcolor(WHITE, BLACK); }
    getkey();
}

void vars(void)
{
    int i;
    char v[40];
    setcolor(WHITE, BLACK);
    cls();
    setcolor(BRIGHT_YELLOW, BLACK);
    printf(" Variables\n\n");
    setcolor(WHITE, BLACK);
    if (!ce_nvars) printf(" none yet: x = 5 makes one\n");
    for (i = 0; i < ce_nvars && i < rows - 4; i++) {
        ce_format(ce_vals[i], v, sizeof v);
        printf(" %-12s %s\n", ce_names[i], v);
    }
    printf("\n D clears them, any other key goes back");
    i = getkey();
    if (i == 'd' || i == 'D') ce_nvars = 0;
}

int main(int argc, char **argv)
{
    char buf[80] = "", out[80];
    int pos = 0, k, hp, err, i;
    double v;
    load();
    if (argc > 1) {                     // calc 2+2: one answer, then back to the shell
        buf[0] = 0;
        for (i = 1; i < argc; i++) { strcat(buf, argv[i]); if (i + 1 < argc) strcat(buf, " "); }
        v = ce_eval(buf, &err);
        if (err) { printf("calc: %s\n", ce_error); return 1; }
        answer(v, out, sizeof out);
        printf("%s\n", out);
        ce_set("ans", v);
        save();
        return 0;
    }
    cols = screen_cols();
    rows = screen_rows();
    cursor(1);
    setcolor(WHITE, BLACK);
    cls();
    hp = nh;
    for (;;) {
        draw(buf, pos);
        k = getkey();
        if (k == KEY_ESC) break;
        if (k == KEY_F1) { help(); cls(); continue; }
        if (k == KEY_F2) { prog = !prog; continue; }
        if (k == KEY_F3) { ce_deg = !ce_deg; continue; }
        if (k == KEY_F4) { vars(); cls(); continue; }
        if (k == KEY_UP && hp > 0) { hp--; snprintf(buf, sizeof buf, "%s", hin[hp]); pos = strlen(buf); continue; }
        if (k == KEY_DOWN) {
            if (hp < nh - 1) { hp++; snprintf(buf, sizeof buf, "%s", hin[hp]); }
            else { hp = nh; buf[0] = 0; }
            pos = strlen(buf);
            continue;
        }
        if (k == KEY_LEFT && pos > 0) { pos--; continue; }
        if (k == KEY_RIGHT && pos < (int)strlen(buf)) { pos++; continue; }
        if (k == KEY_HOME) { pos = 0; continue; }
        if (k == KEY_END) { pos = strlen(buf); continue; }
        if (k == KEY_BACKSPACE && pos > 0) { memmove(buf + pos - 1, buf + pos, strlen(buf + pos) + 1); pos--; continue; }
        if (k == KEY_DEL && pos < (int)strlen(buf)) { memmove(buf + pos, buf + pos + 1, strlen(buf + pos)); continue; }
        if (k == KEY_ENTER || k == 13) {
            if (!buf[0]) {                      // Enter on an empty line: the last one again
                if (!nh) continue;
                snprintf(buf, sizeof buf, "%s", hin[nh - 1]);
            }
            v = ce_eval(buf, &err);
            if (err) snprintf(out, sizeof out, "! %s", ce_error);
            else { answer(v, out, sizeof out); ce_set("ans", v); }
            add(buf, out);
            hp = nh;
            buf[0] = 0;
            pos = 0;
            continue;
        }
        // an operator first on an empty line works on the last answer: + 2 means ans + 2
        if (!buf[0] && nh && strchr("+*/^%&|", k) && k) { strcpy(buf, "ans"); pos = 3; }
        if (k >= 32 && k < 127 && strlen(buf) < sizeof buf - 1) {
            memmove(buf + pos + 1, buf + pos, strlen(buf + pos) + 1);
            buf[pos++] = (char)k;
        }
    }
    save();
    setcolor(WHITE, BLACK);
    cls();
    return 0;
}

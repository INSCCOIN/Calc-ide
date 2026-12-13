// scope - a slow oscilloscope and logic analyser, drawn with gfx.
//
//   scope          the live screen
//   scope -1       take one capture and print what it measured
//
// The analog channel is GP28 (0 to 3.3 V - never more). The four logic
// channels are the pins in settings (Package: scope; GP2, GP3, GP20,
// GP21 to start with). GP0-5, 8, 9 and 20-22 are free on the PicoCalc.
//
// Keys:  Left/Right  time per sample      Up/Down  trigger level
//        T  trigger: off, rising, falling  C  trigger on A or logic 1
//        A  analog on/off   1-4  a logic channel on/off
//        Space  hold (freeze)   S  save the capture as /files/scope.csv
//        Esc  quit
#include <gfx.h>
#define CFG "/bin/settings/scope.cfg"
#define MAXW 320

int tbs[9] = {0, 1, 2, 5, 10, 20, 50, 100, 200};   // ms per sample; 0 = as fast as it can
int tb = 4;
int pins[4] = {2, 3, 20, 21}, pull = GPIO_PULLDOWN;
int on_a = 1, on_d[4] = {1, 1, 0, 0};
int trig = 1, trig_src = 0, level = 2048, hold;
short av[MAXW];
char dv[MAXW];                  // bit i = logic channel i
int n, head;                    // samples kept; next slot (roll mode)
int W, H, TOP, PH;              // screen, plot area
float rate;                     // samples a second (measured)
int fast_us;                    // how long one sample took, in microseconds (fast mode)

void load(void)
{
    char line[60], k[16], v[16];
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "%15s %15s", k, v) == 2) {
            if (k[0] == 'd' && k[1] >= '1' && k[1] <= '4' && !k[2]) pins[k[1] - '1'] = atoi(v);
            else if (!strcmp(k, "pull")) pull = !strcmp(v, "up") ? GPIO_PULLUP : !strcmp(v, "none") ? GPIO_IN : GPIO_PULLDOWN;
        }
    fclose(f);
}

void sample(int i)
{
    int d = 0, j;
    av[i] = on_a ? adc_read(28) : 0;
    for (j = 0; j < 4; j++) if (on_d[j] && gpio_read(pins[j]) > 0) d |= 1 << j;
    dv[i] = d;
}

int trig_val(void)
{
    if (trig_src == 0) return adc_read(28);
    return gpio_read(pins[0]) > 0 ? 4095 : 0;
}

// wait (up to 300 ms) for the signal to cross the level the right way
void wait_trigger(void)
{
    int end = millis() + 300, prev = trig_val(), v, lv = trig_src ? 2048 : level;
    if (!trig) return;
    while (millis() - end < 0) {
        v = trig_val();
        if (trig == 1 && prev < lv && v >= lv) return;
        if (trig == 2 && prev > lv && v <= lv) return;
        prev = v;
    }
}

// fast time bases: one whole screen at a time
void capture(void)
{
    int i, t0, next, ms = tbs[tb];
    wait_trigger();
    t0 = millis();
    next = t0;
    for (i = 0; i < W; i++) {
        if (ms) { while (millis() - next < 0) ; next += ms; }
        sample(i);
    }
    n = W;
    head = 0;
    i = millis() - t0;
    rate = ms ? 1000.0 / ms : (i > 0 ? W * 1000.0 / i : W * 1000.0);
}

// slow time bases: roll, a sample at a time
int next_due;
void roll(void)
{
    int ms = tbs[tb], k = 0;
    if (millis() - next_due < 0) return;
    if (millis() - next_due > ms * 20) next_due = millis();    // fell behind (held, saved)
    while (millis() - next_due >= 0 && k < 64) {
        sample(head);
        head = (head + 1) % W;
        if (n < W) n++;
        next_due += ms;
        k++;
    }
    rate = 1000.0 / ms;
}

int at(int i) { return n < W ? i : (head + i) % W; }       // the i-th oldest sample

void measure(float *vmin, float *vmax, float *vavg, float *hz, float *dhz)
{
    int i, lo = 4095, hi = 0, sum = 0, mid, up = 0, first = -1, last = -1, prev, v, dup = 0, df = -1, dl = -1, d, pd;
    *hz = 0; *dhz = 0;
    if (!n) { *vmin = *vmax = *vavg = 0; return; }
    for (i = 0; i < n; i++) { v = av[at(i)]; if (v < lo) lo = v; if (v > hi) hi = v; sum += v; }
    *vmin = lo * 3.3 / 4095; *vmax = hi * 3.3 / 4095; *vavg = sum * 3.3 / 4095 / n;
    mid = (lo + hi) / 2;
    prev = av[at(0)];
    pd = dv[at(0)] & 1;
    for (i = 1; i < n; i++) {
        v = av[at(i)];
        if (hi - lo > 80 && prev < mid && v >= mid) { if (first < 0) first = i; last = i; up++; }
        prev = v;
        d = dv[at(i)] & 1;
        if (!pd && d) { if (df < 0) df = i; dl = i; dup++; }
        pd = d;
    }
    if (up > 1 && last > first) *hz = (up - 1) * rate / (last - first);
    if (dup > 1 && dl > df) *dhz = (dup - 1) * rate / (dl - df);
}

char *tb_name(void)
{
    static char s[16];
    if (!tbs[tb]) sprintf(s, "MAX %.0f/S", rate);
    else sprintf(s, "%dMS/PT", tbs[tb]);
    return s;
}

void draw(void)
{
    int i, j, x, y, py = 0, lanes = 0, lane_h, ly, c;
    char s[64];
    float lo, hi, avg, hz, dhz;
    int dcol[4] = {G_LGREEN, G_LCYAN, G_PINK, G_LRED};
    g_clear(G_BLACK);
    for (j = 0; j < 4; j++) if (on_d[j]) lanes++;
    lane_h = lanes ? (H >= 300 ? 24 : 14) : 0;
    PH = H - TOP - 14 - lanes * lane_h;
    if (!on_a) PH = 0;
    // the grid: 8 x 4 squares; 1 V lines on the analog part
    for (i = 0; i <= 8; i++) g_vline(i * (W - 1) / 8, TOP, H - TOP - 14, G_DARKGRAY);
    if (on_a) {
        for (i = 0; i <= 3; i++) { y = TOP + PH - 1 - i * (PH - 1) * 1000 / 3300; g_hline(0, y, W, G_DARKGRAY); g_printf(1, y - 6 < TOP ? y + 1 : y - 6, G_GRAY, "%dV", i); }
        if (trig && !trig_src && tbs[tb] < 10) g_hline(W - 6, TOP + PH - 1 - level * (PH - 1) / 4095, 6, G_YELLOW);
        for (i = 0; i < n; i++) {
            y = TOP + PH - 1 - av[at(i)] * (PH - 1) / 4095;
            if (i) g_line(i - 1, py, i, y, G_YELLOW);
            py = y;
        }
    }
    ly = TOP + PH + 2;
    for (j = 0; j < 4; j++) {
        if (!on_d[j]) continue;
        c = dcol[j];
        g_printf(1, ly + 1, c, "%d", j + 1);
        for (i = 0; i < n; i++) {
            y = (dv[at(i)] >> j & 1) ? ly + 1 : ly + lane_h - 4;
            if (i && py != y) g_vline(i, py < y ? py : y, abs(py - y) + 1, c);
            g_pset(i, y, c);
            py = y;
        }
        ly += lane_h;
    }
    measure(&lo, &hi, &avg, &hz, &dhz);
    if (tbs[tb] >= 10) sprintf(s, "SCOPE %s ROLL %s", tb_name(), hold ? "HOLD" : "");
    else sprintf(s, "SCOPE %s TRIG %s%s %s", tb_name(), trig == 0 ? "OFF" : trig == 1 ? "UP" : "DOWN",
                 trig ? (trig_src ? " ON 1" : " ON A") : "", hold ? "HOLD" : "");
    g_text(1, 1, s, G_WHITE);
    if (on_a) {
        sprintf(s, "A %.2f-%.2fV AVG %.2fV", lo, hi, avg);
        if (hz > 0) sprintf(s + strlen(s), " %.1fHZ", hz);
    } else s[0] = 0;
    if (on_d[0] && dhz > 0) sprintf(s + strlen(s), "  1: %.1fHZ", dhz);
    g_text(1, H - 12, s, G_LCYAN);
    g_text(1, H - 6, "ARROWS TIME/LEVEL T TRIG A 1-4 SPACE HOLD S SAVE", G_GRAY);
}

void save(void)
{
    FILE *f;
    int i, j;
    mkdir("/files");
    if (!(f = fopen("/files/scope.csv", "w"))) return;
    fprintf(f, "ms,volts,d1,d2,d3,d4\n");
    for (i = 0; i < n; i++) {
        fprintf(f, "%.2f,%.3f", i * 1000.0 / rate, av[at(i)] * 3.3 / 4095);
        for (j = 0; j < 4; j++) fprintf(f, ",%d", dv[at(i)] >> j & 1);
        fprintf(f, "\n");
    }
    fclose(f);
}

void setup_pins(void)
{
    int j;
    for (j = 0; j < 4; j++) if (on_d[j] && gpio_mode(pins[j], pull) < 0) on_d[j] = 0;
}

int main(int argc, char **argv)
{
    char ram[16];
    int k, j, saved = 0;
    float lo, hi, avg, hz, dhz;
    load();
    setup_pins();
    if (adc_read(28) < 0) on_a = 0;
    if (argc > 1 && !strcmp(argv[1], "-1")) {
        W = 320;
        tb = 4;
        for (j = 0; j < W; j++) { sample(j); delay(tbs[tb]); }
        n = W; rate = 100;
        measure(&lo, &hi, &avg, &hz, &dhz);
        printf("analog GP28: %.2f to %.2f V, average %.2f V", lo, hi, avg);
        if (hz > 0) printf(", about %.1f Hz", hz);
        printf("\n");
        for (j = 0; j < 4; j++) if (on_d[j]) printf("logic %d on GP%d: %s\n", j + 1, pins[j], dv[0] >> j & 1 ? "high" : "low");
        return 0;
    }
    sysinfo("ram_total", ram, sizeof ram);
    if (atoi(ram) > 400) g_init(320, 320, 1);
    else g_init(160, 160, 2);
    W = g_w; H = g_h; TOP = 8;
    next_due = millis();
    while (1) {
        k = inkey();
        if (k == KEY_ESC) break;
        if (k == KEY_LEFT && tb > 0) { tb--; n = 0; head = 0; }
        else if (k == KEY_RIGHT && tb < 8) { tb++; n = 0; head = 0; next_due = millis(); }
        else if (k == KEY_UP) level = level + 205 > 4095 ? 4095 : level + 205;
        else if (k == KEY_DOWN) level = level - 205 < 0 ? 0 : level - 205;
        else if (k == 't' || k == 'T') trig = (trig + 1) % 3;
        else if (k == 'c' || k == 'C') trig_src = !trig_src;
        else if (k == 'a' || k == 'A') on_a = adc_read(28) >= 0 && !on_a;
        else if (k >= '1' && k <= '4') { j = k - '1'; on_d[j] = !on_d[j]; setup_pins(); }
        else if (k == ' ') hold = !hold;
        else if (k == 's' || k == 'S') { save(); saved = millis() + 1500; }
        if (!hold) {
            if (tbs[tb] >= 10) roll(); else capture();
        }
        draw();
        if (saved && millis() - saved < 0) g_text(W - 90, 1, "SAVED SCOPE.CSV", G_LGREEN);
        g_frame(20);
    }
    cls();
    return 0;
}

// sensors - what is wired to the I2C pins, read live.
//
//   sensors              the parts found and their readings, every second
//   sensors -1           print them once
//   sensors rtc set      set the clock module from the PicoCalc's time
//   sensors oled TEXT    show TEXT on a small OLED screen
//
// The pins are in settings (System: I2C SDA pin, I2C SCL pin).
// sensors.h has the functions, for your own programs.
#include <sensors.h>

char *days[8] = {"?", "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
int oled;          // the OLED's address, or 0

void show(int clear)
{
    int a, v[7], n = 0, y = 2;
    float t;
    char s[40];
    if (clear) { gotoxy(0, 2); }
    oled = sn_found(0x3C) ? 0x3C : sn_found(0x3D) ? 0x3D : 0;
    for (a = 0x48; a <= 0x4F; a++)
        if (sn_found(a)) {
            t = tmp_read(a);
            printf("  0x%02x  thermometer   %6.2f C  %6.1f F     \n", a, t, t * 9 / 5 + 32);
            if (oled) { sprintf(s, "%.1f C", t); oled_text(0, y, s); y += 10; }
            n++;
        }
    for (a = 0x18; a <= 0x1F; a++)
        if (sn_found(a)) {
            t = mcp9808_read(a);
            printf("  0x%02x  MCP9808       %6.2f C               \n", a, t);
            n++;
        }
    if (sn_found(0x68) && rtc_read(v)) {
        printf("  0x68  clock         %s %04d-%02d-%02d %02d:%02d:%02d\n", days[v[6] & 7], v[0], v[1], v[2], v[3], v[4], v[5]);
        t = rtc_temp();
        if (t > -100 && t != 0) printf("                      %6.2f C (inside the clock)\n", t);
        if (oled) { sprintf(s, "%02d:%02d:%02d", v[3], v[4], v[5]); oled_text(0, y, s); y += 10; }
        n++;
    }
    if (oled) { printf("  0x%02x  OLED screen   (showing these)\n", oled); n++; }
    if (!n) printf("  nothing found - check the wiring, or try: i2c scan\n");
    printf("                                              \n");
}

int main(int argc, char **argv)
{
    int v[8], k;
    if (!sn_begin()) {
        printf("sensors: the I2C pins in settings can't be used\n");
        printf("SDA must be GP0, 4, 8 ... 28 and SCL the pin after it\n");
        return 1;
    }
    if (argc > 2 && !strcmp(argv[1], "rtc") && !strcmp(argv[2], "set")) {
        if (!date_now(v)) { printf("the PicoCalc's time isn't set (date set, or join Wi-Fi)\n"); return 1; }
        if (!sn_found(0x68) || !rtc_write(v)) { printf("no clock module at 0x68\n"); return 1; }
        printf("clock set to %04d-%02d-%02d %02d:%02d:%02d\n", v[0], v[1], v[2], v[3], v[4], v[5]);
        sn_end();
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "oled")) {
        int i, y = 0;
        if (!oled_begin(sn_found(0x3C) ? 0x3C : 0x3D, 64)) { printf("no OLED at 0x3C or 0x3D\n"); return 1; }
        for (i = 2; i < argc; i++) { oled_text(0, y, argv[i]); y += 10; }
        oled_show();
        printf("shown\n");
        sn_end();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "-1")) {
        show(0);
        sn_end();
        return 0;
    }
    if (argc > 1) { printf("usage: sensors [-1] | sensors rtc set | sensors oled TEXT...\n"); return 1; }
    cls();
    cursor(0);
    printf("Sensors on the I2C pins  (any key quits)\n\n");
    if (sn_found(0x3C)) oled_begin(0x3C, 64);
    else if (sn_found(0x3D)) oled_begin(0x3D, 64);
    while (1) {
        if (oled) oled_clear();
        show(1);
        if (oled) oled_show();
        refresh();
        for (k = 0; k < 10 && !kbhit(); k++) delay(100);
        if (kbhit()) break;
    }
    getkey();
    sn_end();
    cursor(1);
    cls();
    return 0;
}

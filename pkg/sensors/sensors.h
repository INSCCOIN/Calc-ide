/* sensors.h - small libraries for common I2C parts.   #include <sensors.h>
 *
 * The bus is on the pins in the settings (System page: I2C SDA pin,
 * I2C SCL pin; GP4 and GP5 to start with). Wire the part's SDA, SCL,
 * 3.3 V and GND, then:
 *
 *   sn_begin()                      open the bus (0 if the pins can't be used)
 *   sn_found(addr)                  1 if something answers at addr
 *   sn_reg_read(addr, reg, buf, n)  read n bytes starting at register reg
 *   sn_reg_write(addr, reg, v)      write one byte to register reg
 *
 * Thermometers: TMP102, LM75, MCP9808 (0x48-0x4F; MCP9808 at 0x18-0x1F)
 *   float t = tmp_read(0x48);       degrees C, or -999 if nothing answers
 *   float t = mcp9808_read(0x18);
 *
 * Real-time clocks: DS3231, DS1307 (0x68)
 *   int v[7]; rtc_read(v);          v = year, month, day, hour, min, sec, weekday 1-7
 *   rtc_write(v);                   set it (weekday is worked out for you)
 *   float t = rtc_temp();           the DS3231's own thermometer
 *
 * Small OLED screens: SSD1306 or SH1106, 128x64 or 128x32 (0x3C)
 *   oled_begin(0x3C, 64);           64 rows (or 32); 1 if it answered
 *   oled_clear(); oled_pixel(x, y, 1); oled_line(...); oled_rect(...);
 *   oled_text(x, y, "Hello");       5x8 letters, y in pixels
 *   oled_show();                    send the picture to the screen
 *   oled_contrast(0..255); oled_off(); oled_on();
 *   oled_sh1106 = 1;                for SH1106 screens (1.3 inch ones)
 *
 * sn_end() closes the bus. The `sensors` command shows what is wired
 * up, and `i2c scan` lists every address that answers.
 */
#ifndef SENSORS_H
#define SENSORS_H

int sn_begin(void) { return i2c_open(0); }
void sn_end(void) { i2c_close(); }
int sn_found(int addr) { return i2c_write(addr, 0, 0, 0) >= 0; }

int sn_reg_read(int addr, int reg, char *buf, int n)
{
    char r[1];
    r[0] = reg;
    if (i2c_write(addr, r, 1, 1) < 0) return -1;
    return i2c_read(addr, buf, n);
}

int sn_reg_write(int addr, int reg, int v)
{
    char b[2];
    b[0] = reg; b[1] = v;
    return i2c_write(addr, b, 2, 0);
}

/* ---- thermometers ---- */

float tmp_read(int addr)            /* TMP102 / LM75: 12 bits, 1/16 degree */
{
    char b[2];
    int v;
    if (sn_reg_read(addr, 0, b, 2) != 2) return -999;
    v = ((b[0] & 255) << 4) | ((b[1] & 255) >> 4);
    if (v & 0x800) v -= 4096;
    return v / 16.0;
}

float mcp9808_read(int addr)
{
    char b[2];
    int v;
    if (sn_reg_read(addr, 5, b, 2) != 2) return -999;
    v = ((b[0] & 15) << 8) | (b[1] & 255);
    if (b[0] & 16) v -= 4096;
    return v / 16.0;
}

/* ---- real-time clocks ---- */

int sn__bcd(int b) { return (b >> 4 & 15) * 10 + (b & 15); }
int sn__tobcd(int v) { return (v / 10) << 4 | (v % 10); }

int rtc_read(int *v)
{
    char b[7];
    if (sn_reg_read(0x68, 0, b, 7) != 7) return 0;
    v[5] = sn__bcd(b[0] & 0x7F);
    v[4] = sn__bcd(b[1] & 0x7F);
    v[3] = sn__bcd(b[2] & 0x3F);
    v[6] = b[3] & 7;
    v[2] = sn__bcd(b[4] & 0x3F);
    v[1] = sn__bcd(b[5] & 0x1F);
    v[0] = 2000 + sn__bcd(b[6] & 255);
    return 1;
}

int rtc_write(int *v)
{
    char b[8];
    int y = v[0], m = v[1], d = v[2], w;
    if (m < 3) { m += 12; y--; }
    w = (d + 13 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400) % 7;   /* 0 = Saturday */
    w = (w + 6) % 7 + 1;                                              /* 1 = Sunday */
    b[0] = 0;
    b[1] = sn__tobcd(v[5]); b[2] = sn__tobcd(v[4]); b[3] = sn__tobcd(v[3]);
    b[4] = w; b[5] = sn__tobcd(v[2]); b[6] = sn__tobcd(v[1]); b[7] = sn__tobcd(v[0] % 100);
    return i2c_write(0x68, b, 8, 0) == 8;
}

float rtc_temp(void)
{
    char b[2];
    if (sn_reg_read(0x68, 0x11, b, 2) != 2) return -999;
    return b[0] + ((b[1] & 255) >> 6) * 0.25;
}

/* ---- SSD1306 / SH1106 OLED screens ---- */

int oled_addr = 0x3C, oled_rows = 64, oled_sh1106;
char oled_buf[1024];

static char sn__font[475] = {
    0,0,0,0,0,0,0,94,0,0,0,14,0,14,0,20,127,20,127,
    20,4,42,127,42,16,0,22,8,52,0,54,73,54,64,0,0,0,14,
    0,0,0,60,66,0,0,0,66,60,0,0,84,56,56,84,0,16,16,
    124,16,16,0,128,96,32,0,16,16,16,16,0,0,64,224,64,0,96,
    16,8,6,0,0,60,74,60,0,0,68,126,64,0,100,82,82,76,0,
    34,74,78,50,0,24,20,126,16,0,46,74,74,50,0,60,74,74,48,
    0,2,98,26,6,0,52,74,74,52,0,12,82,82,60,0,0,108,108,
    0,0,0,128,108,44,0,0,24,36,66,0,40,40,40,40,0,0,66,
    36,24,0,0,4,82,12,0,60,66,153,165,30,124,18,18,124,0,126,
    74,74,52,0,60,66,66,36,0,126,66,66,60,0,126,74,74,66,0,
    126,10,10,2,0,60,66,82,52,0,126,8,8,126,0,0,66,126,66,
    0,32,66,62,2,0,126,8,52,66,0,126,64,64,64,0,126,12,12,
    126,0,126,12,56,126,0,60,66,66,60,0,126,18,18,12,0,60,82,
    98,188,0,126,18,18,108,0,36,74,82,36,0,0,2,126,2,0,62,
    64,64,62,0,30,96,96,30,0,126,48,48,126,0,102,24,24,102,0,
    6,8,112,8,6,98,82,74,70,0,0,126,66,66,0,6,8,16,96,
    0,0,66,66,126,0,0,4,2,4,0,128,128,128,128,0,0,2,4,
    0,0,48,72,72,120,0,126,72,72,48,0,0,48,72,72,0,48,72,
    72,126,0,48,104,88,16,0,16,124,18,4,0,16,168,168,112,0,126,
    8,8,112,0,0,72,122,64,0,0,64,128,122,0,126,16,16,104,0,
    0,66,126,64,0,120,8,112,8,112,120,8,8,112,0,48,72,72,48,
    0,248,40,40,16,0,16,40,40,248,0,120,16,8,16,0,0,80,88,
    40,0,8,62,72,32,0,56,64,64,120,0,0,56,64,56,0,56,64,
    48,64,56,72,48,48,72,0,88,160,160,120,0,72,104,88,72,0,8,
    42,85,65,0,0,0,126,0,0,65,85,42,8,0,4,2,4,2,0
};

void oled__cmd(int c)
{
    char b[2];
    b[0] = 0; b[1] = c;
    i2c_write(oled_addr, b, 2, 0);
}

int oled_begin(int addr, int rows)
{
    int i;
    static int init[23] = { 0xAE, 0xD5, 0x80, 0xA8, 63, 0xD3, 0, 0x40, 0x8D, 0x14, 0x20, 0,
                            0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4 };
    oled_addr = addr;
    oled_rows = rows == 32 ? 32 : 64;
    if (!sn_found(addr)) return 0;
    init[4] = oled_rows - 1;
    init[15] = oled_rows == 32 ? 0x02 : 0x12;
    for (i = 0; i < 23; i++) oled__cmd(init[i]);
    oled__cmd(0xA6);
    oled__cmd(0xAF);
    memset(oled_buf, 0, 1024);
    return 1;
}

void oled_clear(void) { memset(oled_buf, 0, 1024); }
void oled_contrast(int c) { oled__cmd(0x81); oled__cmd(c & 255); }
void oled_off(void) { oled__cmd(0xAE); }
void oled_on(void) { oled__cmd(0xAF); }

void oled_pixel(int x, int y, int on)
{
    int i;
    if (x < 0 || x > 127 || y < 0 || y >= oled_rows) return;
    i = (y >> 3) * 128 + x;
    if (on) oled_buf[i] = oled_buf[i] | (1 << (y & 7));
    else oled_buf[i] = oled_buf[i] & ~(1 << (y & 7));
}

void oled_line(int x0, int y0, int x1, int y1, int on)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, e2;
    while (1) {
        oled_pixel(x0, y0, on);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

void oled_rect(int x, int y, int w, int h, int on, int fill)
{
    int i, j;
    if (fill) { for (j = 0; j < h; j++) for (i = 0; i < w; i++) oled_pixel(x + i, y + j, on); return; }
    oled_line(x, y, x + w - 1, y, on); oled_line(x, y + h - 1, x + w - 1, y + h - 1, on);
    oled_line(x, y, x, y + h - 1, on); oled_line(x + w - 1, y, x + w - 1, y + h - 1, on);
}

int oled_text(int x, int y, char *s)    /* returns the x after the text */
{
    int i, j, k, b;
    for (; *s; s++) {
        k = (*s & 255) - 32;
        if (k < 0 || k > 94) k = 31;    /* '?' */
        for (i = 0; i < 5; i++) {
            b = sn__font[k * 5 + i] & 255;
            for (j = 0; j < 8; j++) if (b >> j & 1) oled_pixel(x + i, y + j, 1);
        }
        x += 6;
    }
    return x;
}

void oled_show(void)
{
    char b[129];
    int p, i;
    for (p = 0; p < oled_rows / 8; p++) {
        if (oled_sh1106) { oled__cmd(0xB0 + p); oled__cmd(0x02); oled__cmd(0x10); }
        else { oled__cmd(0x21); oled__cmd(0); oled__cmd(127); oled__cmd(0x22); oled__cmd(p); oled__cmd(p); }
        b[0] = 0x40;
        for (i = 0; i < 128; i++) b[i + 1] = oled_buf[p * 128 + i];
        i2c_write(oled_addr, b, 129, 0);
    }
}

#endif

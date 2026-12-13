/* hal_picocalc.c - CalcIDE on the ClockworkPi PicoCalc (RP2350 or RP2040).
 *
 * Display: 32 rows of 10 pixels; each row is rendered into one 320x10 line
 * buffer (6.4 KB) and sent in a single SPI transaction. 40 columns use the
 * 8x10 font, 64 columns the 5x10 font, so both fill the 320-pixel line.
 *
 * Input comes from the keyboard controller and, at the same time, from the
 * USB serial port (with VT100 escape sequences decoded), so the machine can
 * be driven from a PC terminal. All console output is mirrored to USB.
 */
#include "hal.h"
#include "picocalc.h"
#include "config.h"
#include "shell.h"
#include "console.h"
#include "net.h"

#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/structs/rosc.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"
#include "hardware/pwm.h"
#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/gpio.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>

extern const unsigned char font_8x10[256][10];
extern const unsigned char font_5x10[256][10];

static int font_sel;
static uint16_t linebuf[LCD_W * 10];
static int esc_boot;                 /* Esc held at power-on: safe mode */

/* ------------------------------------------------------------------ */
/* time                                                                */
/* ------------------------------------------------------------------ */

uint32_t hal_millis(void) { return to_ms_since_boot(get_absolute_time()); }
uint64_t hal_micros(void) { return to_us_since_boot(get_absolute_time()); }
static int trial_on;                     /* the watchdog is counting a trial boot */
volatile uint32_t hal_idle_ms;

/* the ring oscillator's random bit, mixed with the timer */
uint32_t hal_random32(void)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < 32; i++) {
        busy_wait_us_32(1);
        v = (v << 1) ^ (rosc_hw->randombit & 1u) ^ (time_us_32() & 1u);
    }
    return v ^ (time_us_32() * 2654435761u);
}          /* time spent waiting (top's CPU use) */

void hal_sleep_ms(int ms)
{
    if (trial_on) watchdog_update();     /* waiting is not hanging */
    if (ms > 0) { sleep_ms((uint32_t)ms); hal_idle_ms += (uint32_t)ms; }
    if (trial_on) watchdog_update();
}

/* ------------------------------------------------------------------ */
/* display                                                             */
/* ------------------------------------------------------------------ */

static LcdCfg lcd_cfg(void)
{
    LcdCfg c;
    c.bits18 = g_conf.lcd_bits == 18;
    c.madctl = g_conf.lcd_madctl;
    c.invert = g_conf.lcd_invert;
    c.spi_mhz = 0;
    return c;
}

void hal_set_font(int f) { font_sel = f ? 1 : 0; }

void hal_draw_row(int row, const cell_t *cells, int cols, int cursor_col, int style)
{
    const unsigned char (*font)[10] = (cols >= 64) ? font_5x10 : font_8x10;
    int cw = (cols >= 64) ? 5 : 8, c, y, x;
    if (row < 0 || row >= CON_ROWS) return;
    for (c = 0; c < cols; c++) {
        int ch = cells[c] & 0xFF, a = cells[c] >> 8;
        uint16_t fg = con_palette[a & 15], bg = con_palette[(a >> 4) & 15];
        const unsigned char *g = font[ch];
        int is_cur = (c == cursor_col);
        if (is_cur && style == 1) { uint16_t t = fg; fg = bg; bg = t; }
        for (y = 0; y < 10; y++) {
            unsigned bits = g[y];
            uint16_t *o = &linebuf[y * LCD_W + c * cw];
            if (is_cur && style == 0 && y >= 8) bits = 0xFF;
            for (x = 0; x < cw; x++) o[x] = (bits >> x) & 1 ? fg : bg;
        }
    }
    lcd_window(0, row * 10, LCD_W, 10);
    lcd_blit(linebuf, LCD_W * 10);
}

void hal_pixel(int x, int y, uint16_t c)
{
    if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H) return;
    lcd_window(x, y, 1, 1);
    lcd_blit(&c, 1);
}

void hal_fill(int x, int y, int w, int h, uint16_t c) { lcd_fill(x, y, w, h, c); }

void hal_line(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int e = dx + dy, guard = 0;
    for (;;) {
        hal_pixel(x0, y0, c);
        if ((x0 == x1 && y0 == y1) || ++guard > 2000) break;
        {
            int e2 = 2 * e;
            if (e2 >= dy) { e += dy; x0 += sx; }
            if (e2 <= dx) { e += dx; y0 += sy; }
        }
    }
}

/* ------------------------------------------------------------------ */
/* USB serial                                                          */
/* ------------------------------------------------------------------ */

void hal_serial_write(const char *s, int n)
{
    if (n > 0) stdio_put_string(s, n, false, false);
}

int hal_usb_getc(int timeout_ms)
{
    int c = getchar_timeout_us(timeout_ms > 0 ? (uint32_t)timeout_ms * 1000u : 0);
    return c < 0 ? -1 : (c & 0xFF);
}

void hal_usb_write(const void *buf, int n)
{
    const char *p = (const char *)buf;
    while (n > 0) {
        int k = n > 256 ? 256 : n;
        stdio_put_string(p, k, false, false);
        stdio_flush();
        p += k;
        n -= k;
    }
}

/* VT100 decoding of serial input */
static int ser_peek(uint32_t wait_us)
{
    int c = getchar_timeout_us(wait_us);
    return c == PICO_ERROR_TIMEOUT ? -1 : c;
}

static int serial_key(void)
{
    int c = ser_peek(0), d, e, n;
    if (c < 0) return -1;
    if (c == '\r') return '\n';
    if (c == 127) return '\b';
    if (c != 27) return c;
    d = ser_peek(20000);
    if (d < 0) return KEY_ESC;
    if (d == 'O') {
        e = ser_peek(20000);
        if (e >= 'P' && e <= 'S') return KEY_F1 + (e - 'P');
        return KEY_ESC;
    }
    if (d != '[') return KEY_ESC;
    e = ser_peek(20000);
    switch (e) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return KEY_RIGHT;
    case 'D': return KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    }
    if (e < '0' || e > '9') return KEY_ESC;
    n = e - '0';
    while ((e = ser_peek(20000)) >= '0' && e <= '9') n = n * 10 + (e - '0');
    if (e != '~') return -1;
    switch (n) {
    case 1: case 7: return KEY_HOME;
    case 2: return KEY_INS;
    case 3: return KEY_DEL;
    case 4: case 8: return KEY_END;
    case 5: return KEY_PGUP;
    case 6: return KEY_PGDN;
    case 11: case 12: case 13: case 14: case 15: return KEY_F1 + (n == 15 ? 4 : n - 11);
    case 17: case 18: case 19: case 20: case 21: return KEY_F6 + (n - 17);
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* keyboard                                                            */
/* ------------------------------------------------------------------ */

static uint32_t last_kbd_us;

int hal_key(void)
{
    int k = serial_key();
    uint64_t now;
    if (k >= 0) return k;
    /* the I2C controller is slow; do not hammer it */
    now = hal_micros();
    if ((uint32_t)now - last_kbd_us < 4000) return -1;
    last_kbd_us = (uint32_t)now;
    k = kbd_poll();
    return k ? k : -1;
}

int kbd_is_down(int key);
int hal_key_down(int key) { return kbd_is_down(key); }

/* everything the keyboard controller has, releases included (keydown) */
int hal_key_drain(int (*is_break)(int key), void (*queue)(int key))
{
    int k, guard = 0;
    while ((k = serial_key()) >= 0 && guard++ < 16) { if (is_break(k)) return 1; queue(k); }
    last_kbd_us = (uint32_t)hal_micros();
    while ((k = kbd_poll()) != 0 && guard++ < 32) { if (is_break(k)) return 1; queue(k); }
    return 0;
}

int hal_kbd_key(void)
{
    uint64_t now = hal_micros();
    int k;
    if ((uint32_t)now - last_kbd_us < 4000) return -1;
    last_kbd_us = (uint32_t)now;
    k = kbd_poll();
    return k ? k : -1;
}

int hal_poll_break(int (*is_break)(int key), void (*queue)(int key))
{
    int k, guard = 0;
    while ((k = hal_key()) >= 0 && guard++ < 16) {
        if (is_break(k)) return 1;
        queue(k);
    }
    return 0;
}

void hal_blit(int x, int y, int w, int h, const uint16_t *px)
{
    if (w <= 0 || h <= 0) return;
    lcd_window(x, y, w, h);
    lcd_blit(px, w * h);
}

int hal_modifiers(void) { return kbd_modifiers(); }

/* ------------------------------------------------------------------ */
/* sound: GP26 (left) and GP27 (right)                                */
/* ------------------------------------------------------------------ */

#define SND_L 26
#define SND_R 27

static int snd_ready;

void hal_tone_off(void)
{
    if (!snd_ready) return;
    pwm_set_enabled(pwm_gpio_to_slice_num(SND_L), false);
    pwm_set_enabled(pwm_gpio_to_slice_num(SND_R), false);
}

void hal_tone(int hz, int ms)
{
    uint slice_l, slice_r;
    uint32_t clk, div_q4, top, level;
    if (hz <= 0) { hal_tone_off(); if (ms > 0) sleep_ms((uint32_t)ms); return; }
    if (hz < 20) hz = 20;
    if (hz > 20000) hz = 20000;
    if (!snd_ready) {
        gpio_set_function(SND_L, GPIO_FUNC_PWM);
        gpio_set_function(SND_R, GPIO_FUNC_PWM);
        snd_ready = 1;
    }
    clk = (uint32_t)clock_get_hz(clk_sys);
    div_q4 = (uint32_t)(((uint64_t)clk * 16) / ((uint64_t)hz * 65536u)) + 1;
    if (div_q4 < 16) div_q4 = 16;
    if (div_q4 > 255 * 16 + 15) div_q4 = 255 * 16 + 15;
    top = (uint32_t)(((uint64_t)clk * 16) / ((uint64_t)hz * div_q4));
    if (top < 2) top = 2;
    if (top > 65535) top = 65535;
    level = top / 2 * (uint32_t)(g_conf.volume > 0 ? g_conf.volume : 1) / 100u;
    if (level < 1) level = 1;
    slice_l = pwm_gpio_to_slice_num(SND_L);
    slice_r = pwm_gpio_to_slice_num(SND_R);
    pwm_set_clkdiv_int_frac(slice_l, (uint8_t)(div_q4 >> 4), div_q4 & 15);
    pwm_set_clkdiv_int_frac(slice_r, (uint8_t)(div_q4 >> 4), div_q4 & 15);
    pwm_set_wrap(slice_l, (uint16_t)top);
    pwm_set_wrap(slice_r, (uint16_t)top);
    pwm_set_gpio_level(SND_L, (uint16_t)level);
    pwm_set_gpio_level(SND_R, (uint16_t)level);
    /* both speakers in phase, as in the ClockworkPi pwm_sound example */
    pwm_set_output_polarity(slice_l, false, false);
    if (slice_r != slice_l) pwm_set_output_polarity(slice_r, false, false);
    pwm_set_enabled(slice_l, true);
    pwm_set_enabled(slice_r, true);
    if (ms > 0) {
        if (ms > 10000) ms = 10000;
        sleep_ms((uint32_t)ms);
        hal_tone_off();
    }
}

/* ------------------------------------------------------------------ */
/* power, clocks, sensors                                              */
/* ------------------------------------------------------------------ */

void hal_backlight(int level) { kbd_set_backlight(level, g_conf.bl_swap); }
void hal_kbdlight(int level) { kbd_set_kbd_backlight(level, g_conf.bl_swap); }

int hal_battery(int *charging)
{
    int ch = 0, p = kbd_battery(&ch);
    if (charging) *charging = ch;
    return p;
}

int hal_cpu_khz(void) { return (int)(clock_get_hz(clk_sys) / 1000u); }

#if PICO_RP2350
#define DEFAULT_MHZ 150
#else
#define DEFAULT_MHZ 125
#endif

int hal_set_cpu_mhz(int mhz)
{
    int was = hal_cpu_khz() / 1000;
    if (esc_boot) return 0;
    if (mhz == 0) mhz = DEFAULT_MHZ;           /* 0: the chip's own default */
    if (mhz < 48 || mhz > 300) return 0;
#if !PICO_RP2350
    if (mhz > 250) return 0;
#endif
    if (mhz == was) return 1;
    /* raise the core voltage before speeding up */
    if (mhz > DEFAULT_MHZ + 8) { vreg_set_voltage(mhz > 250 ? VREG_VOLTAGE_1_25 : VREG_VOLTAGE_1_15); sleep_ms(5); }
    if (!set_sys_clock_khz((uint32_t)mhz * 1000u, false)) return 0;
    /* and lower it again after slowing down */
    if (mhz <= DEFAULT_MHZ + 8) vreg_set_voltage(VREG_VOLTAGE_DEFAULT);
    /* clk_peri follows clk_sys: re-time the buses */
    lcd_reclock();
    sd_reclock();
    kbd_reclock();
    net_reclock();
    return 1;
}

static void adc_ready(void)
{
    static int inited;
    if (!inited) {
        adc_init();
        adc_set_temp_sensor_enabled(true);
        inited = 1;
    }
}

/* GP28 is the one ADC pin the PicoCalc leaves free (26/27 are sound, 29 is VSYS) */
int hal_adc_read(int pin)
{
    static int set;
    if (pin != 28) return -1;
    adc_ready();
    if (!set) { adc_gpio_init(28); set = 1; }
    adc_select_input(2);
    return (int)adc_read();
}

float hal_temp_c(void)
{
    uint32_t sum = 0;
    int i;
    float v;
    adc_ready();
    adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);
    for (i = 0; i < 16; i++) sum += adc_read();
    v = (float)sum / 16.0f * 3.3f / 4096.0f;
    return 27.0f - (v - 0.706f) / 0.001721f;
}

extern char end;
extern char __StackLimit;

size_t hal_ram_total(void)
{
#if PICO_RP2350
    return 520u * 1024u;
#else
    return 264u * 1024u;
#endif
}

size_t hal_ram_free(void)
{
    struct mallinfo mi = mallinfo();
    size_t never = (size_t)(&__StackLimit - &end) - (size_t)mi.arena;
    return never + (size_t)mi.fordblks;
}

size_t hal_ram_largest(void)
{
    /* binary search for the largest block malloc will hand out */
    size_t lo = 0, hi = hal_ram_free() + 4096;
    while (hi - lo > 1024) {
        size_t mid = (lo + hi) / 2;
        void *p = malloc(mid);
        if (p) { free(p); lo = mid; }
        else hi = mid;
    }
    return lo;
}

const char *hal_chip(void)
{
#if PICO_RP2350
    return "RP2350";
#else
    return "RP2040";
#endif
}

void hal_reboot(void)
{
    hal_tone_off();
    con_flush();
    sleep_ms(100);
    watchdog_reboot(0, 0, 0);
    for (;;) tight_loop_contents();
}

void hal_poweroff(void)
{
    hal_tone_off();
    con_flush();
    sleep_ms(100);
    kbd_set_backlight(0, g_conf.bl_swap);
    kbd_set_kbd_backlight(0, g_conf.bl_swap);
    lcd_sleep();
    kbd_poweroff();
    for (;;) __wfi();
}

void hal_reboot_to_bootloader(void)
{
    con_flush();
    sleep_ms(100);
    reset_usb_boot(0, 0);
}

/* ------------------------------------------------------------------ */
/* the page file: the top 768 KB of flash                              */
/* ------------------------------------------------------------------ */

#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (2 * 1024 * 1024)
#endif
#define PF_FLASH_BYTES (768 * 1024)
#define PF_OFFSET (PICO_FLASH_SIZE_BYTES - PF_FLASH_BYTES)
#define PF_PAGES (PF_FLASH_BYTES / FLASH_SECTOR_SIZE)

extern char __flash_binary_end;
static int pf_ok = -1;

static int pf_check(void)
{
    if (pf_ok < 0) {
        uintptr_t fw_end = (uintptr_t)&__flash_binary_end;
        uintptr_t first = XIP_BASE + PF_OFFSET;
        pf_ok = (fw_end + FLASH_SECTOR_SIZE <= first) ? 1 : 0;   /* never overwrite the firmware */
    }
    return pf_ok;
}

int hal_pf_pages(void) { return pf_check() ? PF_PAGES : 0; }
int hal_pf_page_size(void) { return FLASH_SECTOR_SIZE; }

const void *hal_pf_read(int page)
{
    if (!pf_check() || page < 0 || page >= PF_PAGES) return 0;
    return (const void *)(XIP_BASE + PF_OFFSET + (uint32_t)page * FLASH_SECTOR_SIZE);
}

int hal_pf_write(int page, const void *data, int len)
{
    uint8_t *buf;
    uint32_t off, ints;
    int ok;
    if (!pf_check() || page < 0 || page >= PF_PAGES || len < 0 || len > FLASH_SECTOR_SIZE) return 0;
    if (!(buf = (uint8_t *)malloc(FLASH_SECTOR_SIZE))) return 0;     /* only while writing */
    memset(buf, 0xFF, FLASH_SECTOR_SIZE);
    if (len) memcpy(buf, data, (size_t)len);
    off = (uint32_t)PF_OFFSET + (uint32_t)page * FLASH_SECTOR_SIZE;
    ints = save_and_disable_interrupts();
    flash_range_erase(off, FLASH_SECTOR_SIZE);
    flash_range_program(off, buf, FLASH_SECTOR_SIZE);
    restore_interrupts(ints);
    ok = memcmp((const void *)(XIP_BASE + off), buf, FLASH_SECTOR_SIZE) == 0;
    free(buf);
    return ok;
}

int hal_pf_erase(int page)
{
    uint32_t off, ints;
    if (!pf_check() || page < 0 || page >= PF_PAGES) return 0;
    off = (uint32_t)PF_OFFSET + (uint32_t)page * FLASH_SECTOR_SIZE;
    ints = save_and_disable_interrupts();
    flash_range_erase(off, FLASH_SECTOR_SIZE);
    restore_interrupts(ints);
    return 1;
}

/* ------------------------------------------------------------------ */
/* the code cache: code_cache_kb of flash just below the page file      */
/* ------------------------------------------------------------------ */

static uint32_t cc_bytes, cc_off;
static int cc_latched;

uint32_t hal_cc_size(void)
{
    if (!cc_latched) {
        uint32_t want = (uint32_t)g_conf.code_cache_kb * 1024u & ~(uint32_t)(FLASH_SECTOR_SIZE - 1);
        uint32_t fw_end = ((uint32_t)((uintptr_t)&__flash_binary_end - XIP_BASE) + 2 * FLASH_SECTOR_SIZE - 1)
                          & ~(uint32_t)(FLASH_SECTOR_SIZE - 1);
        cc_latched = 1;
        if (fw_end > (uint32_t)PF_OFFSET) want = 0;
        else if (want > (uint32_t)PF_OFFSET - fw_end) want = ((uint32_t)PF_OFFSET - fw_end) & ~(uint32_t)(FLASH_SECTOR_SIZE - 1);
        if (want < 16 * FLASH_SECTOR_SIZE) want = 0;          /* under 64 KB is not worth it */
        cc_bytes = want;
        cc_off = (uint32_t)PF_OFFSET - want;
    }
    return cc_bytes;
}

const uint8_t *hal_cc_base(void) { return hal_cc_size() ? (const uint8_t *)(XIP_BASE + cc_off) : 0; }

int hal_cc_write(uint32_t off, const void *sector)
{
    uint32_t ints, a;
    if (!hal_cc_size() || off % FLASH_SECTOR_SIZE || off + FLASH_SECTOR_SIZE > cc_bytes) return 0;
    a = cc_off + off;
    ints = save_and_disable_interrupts();
    flash_range_erase(a, FLASH_SECTOR_SIZE);
    flash_range_program(a, (const uint8_t *)sector, FLASH_SECTOR_SIZE);
    restore_interrupts(ints);
    return memcmp((const void *)(XIP_BASE + a), sector, FLASH_SECTOR_SIZE) == 0;
}

/* ------------------------------------------------------------------ */
/* firmware update                                                     */
/* ------------------------------------------------------------------ */

uint32_t hal_host_time(void) { return 0; }

const char *hal_fw_variant(void)
{
#if PICO_RP2350
#ifdef CALCIDE_WIFI
#define FW_CHIP "rp2350w"
#else
#define FW_CHIP "rp2350"
#endif
#else
#ifdef CALCIDE_WIFI
#define FW_CHIP "rp2040w"
#else
#define FW_CHIP "rp2040"
#endif
#endif
#ifdef CALCIDE_SDBOOT
    return FW_CHIP "-sdboot";
#else
    return FW_CHIP;
#endif
}

/* found by `update file` in a .bin, to tell its version and board */
#ifdef CALCIDE_SDBOOT
const char hal_fw_id[] = "CALCIDE-FW-ID:v=" CALCIDE_VERSION ";b=" FW_CHIP "-sdboot;";
#else
const char hal_fw_id[] = "CALCIDE-FW-ID:v=" CALCIDE_VERSION ";b=" FW_CHIP ";";
#endif

#include "vfs.h"
#include "hardware/structs/watchdog.h"
#ifndef PICO_RP2350
#define PICO_RP2350 0
#endif

/* Copies the staged image over the running one, then restarts. Runs from
 * RAM with interrupts off: once sector 0 is erased there is no firmware to
 * return to. Only RAM code and the boot ROM (through flash_range_*) run. */
static uint8_t *fw_sector;     /* malloc'd by the install and save calls, not kept idle */
static int fw_buf(char *err, int errlen)
{
    if (!fw_sector) fw_sector = (uint8_t *)malloc(FLASH_SECTOR_SIZE);
    if (!fw_sector) snprintf(err, (size_t)errlen, "out of memory");
    return fw_sector != 0;
}

static void __no_inline_not_in_flash_func(fw_commit)(uint32_t stage, uint32_t len)
{
    uint32_t off, i;
    for (off = 0; off < len; off += FLASH_SECTOR_SIZE) {
        const volatile uint8_t *src = (const volatile uint8_t *)(XIP_BASE + stage + off);
        for (i = 0; i < FLASH_SECTOR_SIZE; i++) fw_sector[i] = src[i];
        flash_range_erase(off, FLASH_SECTOR_SIZE);
        flash_range_program(off, fw_sector, FLASH_SECTOR_SIZE);
    }
    watchdog_hw->scratch[4] = 0;                  /* a normal boot, not a special one */
    watchdog_hw->ctrl = WATCHDOG_CTRL_TRIGGER_BITS;
    for (;;) __asm volatile("nop");
}

/* a plain image for this chip, linked to run from the start of flash */
static int fw_image_ok(const uint8_t *h, int n, char *err, int errlen)
{
    uint32_t vt = PICO_RP2350 ? 0 : 0x100, reset;
    int i, marker = 0;
    if (n < 0x200) { snprintf(err, (size_t)errlen, "the file is too small to be firmware"); return 0; }
    for (i = 0; i + 4 <= n; i += 4)
        if (h[i] == 0xd3 && h[i + 1] == 0xde && h[i + 2] == 0xff && h[i + 3] == 0xff) { marker = 1; break; }
    if (PICO_RP2350 != marker) {
        snprintf(err, (size_t)errlen, "this firmware is for the %s, not this %s", marker ? "RP2350" : "RP2040", hal_chip());
        return 0;
    }
    memcpy(&reset, h + vt + 4, 4);
    if ((reset & 0xFFF00000u) != 0x10000000u) { snprintf(err, (size_t)errlen, "not a firmware image (.bin)"); return 0; }
    if (reset - 0x10000000u >= 0x10000u) {
        snprintf(err, (size_t)errlen, "this is an SD boot launcher app (-sdboot.bin); it cannot be flashed directly");
        return 0;
    }
    return 1;
}

int hal_fw_install(const char *path, char *err, int errlen)
{
    vfile *f;
    uint32_t len, stage, off, ints, end = (uint32_t)((uintptr_t)&__flash_binary_end - XIP_BASE);
    int n;
    if (!fw_buf(err, errlen)) return 1;
#ifdef CALCIDE_SDBOOT
    (void)f; (void)len; (void)stage; (void)off; (void)ints; (void)end; (void)n; (void)path;
    snprintf(err, (size_t)errlen, "the SD boot launcher installs apps itself");
    return 1;
#else
    if (!(f = vfs_open(path, "r"))) { snprintf(err, (size_t)errlen, "cannot open %s: %s", path, vfs_error()); return 1; }
    len = (uint32_t)vfs_size(f);
    n = vfs_read(f, fw_sector, FLASH_SECTOR_SIZE);
    if (n <= 0 || !fw_image_ok(fw_sector, n, err, errlen)) { vfs_close(f); return 1; }
    /* stage it just below the page file, above the running firmware */
    stage = ((uint32_t)PF_OFFSET - len) & ~(uint32_t)(FLASH_SECTOR_SIZE - 1);
    end = (end + FLASH_SECTOR_SIZE - 1) & ~(uint32_t)(FLASH_SECTOR_SIZE - 1);
    if (len > (uint32_t)PF_OFFSET || stage < end) {
        vfs_close(f);
        snprintf(err, (size_t)errlen, "the new firmware (%u KB) does not fit next to this one", (unsigned)(len / 1024));
        return 1;
    }
    con_printf("writing %u KB to spare flash", (unsigned)(len / 1024));
    con_flush();
    for (off = 0; off < len; off += FLASH_SECTOR_SIZE) {
        if (off) {
            n = vfs_read(f, fw_sector, FLASH_SECTOR_SIZE);
            if (n <= 0) { vfs_close(f); snprintf(err, (size_t)errlen, "read error at %u", (unsigned)off); return 1; }
        }
        if (n < FLASH_SECTOR_SIZE) memset(fw_sector + n, 0xFF, (size_t)(FLASH_SECTOR_SIZE - n));
        ints = save_and_disable_interrupts();
        flash_range_erase(stage + off, FLASH_SECTOR_SIZE);
        flash_range_program(stage + off, fw_sector, FLASH_SECTOR_SIZE);
        restore_interrupts(ints);
        if (memcmp((const void *)(XIP_BASE + stage + off), fw_sector, FLASH_SECTOR_SIZE)) {
            vfs_close(f);
            snprintf(err, (size_t)errlen, "flash check failed at %u (nothing was changed)", (unsigned)off);
            return 1;
        }
        if ((off / FLASH_SECTOR_SIZE) % 16 == 0) { con_putc('.'); con_flush(); }
    }
    vfs_close(f);
    con_puts("\nInstalling. Do not switch off; it restarts in about 20 s.\n");
    con_flush();
    hal_tone_off();
    sleep_ms(200);
    save_and_disable_interrupts();
    fw_commit(stage, (len + FLASH_SECTOR_SIZE - 1) & ~(uint32_t)(FLASH_SECTOR_SIZE - 1));
    return 1;
#endif
}

/* the running image, from the start of flash to the end of the binary */
int hal_fw_save_current(const char *path, char *err, int errlen)
{

    if (!fw_buf(err, errlen)) return 1;
#ifdef CALCIDE_SDBOOT
    (void)path;
    snprintf(err, (size_t)errlen, "the SD boot launcher keeps apps on the SD card");
    return 1;
#else
    uint32_t len = (uint32_t)((uintptr_t)&__flash_binary_end - XIP_BASE), off;
    vfile *f = vfs_open(path, "w");
    if (!f) { snprintf(err, (size_t)errlen, "cannot write %s: %s", path, vfs_error()); return 1; }
    for (off = 0; off < len; off += 4096) {
        int n = (int)(len - off > 4096 ? 4096 : len - off);
        memcpy(fw_sector, (const void *)(XIP_BASE + off), (size_t)n);
        if (vfs_write(f, fw_sector, n) != n) {
            vfs_close(f);
            vfs_remove(path);
            snprintf(err, (size_t)errlen, "SD card write failed: %s", vfs_error());
            return 1;
        }
    }
    vfs_close(f);
    return 0;
#endif
}

/* watchdog scratch registers 0 and 1 survive a watchdog restart (and the
 * restart fw_commit does); a power cycle clears them */
#define TRIAL_MAGIC 0xCA1C7E57u

void hal_trial_arm(void)
{
    watchdog_hw->scratch[0] = TRIAL_MAGIC;
    watchdog_hw->scratch[1] = 0;
}

int hal_trial_boot(void)
{
    return watchdog_hw->scratch[0] == TRIAL_MAGIC ? (int)watchdog_hw->scratch[1] : 0;
}

void hal_trial_end(void)
{
    watchdog_hw->scratch[0] = 0;
    watchdog_hw->scratch[1] = 0;
    hw_clear_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_ENABLE_BITS);
    trial_on = 0;
}

int hal_sd_present(void) { return sd_ready(); }
int hal_sd_hc(void) { return sd_is_hc(); }

/* ------------------------------------------------------------------ */
/* start-up                                                            */
/* ------------------------------------------------------------------ */

void hal_init(void)
{
    LcdCfg c;
    int i;
    stdio_init_all();
    kbd_init();
    /* Esc held at power-on: keep the default clock and skip autoexec */
    for (i = 0; i < 40; i++) {
        int k = kbd_poll();
        if (k == KEY_ESC) { esc_boot = 1; break; }
        sleep_ms(5);
    }
    c = lcd_cfg();
    lcd_init(&c);
    lcd_fill(0, 0, LCD_W, LCD_H, con_palette[g_conf.bg]);
    kbd_set_backlight(g_conf.backlight, g_conf.bl_swap);
    kbd_set_kbd_backlight(g_conf.kbd_light, g_conf.bl_swap);
}

int hal_safe_mode(void) { return esc_boot; }
int hal_batch(void) { return 0; }

/* The SDK gives core 0 a 4 KB stack in scratch RAM. The compiler, the VM
 * and printf together want more, so main() moves onto a bigger one. MSPLIM
 * is left at 0 by crt0, so nothing else needs to change. */
#if PICO_RP2350
#define BIG_STACK_WORDS (24 * 1024 / 4)
#else
#define BIG_STACK_WORDS (12 * 1024 / 4)
#endif
static uint32_t big_stack[BIG_STACK_WORDS] __attribute__((aligned(8)));

int calcide_main(void);

static void __attribute__((noinline, noreturn)) run_on_big_stack(void)
{
    calcide_main();
    for (;;) tight_loop_contents();
}

uint32_t hal_boot_primask;                 /* reported by wifi diag */

int main(void)
{
    __asm volatile("mrs %0, primask" : "=r"(hal_boot_primask));
    __asm volatile("msr msp, %0" : : "r"(big_stack + BIG_STACK_WORDS) : "memory");
    /* A boot loader can start us with interrupts masked (PRIMASK set), and
     * crt0 does not clear it. Everything else here polls, so that went
     * unnoticed, but the SDK's timers then never free their alarms and the
     * Wi-Fi stack (which runs from interrupts) locks up. */
    __asm volatile("cpsie i" : : : "memory");
    /* new firmware on trial (see update.c): count this start, and let the
     * watchdog restart us if it hangs before reaching the prompt */
    if (watchdog_hw->scratch[0] == TRIAL_MAGIC) {
        watchdog_hw->scratch[1]++;
        trial_on = 1;
        watchdog_enable(8000, 1);
    }
    run_on_big_stack();
}

/* the settings file may change the panel parameters */
void hal_reconfigure(void)
{
    static LcdCfg applied;
    static int have;
    LcdCfg c = lcd_cfg();
    if (!have) { applied.bits18 = 0; applied.madctl = 0x48; applied.invert = 1; applied.spi_mhz = 0; have = 1; }
    if (c.bits18 != applied.bits18 || c.madctl != applied.madctl || c.invert != applied.invert) {
        lcd_init(&c);
        applied = c;
        con_invalidate();
    }
    lcd_fill(0, 0, LCD_W, LCD_H, con_palette[g_conf.bg]);
}

/* ------------------------------------------------------------------ */
/* PCM audio: the speaker PWM at a 256-step, ~586 kHz carrier          */
/* ------------------------------------------------------------------ */

void hal_pcm_start(int rate)
{
    uint slice_l = pwm_gpio_to_slice_num(SND_L), slice_r = pwm_gpio_to_slice_num(SND_R);
    (void)rate;
    gpio_set_function(SND_L, GPIO_FUNC_PWM);
    gpio_set_function(SND_R, GPIO_FUNC_PWM);
    snd_ready = 1;
    pwm_set_clkdiv_int_frac(slice_l, 1, 0);
    pwm_set_clkdiv_int_frac(slice_r, 1, 0);
    pwm_set_wrap(slice_l, 255);
    pwm_set_wrap(slice_r, 255);
    pwm_set_output_polarity(slice_l, false, false);
    if (slice_r != slice_l) pwm_set_output_polarity(slice_r, false, false);
    pwm_set_gpio_level(SND_L, 128);
    pwm_set_gpio_level(SND_R, 128);
    pwm_set_enabled(slice_l, true);
    pwm_set_enabled(slice_r, true);
}

void hal_pcm_write(uint8_t v)
{
    pwm_set_gpio_level(SND_L, v);
    pwm_set_gpio_level(SND_R, v);
}

void hal_pcm_stop(void) { hal_tone_off(); }
int hal_pcm_realtime(void) { return 1; }

/* ------------------------------------------------------------------ */
/* GPIO and UART for programs                                          */
/* ------------------------------------------------------------------ */

/* GP6/7 keyboard, GP10-15 LCD, GP16-19 SD card, GP26/27 sound, and
 * GP23-25/29 belong to the Pico module itself (power, LED, Wi-Fi). */
int hal_gpio_free(int pin)
{
    if (pin < 0 || pin > 29) return 0;
    if (pin == 6 || pin == 7 || (pin >= 10 && pin <= 19) || pin == 26 || pin == 27) return 0;
    if (pin >= 23 && pin <= 25) return 0;
    if (pin == 29) return 0;
    return 1;
}

int hal_gpio_mode(int pin, int mode)
{
    if (!hal_gpio_free(pin)) return 0;
    gpio_init((uint)pin);
    gpio_set_dir((uint)pin, mode == HAL_GPIO_OUT);
    gpio_disable_pulls((uint)pin);
    if (mode == HAL_GPIO_PULLUP) gpio_pull_up((uint)pin);
    if (mode == HAL_GPIO_PULLDOWN) gpio_pull_down((uint)pin);
    return 1;
}

int hal_gpio_write(int pin, int v)
{
    if (!hal_gpio_free(pin)) return 0;
    gpio_put((uint)pin, v != 0);
    return 1;
}

int hal_gpio_read(int pin)
{
    if (!hal_gpio_free(pin)) return -1;
    return gpio_get((uint)pin) ? 1 : 0;
}

#include "hardware/uart.h"

static uart_inst_t *uart_of(int port) { return port == 0 ? uart0 : port == 1 ? uart1 : 0; }

int hal_uart_open(int port, int baud)
{
    uart_inst_t *u = uart_of(port);
    int tx = port == 0 ? 0 : 4, rx = port == 0 ? 1 : 5;
    if (!u || baud < 300 || baud > 3000000) return 0;
    uart_init(u, (uint)baud);
    gpio_set_function((uint)tx, GPIO_FUNC_UART);
    gpio_set_function((uint)rx, GPIO_FUNC_UART);
    return 1;
}

void hal_uart_close(int port)
{
    uart_inst_t *u = uart_of(port);
    if (u) uart_deinit(u);
}

int hal_uart_putc(int port, int c)
{
    uart_inst_t *u = uart_of(port);
    if (!u) return -1;
    uart_putc_raw(u, (char)c);
    return c & 255;
}

int hal_uart_getc(int port)
{
    uart_inst_t *u = uart_of(port);
    if (!u || !uart_is_readable(u)) return -1;
    return (uint8_t)uart_getc(u);
}

int hal_uart_available(int port)
{
    uart_inst_t *u = uart_of(port);
    return u && uart_is_readable(u) ? 1 : 0;
}

/* I2C0 for sensors: SDA on GP0/4/8/12/16/20/28, SCL on the pin after it */
#include "hardware/i2c.h"
static int i2c_sda = -1, i2c_scl = -1;

int hal_i2c_open(int sda, int scl, int khz)
{
    if (sda < 0 || sda > 28 || sda % 4 != 0 || scl != sda + 1) return 0;
    if (!hal_gpio_free(sda) || !hal_gpio_free(scl)) return 0;
    if (khz < 10 || khz > 1000) khz = 100;
    hal_i2c_close();
    i2c_init(i2c0, (uint)khz * 1000u);
    gpio_set_function((uint)sda, GPIO_FUNC_I2C);
    gpio_set_function((uint)scl, GPIO_FUNC_I2C);
    gpio_pull_up((uint)sda);
    gpio_pull_up((uint)scl);
    i2c_sda = sda;
    i2c_scl = scl;
    return 1;
}

void hal_i2c_close(void)
{
    if (i2c_sda < 0) return;
    i2c_deinit(i2c0);
    gpio_init((uint)i2c_sda);
    gpio_init((uint)i2c_scl);
    i2c_sda = i2c_scl = -1;
}

int hal_i2c_write(int addr, const uint8_t *b, int n, int nostop)
{
    int r;
    if (i2c_sda < 0 || addr < 0 || addr > 127) return -1;
    if (n == 0) {                       /* an address probe: read one byte */
        uint8_t d;
        r = i2c_read_timeout_us(i2c0, (uint8_t)addr, &d, 1, false, 5000);
        return r == 1 ? 0 : -1;
    }
    r = i2c_write_timeout_us(i2c0, (uint8_t)addr, b, (size_t)n, nostop != 0, 5000 + (uint)n * 200u);
    return r < 0 ? -1 : r;
}

int hal_i2c_read(int addr, uint8_t *b, int n)
{
    int r;
    if (i2c_sda < 0 || addr < 0 || addr > 127 || n <= 0) return -1;
    r = i2c_read_timeout_us(i2c0, (uint8_t)addr, b, (size_t)n, false, 5000 + (uint)n * 200u);
    return r < 0 ? -1 : r;
}

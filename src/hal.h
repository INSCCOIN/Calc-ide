/* hal.h - the hardware abstraction layer.
 *
 * Everything above this line (console, shell, editor, compiler, VM) is
 * portable C. Two implementations exist: platform/picocalc (the real board)
 * and platform/posix (a terminal build used for development and tests).
 */
#ifndef HAL_H
#define HAL_H

#include <stdint.h>
#include <stddef.h>

/* key codes above ASCII (same values as the PicoCalc keyboard controller) */
enum {
    KEY_F1 = 0x81, KEY_F2 = 0x82, KEY_F3 = 0x83, KEY_F4 = 0x84, KEY_F5 = 0x85,
    KEY_F6 = 0x86, KEY_F7 = 0x87, KEY_F8 = 0x88, KEY_F9 = 0x89, KEY_F10 = 0x8A,
    KEY_ESC = 0xB1, KEY_LEFT = 0xB4, KEY_UP = 0xB5, KEY_DOWN = 0xB6,
    KEY_RIGHT = 0xB7, KEY_BREAK = 0xD0, KEY_INS = 0xD1, KEY_HOME = 0xD2,
    KEY_DEL = 0xD4, KEY_END = 0xD5, KEY_PGUP = 0xD6, KEY_PGDN = 0xD7,
    KEY_CAPS = 0xC1,
    /* synthesised: shift / ctrl + arrows */
    KEY_SUP = 0xE0, KEY_SDOWN = 0xE1, KEY_SLEFT = 0xE2, KEY_SRIGHT = 0xE3,
    KEY_CHOME = 0xE4, KEY_CEND = 0xE5,
    KEY_SHOT = 0xE6             /* Ctrl+F2: save a screenshot */
};
#define KEY_CTRL(c) ((c) & 0x1F)

/* display geometry */
#define LCD_W 320
#define LCD_H 320
#define CON_ROWS 32           /* 10-pixel rows */
#define CON_MAXCOLS 64

/* a console cell: low byte character, high byte attribute (bg<<4 | fg) */
typedef uint16_t cell_t;

void     hal_init(void);
void     hal_reconfigure(void);         /* after the settings file is read */
int      hal_safe_mode(void);           /* Esc held at power-on */
int      hal_batch(void);               /* scripted host run (tests) */
uint32_t hal_millis(void);
uint64_t hal_micros(void);
uint32_t hal_host_time(void);           /* PC build: the PC's clock (UTC); device: 0 */
void     hal_sleep_ms(int ms);
extern volatile uint32_t hal_idle_ms;
uint32_t hal_random32(void);            /* hardware noise (ring oscillator), for salts */   /* ms spent in hal_sleep_ms: idle time, for top */

int  hal_key(void);                     /* -1 if nothing is waiting */
int  hal_key_down(int key);             /* 1 while the key is held (after hal_key_drain) */
int  hal_key_drain(int (*is_break)(int key), void (*queue)(int key));  /* 1 = break key */
/* drain the keyboard: 1 if a break key was pressed; other keys go to queue() */
int  hal_poll_break(int (*is_break)(int key), void (*queue)(int key));
void hal_blit(int x, int y, int w, int h, const uint16_t *px);  /* RGB565 pixels */
int  hal_modifiers(void);

/* draw one text row; cursor_col < 0 means no cursor on this row */
void hal_draw_row(int row, const cell_t *cells, int cols, int cursor_col, int cursor_style);
void hal_set_font(int font);            /* 0 = 8x10 (40 cols), 1 = 5x10 (64 cols) */
void hal_pixel(int x, int y, uint16_t rgb565);
void hal_fill(int x, int y, int w, int h, uint16_t rgb565);
void hal_line(int x0, int y0, int x1, int y1, uint16_t rgb565);
void hal_serial_write(const char *s, int n);  /* USB serial mirror */
/* raw USB serial for file transfer (the mirror is off meanwhile) */
int  hal_usb_getc(int timeout_ms);      /* a byte, or -1 on timeout */
void hal_usb_write(const void *buf, int n);
int  hal_kbd_key(void);                 /* the keyboard only, -1 if none */

void hal_tone(int hz, int ms);          /* ms <= 0: start and return */
void hal_tone_off(void);
void hal_pcm_start(int rate);           /* 8-bit samples to the speakers */
void hal_pcm_write(uint8_t sample);     /* 128 = silence; caller paces */
void hal_pcm_stop(void);
int  hal_pcm_realtime(void);            /* 0: no need to pace (host tests) */

/* GPIO for programs; pins the board uses are refused */
enum { HAL_GPIO_IN = 0, HAL_GPIO_OUT = 1, HAL_GPIO_PULLUP = 2, HAL_GPIO_PULLDOWN = 3 };
int  hal_gpio_mode(int pin, int mode);  /* 1 ok, 0 reserved/invalid */
int  hal_gpio_write(int pin, int v);
int  hal_gpio_read(int pin);            /* -1 if not usable */
int  hal_gpio_free(int pin);            /* 1 if programs may use it */

/* UART: port 0 = GP0 TX / GP1 RX, port 1 = GP4 TX / GP5 RX */
int  hal_uart_open(int port, int baud); /* 1 ok */
void hal_uart_close(int port);
int  hal_uart_putc(int port, int c);
int  hal_uart_getc(int port);           /* -1 if nothing waiting */
int  hal_uart_available(int port);
/* I2C for programs: the second I2C block (the keyboard has the other) */
int  hal_i2c_open(int sda, int scl, int khz);   /* 1 ok, 0 bad pins */
void hal_i2c_close(void);
int  hal_i2c_write(int addr, const uint8_t *b, int n, int nostop);  /* bytes, or -1 (no answer) */
int  hal_i2c_read(int addr, uint8_t *b, int n);                     /* bytes, or -1 */
int  hal_adc_read(int pin);             /* 0..4095 (0..3.3 V) on GP28, or -1 */

void hal_backlight(int level);
void hal_kbdlight(int level);
int  hal_battery(int *charging);        /* percent, or -1 */
int  hal_cpu_khz(void);
int  hal_set_cpu_mhz(int mhz);          /* returns 1 on success */
float hal_temp_c(void);

size_t hal_ram_total(void);
size_t hal_ram_free(void);
size_t hal_ram_largest(void);
const char *hal_chip(void);             /* "RP2350" / "RP2040" / "host" */

void hal_reboot(void);
void hal_poweroff(void);
void hal_reboot_to_bootloader(void);

/* flash page file (4 KB pages) */
int         hal_pf_pages(void);
int         hal_pf_page_size(void);
const void *hal_pf_read(int page);
int         hal_pf_write(int page, const void *data, int len);
int         hal_pf_erase(int page);

/* the code cache: a flash region just below the page file where programs
 * are copied to run in place (src/codecache.c). Its size is the setting
 * code_cache_kb, read once per boot; 0 if off or if it does not fit. */
uint32_t       hal_cc_size(void);
const uint8_t *hal_cc_base(void);                          /* readable in place */
int            hal_cc_write(uint32_t off, const void *sector);   /* erase + program 4 KB; 1 = ok */

/* firmware update (update.c): the variant this is ("rp2350w",
 * "rp2350w-sdboot", "pc", ...), and installing a downloaded .bin.
 * hal_fw_install returns only on failure (it restarts on success). */
const char *hal_fw_variant(void);
extern const char hal_fw_id[];     /* "CALCIDE-FW-ID:v=0.66;b=rp2350w;" in every image (0.66+) */
int  hal_fw_install(const char *path, char *err, int errlen);
/* the running firmware saved to a file (for rollback); 0 if it worked */
int  hal_fw_save_current(const char *path, char *err, int errlen);
/* Trial boots after an update. hal_trial_arm marks the next start as a
 * trial; each start then counts (with the watchdog on, so a hang restarts),
 * until hal_trial_end says the new firmware reached the prompt.
 * hal_trial_boot is called once at boot: starts so far, 0 = no trial. */
void hal_trial_arm(void);
int  hal_trial_boot(void);
void hal_trial_end(void);

/* SD card */
int  hal_sd_present(void);
int  hal_sd_hc(void);                   /* 1: SDHC/SDXC, 0: SDSC */

#endif

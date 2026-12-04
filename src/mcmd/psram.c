/* psram.c - the PSRAM behind MCMD's guest memory.
 *
 * On the PicoCalc the 8 MB APS6404L sits on GP2-5 (SIO0-3), GP20 (CE#) and
 * GP21 (SCK), away from the RP2350's own QSPI bus, so a PIO state machine
 * drives it in plain SPI mode (psram.pio). Transfers are kept short (at
 * most 16 data bytes, never across a 1 KB page) so CE# stays low well under
 * the chip's 8 us limit. The pins are the PicoCalc mainboard's; if a board
 * revision differs, change PSRAM_* below. psram_init checks the chip's ID
 * and refuses to go on if nothing answers. The ID also shows where the
 * read data really starts: on the PicoCalc it comes one bit later than
 * the program samples, so reads take one more byte and shift it back.
 *
 * The PC build simulates an 8 MB chip in host memory.
 */
#include "mcmd.h"
#if MCMD_ENABLED
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PSRAM_CS   20
#define PSRAM_SCK  21
#define PSRAM_SIO0 2
#define PSRAM_SIO1 3
#define PSRAM_SIO2 4
#define PSRAM_SIO3 5

#ifdef PICO_BUILD
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "psram.pio.h"

static PIO pio;
static int sm = -1;
static uint offset;
static uint32_t chip_size, chip_id;
static int skew;          /* the data comes this many bits late (found from the ID) */

static void xfer(const uint8_t *src, int nsrc, uint8_t *dst, int ndst)
{
    io_rw_8 *tx = (io_rw_8 *)&pio->txf[sm];
    uint8_t hdr[2];
    int sent = 0, got = 0, total = nsrc + 2;
    uint32_t stall = 1u << (PIO_FDEBUG_TXSTALL_LSB + (uint)sm);
    hdr[0] = (uint8_t)(nsrc * 8 - 1);
    hdr[1] = (uint8_t)(ndst * 8);
    while (sent < total || got < ndst) {
        if (sent < total && !pio_sm_is_tx_fifo_full(pio, (uint)sm)) {
            *tx = sent < 2 ? hdr[sent] : src[sent - 2];
            sent++;
        }
        if (got < ndst && !pio_sm_is_rx_fifo_empty(pio, (uint)sm))
            dst[got++] = (uint8_t)pio->rxf[sm];
    }
    /* wait until the program stalls on the next count: CE# is high again */
    while (!pio_sm_is_tx_fifo_empty(pio, (uint)sm)) { }
    pio->fdebug = stall;
    while (!(pio->fdebug & stall)) { }
    busy_wait_at_least_cycles(16);       /* CE# high time */
}

static void cmd(uint8_t c) { xfer(&c, 1, 0, 0); }

/* a command that reads: one more byte when the data comes late, shifted back */
static void xread(const uint8_t *q, int nq, uint8_t *d, int n)
{
    uint8_t t[20];
    int i;
    if (!skew) { xfer(q, nq, d, n); return; }
    xfer(q, nq, t, n + 1);
    for (i = 0; i < n; i++) d[i] = (uint8_t)(t[i] << skew | t[i + 1] >> (8 - skew));
}

/* read the ID and find where 0D 5D starts: on some boards the bits arrive
 * one clock later than the datasheet's timing (seen: ID 06 AE = 0D 5D >> 1) */
static int find_id(uint8_t *id)
{
    uint8_t q[4] = {0x9F, 0, 0, 0};
    uint32_t v;
    int k;
    xfer(q, 4, id, 4);
    v = (uint32_t)id[0] << 24 | (uint32_t)id[1] << 16 | (uint32_t)id[2] << 8 | id[3];
    for (k = 0; k < 8; k++)
        if (((v << k) >> 16 & 0xFFFF) == 0x0D5D) { skew = k; return 1; }
    return 0;
}

int psram_init(char *err, int cap)
{
    pio_sm_config c;
    uint8_t id[4];
    float div;
    int p;
    if (sm >= 0) {                     /* the clock may have changed since */
        uint8_t again[4];
        div = (float)clock_get_hz(clk_sys) / 100000000.0f;
        pio_sm_set_clkdiv(pio, (uint)sm, div < 2.0f ? 2.0f : div);
        if (chip_id && !find_id(again)) {
            snprintf(err, (size_t)cap, "the PSRAM stopped answering (ID %02X %02X %02X %02X)", again[0], again[1], again[2], again[3]);
            return 0;
        }
        return chip_id != 0;
    }
    pio = pio1;
    if (!pio_can_add_program(pio, &mcmd_psram_program)) { pio = pio0; }
    if (!pio_can_add_program(pio, &mcmd_psram_program)) {
        snprintf(err, (size_t)cap, "no PIO space for the PSRAM driver");
        return 0;
    }
    sm = pio_claim_unused_sm(pio, false);
    if (sm < 0) { snprintf(err, (size_t)cap, "no free PIO state machine"); return 0; }
    offset = pio_add_program(pio, &mcmd_psram_program);
    c = mcmd_psram_program_get_default_config(offset);
    sm_config_set_out_pins(&c, PSRAM_SIO0, 1);
    sm_config_set_in_pins(&c, PSRAM_SIO1);
    sm_config_set_sideset_pins(&c, PSRAM_CS);
    sm_config_set_out_shift(&c, false, true, 8);
    sm_config_set_in_shift(&c, false, true, 8);
    /* SCK = sys / (2 * div): at most about 50 MHz */
    div = (float)clock_get_hz(clk_sys) / 100000000.0f;
    if (div < 2.0f) div = 2.0f;
    sm_config_set_clkdiv(&c, div);
    for (p = PSRAM_SIO0; p <= PSRAM_SIO3; p++) gpio_pull_up((uint)p);
    pio_gpio_init(pio, PSRAM_CS);
    pio_gpio_init(pio, PSRAM_SCK);
    pio_gpio_init(pio, PSRAM_SIO0);
    pio_gpio_init(pio, PSRAM_SIO1);
    pio_sm_set_consecutive_pindirs(pio, (uint)sm, PSRAM_CS, 2, true);
    pio_sm_set_consecutive_pindirs(pio, (uint)sm, PSRAM_SIO0, 1, true);
    pio_sm_set_consecutive_pindirs(pio, (uint)sm, PSRAM_SIO1, 1, false);
    pio_sm_set_pins_with_mask(pio, (uint)sm, 1u << PSRAM_CS, (1u << PSRAM_CS) | (1u << PSRAM_SCK));
    hw_set_bits(&pio->input_sync_bypass, 1u << PSRAM_SIO1);
    pio_sm_init(pio, (uint)sm, offset, &c);
    pio_sm_set_enabled(pio, (uint)sm, true);
    sleep_us(200);                     /* the chip needs 150 us after power-up */
    cmd(0x66);
    cmd(0x99);
    sleep_us(100);
    skew = 0;
    if (find_id(id)) chip_id = 0x0D5D;
    else {
        snprintf(err, (size_t)cap, "no PSRAM answered on GP2-5/GP20/GP21 (ID %02X %02X %02X %02X)", id[0], id[1], id[2], id[3]);
        chip_id = 0;
        psram_done();
        return 0;
    }
    chip_size = 8u << 20;
    {   /* a quick write and read back at the very top of the chip (MCMD never uses it) */
        static const uint8_t pat[16] = {0x55, 0xAA, 0x0F, 0xF0, 0x12, 0x34, 0x56, 0x78,
                                        0x9A, 0xBC, 0xDE, 0xF1, 0x80, 0x01, 0xFF, 0x00};
        uint8_t back[16];
        psram_write(chip_size - 16, pat, 16);
        psram_read(chip_size - 16, back, 16);
        if (memcmp(pat, back, 16)) {
            snprintf(err, (size_t)cap, "the PSRAM answered (ID 0D 5D, %d bit late) but read back %02X %02X %02X %02X, not 55 AA 0F F0",
                     skew, back[0], back[1], back[2], back[3]);
            chip_id = 0;
            psram_done();
            return 0;
        }
    }
    return 1;
}

void psram_done(void)
{
    if (sm < 0) return;
    pio_sm_set_enabled(pio, (uint)sm, false);
    pio_remove_program(pio, &mcmd_psram_program, offset);
    pio_sm_unclaim(pio, (uint)sm);
    sm = -1;
}

uint32_t psram_size(void) { return chip_size; }
uint32_t psram_id(void) { return chip_id; }
const char *psram_kind(void)
{
    static char k[48];
    if (!chip_id) return "none";
    if (skew) snprintf(k, sizeof k, "APS6404L, PIO SPI, reads %d bit%s late", skew, skew > 1 ? "s" : "");
    else snprintf(k, sizeof k, "APS6404L, PIO SPI");
    return k;
}

void psram_read(uint32_t addr, void *buf, int n)
{
    uint8_t *d = (uint8_t *)buf, q[5];
    while (n > 0) {
        int k = n > 16 ? 16 : n, room = 1024 - (int)(addr & 1023);
        if (k > room) k = room;
        q[0] = 0x0B; q[1] = (uint8_t)(addr >> 16); q[2] = (uint8_t)(addr >> 8); q[3] = (uint8_t)addr; q[4] = 0;
        xread(q, 5, d, k);
        addr += (uint32_t)k; d += k; n -= k;
    }
}

void psram_write(uint32_t addr, const void *buf, int n)
{
    const uint8_t *s = (const uint8_t *)buf;
    uint8_t q[4 + 16];
    while (n > 0) {
        int k = n > 16 ? 16 : n, room = 1024 - (int)(addr & 1023);
        if (k > room) k = room;
        q[0] = 0x02; q[1] = (uint8_t)(addr >> 16); q[2] = (uint8_t)(addr >> 8); q[3] = (uint8_t)addr;
        memcpy(q + 4, s, (size_t)k);
        xfer(q, 4 + k, 0, 0);
        addr += (uint32_t)k; s += k; n -= k;
    }
}

#else   /* the PC build: a simulated chip */

static uint8_t *sim;
static uint32_t sim_size;

int psram_init(char *err, int cap)
{
    const char *e = getenv("MCMD_NO_PSRAM");
    if (e && *e) { snprintf(err, (size_t)cap, "no PSRAM answered (MCMD_NO_PSRAM is set)"); return 0; }
    if (!sim) {
        sim_size = 8u << 20;
        if (!(sim = (uint8_t *)malloc(sim_size))) { snprintf(err, (size_t)cap, "out of memory"); return 0; }
        memset(sim, 0xA5, sim_size);
    }
    return 1;
}
void psram_done(void) { }
uint32_t psram_size(void) { return sim ? sim_size : 0; }
uint32_t psram_id(void) { return sim ? 0x0D5D : 0; }
const char *psram_kind(void) { return sim ? "simulated (PC build)" : "none"; }
void psram_read(uint32_t addr, void *buf, int n)
{
    if (addr + (uint32_t)n <= sim_size) memcpy(buf, sim + addr, (size_t)n);
}
void psram_write(uint32_t addr, const void *buf, int n)
{
    if (addr + (uint32_t)n <= sim_size) memcpy(sim + addr, buf, (size_t)n);
}
#endif

/* write patterns over [from, from+len) and read them back; the old
 * contents are lost (only used when MCMD is not running) */
int psram_test(uint32_t from, uint32_t len, char *msg, int cap)
{
    uint8_t buf[64], chk[64];
    uint32_t a, bad = 0;
    int pass, i;
    char err[80];
    if (!psram_init(err, sizeof err)) { snprintf(msg, (size_t)cap, "%s", err); return 0; }
    for (pass = 0; pass < 2; pass++) {
        for (a = from; a < from + len; a += 64) {
            for (i = 0; i < 64; i++) buf[i] = (uint8_t)(pass ? ~(a + (uint32_t)i) : (a + (uint32_t)i) * 7 + (a >> 10));
            psram_write(a, buf, 64);
        }
        for (a = from; a < from + len; a += 64) {
            for (i = 0; i < 64; i++) buf[i] = (uint8_t)(pass ? ~(a + (uint32_t)i) : (a + (uint32_t)i) * 7 + (a >> 10));
            psram_read(a, chk, 64);
            if (memcmp(buf, chk, 64)) bad++;
        }
    }
    if (bad) snprintf(msg, (size_t)cap, "PSRAM test FAILED: %lu bad blocks", (unsigned long)bad);
    else snprintf(msg, (size_t)cap, "PSRAM test passed: %lu KB checked", (unsigned long)(len / 1024));
    return bad == 0;
}
#endif

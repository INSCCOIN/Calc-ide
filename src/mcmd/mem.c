/* mem.c - the guest's 1 MB address space.
 *
 *   00000 - RAM end      conventional RAM, in PSRAM (128-512 KB, a setting)
 *   B8000 - BFFFF        CGA video memory (16 KB, mirrored), in SRAM
 *   F0000 - F0FFF        the BIOS's interrupt stubs, in SRAM
 *   FFFF0 - FFFFF        reset jump, BIOS date, machine ID (XT)
 *   anything else        reads 0xFF, writes are dropped
 *
 * RAM accesses go through a direct-mapped, write-back cache of 32-byte
 * PSRAM lines in internal SRAM (its size is a setting; 0 sends every
 * access straight to the chip). The SD card and the flash page file are
 * never used as memory.
 */
#include "mcmd.h"
#if MCMD_ENABLED
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE 32

uint32_t gmem_ram;
uint8_t *gmem_vram;
uint8_t *gmem_rom;
uint32_t gmem_xms_base, gmem_xms_size, gmem_meta_base;
uint32_t gmem_hits, gmem_misses;
int gmem_vram_dirty;

static uint8_t *cdata;        /* nlines * LINE */
static uint32_t *ctag;        /* line number << 1 | dirty; 0xFFFFFFFF = empty */
static uint32_t nlines, lmask;

static const uint8_t rom_top[16] = {
    0xEA, 0x00, 0x00, 0x00, 0xF0,           /* FFFF0: JMP F000:0000 */
    '0', '1', '/', '0', '1', '/', '2', '6', /* FFFF5: the BIOS date */
    0, 0xFE, 0                              /* FFFFE: an XT */
};

int gmem_init(uint32_t ram, int cache_kb, char *err, int cap)
{
    uint32_t i;
    gmem_done();
    gmem_ram = ram;
    nlines = 0;
    if (cache_kb > 0) {
        nlines = (uint32_t)cache_kb * 1024u / LINE;
        while (nlines & (nlines - 1)) nlines &= nlines - 1;  /* a power of two */
        cdata = (uint8_t *)malloc(nlines * LINE);
        ctag = (uint32_t *)malloc(nlines * sizeof *ctag);
        if (!cdata || !ctag) {
            free(cdata); free(ctag); cdata = 0; ctag = 0;
            snprintf(err, (size_t)cap, "not enough SRAM for a %d KB cache (try a smaller one)", cache_kb);
            return 0;
        }
        for (i = 0; i < nlines; i++) ctag[i] = 0xFFFFFFFFu;
        lmask = nlines - 1;
    }
    gmem_vram = (uint8_t *)calloc(1, MEM_VRAM_SIZE);
    gmem_rom = (uint8_t *)calloc(1, MEM_ROM_SIZE);
    if (!gmem_vram || !gmem_rom) { gmem_done(); snprintf(err, (size_t)cap, "out of memory"); return 0; }
    gmem_hits = gmem_misses = 0;
    return 1;
}

void gmem_flush(void)
{
    uint32_t i;
    if (!ctag) return;
    for (i = 0; i < nlines; i++)
        if (ctag[i] != 0xFFFFFFFFu && (ctag[i] & 1)) {
            psram_write((ctag[i] >> 1) * LINE, cdata + i * LINE, LINE);
            ctag[i] &= ~1u;
        }
}

void gmem_done(void)
{
    gmem_flush();
    free(cdata); free(ctag);
    cdata = 0; ctag = 0; nlines = 0;
    free(gmem_vram); free(gmem_rom);
    gmem_vram = 0; gmem_rom = 0;
}

/* the cache line holding RAM address a, loaded if needed */
static uint8_t *line_of(uint32_t a)
{
    uint32_t ln = a / LINE, i = ln & lmask;
    uint8_t *p = cdata + i * LINE;
    if (ctag[i] != 0xFFFFFFFFu && (ctag[i] >> 1) == ln) { gmem_hits++; return p; }
    gmem_misses++;
    if (ctag[i] != 0xFFFFFFFFu && (ctag[i] & 1)) psram_write((ctag[i] >> 1) * LINE, p, LINE);
    psram_read(ln * LINE, p, LINE);
    ctag[i] = ln << 1;
    return p;
}

static uint8_t other_rb(uint32_t a)
{
    if (a >= 0xB8000 && a < 0xC0000) return gmem_vram[a & 0x3FFF];
    if (a >= MEM_ROM && a < MEM_ROM + MEM_ROM_SIZE) return gmem_rom[a - MEM_ROM];
    if (a >= 0xFFFF0) return rom_top[a & 15];
    return 0xFF;
}

uint8_t gmem_rb(uint32_t a)
{
    a &= 0xFFFFF;
    if (a < gmem_ram) {
        if (ctag) return line_of(a)[a % LINE];
        { uint8_t v; psram_read(a, &v, 1); return v; }
    }
    return other_rb(a);
}

void gmem_wb(uint32_t a, uint8_t v)
{
    a &= 0xFFFFF;
    if (a < gmem_ram) {
        if (ctag) {
            uint8_t *p = line_of(a);
            p[a % LINE] = v;
            ctag[(a / LINE) & lmask] |= 1;
        } else psram_write(a, &v, 1);
        return;
    }
    if (a >= 0xB8000 && a < 0xC0000) {
        a &= 0x3FFF;
        if (gmem_vram[a] != v) { gmem_vram[a] = v; gmem_vram_dirty = 1; }
    }
}

uint16_t gmem_rw(uint32_t a)
{
    a &= 0xFFFFF;
    if (a + 1 < gmem_ram && (a % LINE) != LINE - 1) {
        if (ctag) { uint8_t *p = line_of(a) + a % LINE; return (uint16_t)(p[0] | p[1] << 8); }
        { uint8_t v[2]; psram_read(a, v, 2); return (uint16_t)(v[0] | v[1] << 8); }
    }
    return (uint16_t)(gmem_rb(a) | gmem_rb(a + 1) << 8);
}

void gmem_ww(uint32_t a, uint16_t v)
{
    a &= 0xFFFFF;
    if (a + 1 < gmem_ram && (a % LINE) != LINE - 1) {
        if (ctag) {
            uint8_t *p = line_of(a) + a % LINE;
            p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
            ctag[(a / LINE) & lmask] |= 1;
        } else { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; psram_write(a, b, 2); }
        return;
    }
    gmem_wb(a, (uint8_t)v);
    gmem_wb(a + 1, (uint8_t)(v >> 8));
}

void gmem_read(uint32_t a, void *buf, int n)
{
    uint8_t *d = (uint8_t *)buf;
    while (n > 0) {
        a &= 0xFFFFF;
        if (a < gmem_ram && ctag) {
            int k = LINE - (int)(a % LINE);
            if (k > n) k = n;
            if (a + (uint32_t)k > gmem_ram) k = (int)(gmem_ram - a);
            memcpy(d, line_of(a) + a % LINE, (size_t)k);
            a += (uint32_t)k; d += k; n -= k;
        } else if (a < gmem_ram) {
            int k = n;
            if (a + (uint32_t)k > gmem_ram) k = (int)(gmem_ram - a);
            psram_read(a, d, k);
            a += (uint32_t)k; d += k; n -= k;
        } else { *d++ = gmem_rb(a++); n--; }
    }
}

void gmem_write(uint32_t a, const void *buf, int n)
{
    const uint8_t *s = (const uint8_t *)buf;
    while (n > 0) {
        a &= 0xFFFFF;
        if (a < gmem_ram && ctag) {
            int k = LINE - (int)(a % LINE);
            if (k > n) k = n;
            if (a + (uint32_t)k > gmem_ram) k = (int)(gmem_ram - a);
            memcpy(line_of(a) + a % LINE, s, (size_t)k);
            ctag[(a / LINE) & lmask] |= 1;
            a += (uint32_t)k; s += k; n -= k;
        } else if (a < gmem_ram) {
            int k = n;
            if (a + (uint32_t)k > gmem_ram) k = (int)(gmem_ram - a);
            psram_write(a, s, k);
            a += (uint32_t)k; s += k; n -= k;
        } else { gmem_wb(a++, *s++); n--; }
    }
}
#endif

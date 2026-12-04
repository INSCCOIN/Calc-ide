/* codecache.c - programs run straight from flash.
 *
 * `run PROG.cbc` used to load the whole file into RAM and keep it there for
 * as long as the program ran. With the code cache on (setting
 * code_cache_kb, default 256, 0 = off, read at boot), the file is copied
 * once into a flash region below the page file and run in place, the way
 * `pf run` does; only the program's data, heap and stack use RAM.
 *
 * Entries are found by content: each is a 16-byte header (magic, two
 * hashes of the file, its length) on a 4 KB boundary, followed by the file.
 * A program that has not changed is found again and runs at once; a new or
 * recompiled one is appended. When the region is full, writing starts again
 * at its beginning, so the flash wears evenly. Before an entry is used its
 * bytes are hashed again, so a damaged entry (for example after a firmware
 * update borrowed the region to stage the new image) is simply rewritten.
 */
#include "codecache.h"
#include "hal.h"
#include "vfs.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define SECT  4096u
#define HEAD  16u
#define MAGIC 0x31454343u           /* "CCE1" */

typedef struct { uint32_t magic, h1, h2, len; } Head;

static uint32_t cc_used, cc_count;   /* for cc_info, from the last scan */

static void hash_step(uint32_t *h1, uint32_t *h2, const uint8_t *p, uint32_t n)
{
    uint32_t a = *h1, b = *h2, i;
    for (i = 0; i < n; i++) {
        a = (a ^ p[i]) * 16777619u;              /* FNV-1a */
        b = (b << 5) + b + p[i] + (b >> 27);     /* a rotating djb2 */
    }
    *h1 = a; *h2 = b;
}

static int head_ok(const Head *h, uint32_t off, uint32_t size)
{
    return h->magic == MAGIC && h->len >= 48 && h->len <= size - HEAD && off + HEAD + h->len <= size;
}

static uint32_t span(uint32_t len) { return (HEAD + len + SECT - 1) & ~(SECT - 1); }

/* the entries from the start of the region; *end = the first free offset */
static const uint8_t *find(uint32_t h1, uint32_t h2, uint32_t len, uint32_t *end)
{
    const uint8_t *base = hal_cc_base();
    uint32_t size = hal_cc_size(), off = 0;
    cc_used = cc_count = 0;
    while (off + SECT <= size) {
        Head h;
        memcpy(&h, base + off, sizeof h);
        if (!head_ok(&h, off, size)) break;
        if (h.h1 == h1 && h.h2 == h2 && h.len == len) {
            uint32_t a = 2166136261u, b = 5381;
            hash_step(&a, &b, base + off + HEAD, len);
            if (a == h1 && b == h2) { *end = off; return base + off + HEAD; }
        }
        cc_used += span(h.len);
        cc_count++;
        off += span(h.len);
    }
    *end = off;
    return 0;
}

const uint8_t *cc_get(const char *path, int *out_len)
{
    vfile *f;
    uint8_t *buf;
    uint32_t len, h1 = 2166136261u, h2 = 5381, end, off, done;
    const uint8_t *p;
    int n;
    if (!hal_cc_size()) return 0;
    if (!(f = vfs_open(path, "r"))) return 0;
    len = (uint32_t)vfs_size(f);
    if (len < 48 || span(len) > hal_cc_size() || !(buf = (uint8_t *)malloc(SECT))) { vfs_close(f); return 0; }
    while ((n = vfs_read(f, buf, (int)SECT)) > 0) hash_step(&h1, &h2, buf, (uint32_t)n);
    if ((p = find(h1, h2, len, &end))) { vfs_close(f); free(buf); *out_len = (int)len; return p; }

    /* not there: append it (from the start again when the region is full) */
    off = end + span(len) <= hal_cc_size() ? end : 0;
    vfs_seek(f, 0, 0);
    for (done = 0; done < span(len); done += SECT) {
        uint32_t at = done ? 0 : HEAD, want = SECT - at;
        memset(buf, 0xFF, SECT);
        if (!done) {
            Head h = {0, h1, h2, len};
            h.magic = 0xFFFFFFFFu;               /* stays invalid until the body is in */
            memcpy(buf, &h, sizeof h);
        }
        if (done + at < HEAD + len) {
            n = vfs_read(f, buf + at, (int)want);
            if (n < 0) break;
        }
        if (!hal_cc_write(off + done, buf)) break;
    }
    vfs_close(f);
    if (done < span(len)) { free(buf); return 0; }
    /* the first sector again, now with the magic: the entry is complete */
    memcpy(buf, hal_cc_base() + off, SECT);
    {
        Head h = {MAGIC, h1, h2, len};
        memcpy(buf, &h, sizeof h);
    }
    if (!hal_cc_write(off, buf)) { free(buf); return 0; }
    free(buf);
    if (!(p = find(h1, h2, len, &end))) return 0;    /* checks the copy too */
    *out_len = (int)len;
    return p;
}

void cc_info(uint32_t *size, uint32_t *used, uint32_t *count)
{
    uint32_t end;
    *size = hal_cc_size();
    if (*size) find(0, 0, 0, &end);
    else cc_used = cc_count = 0;
    *used = cc_used;
    *count = cc_count;
}

int cc_clear(void)
{
    uint8_t *buf;
    if (!hal_cc_size() || !(buf = (uint8_t *)malloc(SECT))) return 0;
    memset(buf, 0xFF, SECT);
    hal_cc_write(0, buf);
    free(buf);
    return 1;
}

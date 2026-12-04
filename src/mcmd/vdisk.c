/* vdisk.c - drive C: is an SD folder, shown to DOS as a FAT16 hard disk.
 *
 * At start the folder is read and a disk is made up around it: an MBR,
 * one FAT16 partition, a FAT that gives every file one run of clusters,
 * and directories that point at them. The tables (FAT, root directory,
 * long names) live in PSRAM after the guest's RAM; the files' data stays
 * in the SD files and is read from there. When DOS writes:
 *   - a cluster that belongs to an SD file is written into that file,
 *   - any other cluster goes to a scratch file (MCMD_PKG/cdrive.tmp).
 * When MCMD ends, vdisk_sync walks DOS's directories and makes the folder
 * match: new and changed files are written out (to NAME.~mc, then renamed
 * over the old ones), files DOS deleted are deleted, new folders are made.
 * Long SD names show as 8.3 aliases (LONGNA~1.TXT) and keep their long
 * names when DOS changes them.
 */
#include "mcmd.h"
#if MCMD_ENABLED
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define SEC 512
#define PART 63                     /* the partition starts at LBA 63 */
#define ROOT_ENTS 512
#define ROOT_SECS (ROOT_ENTS * 32 / SEC)
#define ENT_MAX 1024
#define NAME_LEN 128
#define SCRATCH MCMD_PKG "/cdrive.tmp"

typedef struct {
    uint16_t parent;                /* index of the folder it is in */
    uint16_t first, nclus;          /* its clusters (files and folders) */
    uint16_t kid0, nkids;           /* folders: their entries in the table */
    uint8_t isdir, state;           /* state at sync: 0 gone, 1 kept, 2 replaced */
    uint32_t size, fdt;
    char dos[11];
} Ent;

static Ent *ent;                    /* ent[0] is the root folder */
static int nent;
static uint32_t csize, spc, nclus_total, fat_secs, vol_secs, used_clus;
static uint32_t m_fat, m_slot, m_root, m_names, m_end;     /* PSRAM offsets */
static uint32_t nslots;
static vfile *scratch, *cur_f;
static int cur_e = -1, cur_w;
static char base[VFS_PATH];
static int mounted;

/* ---- PSRAM tables ---- */
static uint16_t fat_get(uint32_t c) { uint8_t b[2]; psram_read(m_fat + c * 2, b, 2); return (uint16_t)(b[0] | b[1] << 8); }
static void fat_put(uint32_t c, uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; psram_write(m_fat + c * 2, b, 2); }
static uint16_t slot_get(uint32_t c) { uint8_t b[2]; psram_read(m_slot + c * 2, b, 2); return (uint16_t)(b[0] | b[1] << 8); }
static void slot_put(uint32_t c, uint16_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; psram_write(m_slot + c * 2, b, 2); }
static void name_get(int i, char *out) { psram_read(m_names + (uint32_t)i * NAME_LEN, out, NAME_LEN); out[NAME_LEN - 1] = 0; }
static void name_put(int i, const char *s)
{
    char b[NAME_LEN];
    memset(b, 0, sizeof b);
    snprintf(b, sizeof b, "%s", s);
    psram_write(m_names + (uint32_t)i * NAME_LEN, b, NAME_LEN);
}

/* the SD path of entry i */
static void ent_path(int i, char *out, int cap)
{
    char nm[NAME_LEN];
    if (i == 0) { snprintf(out, (size_t)cap, "%s", base); return; }
    ent_path(ent[i].parent, out, cap);
    name_get(i, nm);
    snprintf(out + strlen(out), (size_t)(cap - (int)strlen(out)), "/%s", nm);
}

uint32_t vdisk_sectors(void) { return mounted ? PART + vol_secs : 0; }
uint32_t vdisk_meta_bytes(void) { return mounted ? m_end - m_fat : 0; }

/* ---- 8.3 names ---- */
static int dos_char(int c)
{
    return isalnum(c) || (c && strchr("!#$%&'()-@^_`{}~", c));
}

static int sibling_has(int kid0, int n, const char *d11)
{
    int i;
    for (i = 0; i < n; i++) if (!memcmp(ent[kid0 + i].dos, d11, 11)) return 1;
    return 0;
}

static void make83(const char *name, int kid0, int n, char *d)
{
    const char *dot = strrchr(name, '.');
    int bl = dot ? (int)(dot - name) : (int)strlen(name), el = dot ? (int)strlen(dot + 1) : 0, i, k, ok = 1;
    if (bl < 1 || bl > 8 || el > 3 || name[0] == '.') ok = 0;
    for (i = 0; ok && i < bl; i++) if (!dos_char((unsigned char)name[i])) ok = 0;
    for (i = 0; ok && i < el; i++) if (!dos_char((unsigned char)dot[1 + i])) ok = 0;
    memset(d, ' ', 11);
    if (ok) {
        for (i = 0; i < bl; i++) d[i] = (char)toupper((unsigned char)name[i]);
        for (i = 0; i < el; i++) d[8 + i] = (char)toupper((unsigned char)dot[1 + i]);
        if (!sibling_has(kid0, n, d)) return;
    }
    /* an alias: up to 6 characters, ~N, and the first 3 of the extension */
    {
        char b6[7];
        int nb = 0, num;
        for (i = 0; i < bl && nb < 6; i++)
            if (dos_char((unsigned char)name[i])) b6[nb++] = (char)toupper((unsigned char)name[i]);
        if (!nb) b6[nb++] = '_';
        memset(d + 8, ' ', 3);
        for (i = 0, k = 0; dot && dot[1 + i] && k < 3; i++)
            if (dos_char((unsigned char)dot[1 + i])) d[8 + k++] = (char)toupper((unsigned char)dot[1 + i]);
        for (num = 1; num < 10000; num++) {
            char tail[8];
            int tl = snprintf(tail, sizeof tail, "~%d", num), keep = nb;
            if (keep + tl > 8) keep = 8 - tl;
            memset(d, ' ', 8);
            memcpy(d, b6, (size_t)keep);
            memcpy(d + keep, tail, (size_t)tl);
            if (!sibling_has(kid0, n, d)) return;
        }
    }
}

static void dos_to_name(const char *d, char *out)
{
    int i, n = 0;
    for (i = 0; i < 8 && d[i] != ' '; i++) out[n++] = d[i];
    if (d[8] != ' ') {
        out[n++] = '.';
        for (i = 8; i < 11 && d[i] != ' '; i++) out[n++] = d[i];
    }
    out[n] = 0;
    if (out[0] == 0x05) out[0] = (char)0xE5;
}

/* ---- reading the folder ---- */
static int scan(char *err, int cap)
{
    int q;
    nent = 1;
    memset(&ent[0], 0, sizeof ent[0]);
    ent[0].isdir = 1;
    for (q = 0; q < nent; q++) {                  /* breadth first: a folder's entries sit together */
        char path[VFS_PATH];
        void *d;
        vdirent e;
        if (!ent[q].isdir) continue;
        ent_path(q, path, sizeof path);
        ent[q].kid0 = (uint16_t)nent;
        ent[q].nkids = 0;
        if (!(d = vfs_opendir(path))) continue;
        while (vfs_readdir(d, &e) == 1) {
            Ent *x;
            if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
            if (strlen(e.name) >= NAME_LEN || strlen(path) + strlen(e.name) + 8 >= VFS_PATH) continue;
            { size_t l = strlen(e.name); if (l > 4 && !strcmp(e.name + l - 4, ".~mc")) continue; }
            if (q == 0 && ent[q].nkids >= ROOT_ENTS - 1) continue;
            if (nent >= ENT_MAX) { vfs_closedir(d); snprintf(err, (size_t)cap, "more than %d files and folders in %s", ENT_MAX, base); return 0; }
            x = &ent[nent];
            memset(x, 0, sizeof *x);
            x->parent = (uint16_t)q;
            x->isdir = (uint8_t)(e.isdir != 0);
            x->size = e.isdir ? 0 : e.size;
            x->fdt = e.fdt;
            make83(e.name, ent[q].kid0, ent[q].nkids, x->dos);
            name_put(nent, e.name);
            nent++;
            ent[q].nkids++;
        }
        vfs_closedir(d);
    }
    return 1;
}

/* ---- the disk's fixed sectors ---- */
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

static void chs(uint8_t *p, uint32_t lba)
{
    uint32_t c = lba / (16 * 63), h = (lba / 63) % 16, s = lba % 63 + 1;
    if (c > 1023) { p[0] = 0xFE; p[1] = 0xFF; p[2] = 0xFF; return; }
    p[0] = (uint8_t)h; p[1] = (uint8_t)(s | ((c >> 2) & 0xC0)); p[2] = (uint8_t)c;
}

static void mbr(uint8_t *s)
{
    uint8_t *p = s + 0x1BE;
    memset(s, 0, SEC);
    s[0] = 0xCD; s[1] = 0x18;                     /* INT 18h: not bootable on its own */
    p[0] = 0x80;
    chs(p + 1, PART);
    p[4] = vol_secs < 65536 ? 0x04 : 0x06;
    chs(p + 5, PART + vol_secs - 1);
    put32(p + 8, PART);
    put32(p + 12, vol_secs);
    s[510] = 0x55; s[511] = 0xAA;
}

static void bootsec(uint8_t *s)
{
    memset(s, 0, SEC);
    s[0] = 0xEB; s[1] = 0x3C; s[2] = 0x90;
    memcpy(s + 3, "MCMD1.0 ", 8);
    put16(s + 11, SEC);
    s[13] = (uint8_t)spc;
    put16(s + 14, 1);
    s[16] = 2;
    put16(s + 17, ROOT_ENTS);
    put16(s + 19, vol_secs < 65536 ? vol_secs : 0);
    s[21] = 0xF8;
    put16(s + 22, fat_secs);
    put16(s + 24, 63);
    put16(s + 26, 16);
    put32(s + 28, PART);
    put32(s + 32, vol_secs < 65536 ? 0 : vol_secs);
    s[36] = 0x80;
    s[38] = 0x29;
    put32(s + 39, 0x4D434D44);
    memcpy(s + 43, "MCMD       ", 11);
    memcpy(s + 54, "FAT16   ", 8);
    s[62] = 0xCD; s[63] = 0x18;
    s[510] = 0x55; s[511] = 0xAA;
}

static void dirent(uint8_t *p, const char *d11, int attr, uint32_t first, uint32_t size, uint32_t fdt)
{
    memset(p, 0, 32);
    memcpy(p, d11, 11);
    p[11] = (uint8_t)attr;
    if (!fdt) fdt = (uint32_t)((46 << 9 | 1 << 5 | 1) << 16);       /* 2026-01-01 */
    put16(p + 22, fdt & 0xFFFF);
    put16(p + 24, fdt >> 16);
    put16(p + 26, first);
    put32(p + 28, size);
}

/* ---- cluster data ---- */
static uint32_t data_lba(void) { return 1 + 2 * fat_secs + ROOT_SECS; }

static void close_cur(void) { if (cur_f) vfs_close(cur_f); cur_f = 0; cur_e = -1; }

/* the file whose original clusters hold cluster c, or -1 (files got
 * their clusters in table order, so fidx is sorted) */
static uint16_t *fidx;
static int nfidx;

static int owner(uint32_t c)
{
    int lo = 0, hi = nfidx - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        Ent *x = &ent[fidx[mid]];
        if (c < x->first) hi = mid - 1;
        else if (c >= (uint32_t)x->first + x->nclus) lo = mid + 1;
        else return fidx[mid];
    }
    return -1;
}

static int open_ent(int e, int write)
{
    char path[VFS_PATH];
    if (cur_e == e && cur_f && (cur_w || !write)) return 1;
    close_cur();
    ent_path(e, path, sizeof path);
    if (!(cur_f = vfs_open(path, write ? "r+" : "r"))) return 0;
    cur_e = e; cur_w = write;
    return 1;
}

static void data_read(uint32_t c, uint32_t off, uint8_t *buf, int n)
{
    uint16_t s = slot_get(c);
    int e, got;
    memset(buf, 0, (size_t)n);
    if (s) {
        vfs_seek(scratch, (int32_t)((uint32_t)(s - 1) * csize + off), 0);
        vfs_read(scratch, buf, n);
        return;
    }
    if ((e = owner(c)) < 0) return;
    if (!open_ent(e, 0)) return;
    vfs_seek(cur_f, (int32_t)((c - ent[e].first) * csize + off), 0);
    got = vfs_read(cur_f, buf, n);
    (void)got;
}

static int data_write(uint32_t c, uint32_t off, const uint8_t *buf, int n)
{
    uint16_t s = slot_get(c);
    int e;
    if (!s && (e = owner(c)) >= 0 && open_ent(e, 1)) {       /* into the SD file */
        vfs_seek(cur_f, (int32_t)((c - ent[e].first) * csize + off), 0);
        return vfs_write(cur_f, buf, n) == n ? 0 : 1;
    }
    if (!s) {                                                /* a new scratch cluster */
        static const uint8_t z[SEC];
        uint32_t k;
        if (nslots >= 0xFFFE) return 1;
        s = (uint16_t)++nslots;
        vfs_seek(scratch, (int32_t)((uint32_t)(s - 1) * csize), 0);
        for (k = 0; k < csize; k += SEC) vfs_write(scratch, z, SEC);
        slot_put(c, s);
    }
    vfs_seek(scratch, (int32_t)((uint32_t)(s - 1) * csize + off), 0);
    return vfs_write(scratch, buf, n) == n ? 0 : 1;
}

/* ---- sectors ---- */
static int sector_rw(uint32_t lba, uint8_t *buf, int write)
{
    uint32_t r;
    if (lba < PART) {
        if (write) return 0;                      /* the MBR area: writes are dropped */
        if (lba == 0) mbr(buf); else memset(buf, 0, SEC);
        return 0;
    }
    r = lba - PART;
    if (r >= vol_secs) return 1;
    if (r == 0) { if (!write) bootsec(buf); return 0; }
    if (r < 1 + 2 * fat_secs) {                   /* both FATs are the same table */
        uint32_t o = ((r - 1) % fat_secs) * SEC;
        if (write) psram_write(m_fat + o, buf, SEC); else psram_read(m_fat + o, buf, SEC);
        return 0;
    }
    if (r < data_lba()) {
        uint32_t o = (r - 1 - 2 * fat_secs) * SEC;
        if (write) psram_write(m_root + o, buf, SEC); else psram_read(m_root + o, buf, SEC);
        return 0;
    }
    r -= data_lba();
    {
        uint32_t c = r / spc + 2, off = (r % spc) * SEC;
        if (c >= nclus_total + 2) return 1;
        if (write) return data_write(c, off, buf, SEC);
        data_read(c, off, buf, SEC);
    }
    return 0;
}

int vdisk_read(uint32_t lba, int count, uint32_t addr)
{
    uint8_t buf[SEC];
    int i;
    for (i = 0; i < count; i++) {
        if (sector_rw(lba + (uint32_t)i, buf, 0)) return 1;
        gmem_write(addr + (uint32_t)i * SEC, buf, SEC);
    }
    return 0;
}

int vdisk_write(uint32_t lba, int count, uint32_t addr)
{
    uint8_t buf[SEC];
    int i;
    for (i = 0; i < count; i++) {
        gmem_read(addr + (uint32_t)i * SEC, buf, SEC);
        if (sector_rw(lba + (uint32_t)i, buf, 1)) return 1;
    }
    return 0;
}

/* ---- mounting ---- */
int vdisk_mount(const char *folder, char *err, int cap)
{
    int isdir = 0, i;
    uint32_t need = 0, c, k;
    uint8_t blk[SEC];
    vdisk_unmount();
    snprintf(base, sizeof base, "%s", folder);
    if (!vfs_stat(base, &isdir, 0) || !isdir) { snprintf(err, (size_t)cap, "the C: folder %s does not exist", base); return 0; }
    if (!strncmp(SCRATCH, base, strlen(base)) && (SCRATCH[strlen(base)] == '/')) {
        snprintf(err, (size_t)cap, "the C: folder cannot hold %s", SCRATCH); return 0;
    }
    if (!(ent = (Ent *)calloc(ENT_MAX, sizeof *ent))) { snprintf(err, (size_t)cap, "out of memory for the file table"); return 0; }
    /* the long names go to PSRAM first, before the sizes are known */
    m_names = gmem_meta_base;
    if (m_names + (uint32_t)ENT_MAX * NAME_LEN > psram_size()) { snprintf(err, (size_t)cap, "PSRAM too small"); free(ent); ent = 0; return 0; }
    if (!scan(err, cap)) { free(ent); ent = 0; return 0; }
    /* cluster size: the smallest that keeps it under 32000 clusters with 32 MB free */
    for (csize = 2048; csize <= 32768; csize *= 2) {
        uint64_t total = 0;
        for (i = 1; i < nent; i++)
            total += ent[i].isdir ? ((ent[i].nkids + 2) * 32u + csize - 1) / csize : (ent[i].size + csize - 1) / csize;
        need = (uint32_t)total;
        nclus_total = need + (32u << 20) / csize;
        if (nclus_total <= 32000 || csize == 32768) break;
    }
    if (nclus_total > 65000) { snprintf(err, (size_t)cap, "%s holds too much for a FAT16 disk (2 GB)", base); free(ent); ent = 0; return 0; }
    spc = csize / SEC;
    fat_secs = ((nclus_total + 2) * 2 + SEC - 1) / SEC;
    vol_secs = 1 + 2 * fat_secs + ROOT_SECS + nclus_total * spc;
    m_fat = m_names + (uint32_t)ENT_MAX * NAME_LEN;
    m_slot = m_fat + fat_secs * SEC;
    m_root = m_slot + (nclus_total + 2) * 2;
    m_end = m_root + ROOT_SECS * SEC;
    if (m_end > psram_size()) { snprintf(err, (size_t)cap, "PSRAM too small for the disk tables"); free(ent); ent = 0; return 0; }
    memset(blk, 0, sizeof blk);
    for (k = m_fat; k < m_end; k += SEC) psram_write(k, blk, SEC);
    if (!(scratch = vfs_open(SCRATCH, "w+"))) {
        snprintf(err, (size_t)cap, "cannot make %s: %s", SCRATCH, vfs_error()); free(ent); ent = 0; return 0;
    }
    nslots = 0;
    mounted = 1;
    /* clusters in table order; a folder's clusters go to scratch */
    fat_put(0, 0xFFF8); fat_put(1, 0xFFFF);
    c = 2;
    for (i = 1; i < nent; i++) {
        Ent *x = &ent[i];
        uint32_t n = x->isdir ? ((x->nkids + 2) * 32u + csize - 1) / csize : (x->size + csize - 1) / csize;
        x->first = (uint16_t)(n ? c : 0);
        x->nclus = (uint16_t)n;
        for (k = 0; k < n; k++) fat_put(c + k, (uint16_t)(k + 1 < n ? c + k + 1 : 0xFFFF));
        c += n;
    }
    used_clus = c - 2;
    if (!(fidx = (uint16_t *)malloc((size_t)nent * sizeof *fidx))) { vdisk_unmount(); snprintf(err, (size_t)cap, "out of memory"); return 0; }
    nfidx = 0;
    for (i = 1; i < nent; i++) if (!ent[i].isdir && ent[i].nclus) fidx[nfidx++] = (uint16_t)i;
    /* the directories */
    for (i = 0; i < nent; i++) {
        Ent *x = &ent[i];
        int j, at = 0;
        uint8_t e32[32];
        if (!x->isdir) continue;
        if (i == 0) {
            dirent(e32, "MCMD       ", 0x08, 0, 0, 0);
            psram_write(m_root, e32, 32);
            at = 1;
        } else {
            uint32_t pc = x->parent ? ent[x->parent].first : 0;
            dirent(e32, ".          ", 0x10, x->first, 0, x->fdt);
            data_write(x->first, 0, e32, 32);
            dirent(e32, "..         ", 0x10, pc, 0, x->fdt);
            data_write(x->first, 32, e32, 32);
            at = 2;
        }
        for (j = 0; j < x->nkids; j++, at++) {
            Ent *y = &ent[x->kid0 + j];
            dirent(e32, y->dos, y->isdir ? 0x10 : 0x20, y->first, y->size, y->fdt);
            if (i == 0) psram_write(m_root + (uint32_t)at * 32, e32, 32);
            else data_write(x->first + (uint32_t)at * 32 / csize, (uint32_t)at * 32 % csize, e32, 32);
        }
    }
    return 1;
}

void vdisk_unmount(void)
{
    close_cur();
    if (scratch) { vfs_close(scratch); scratch = 0; vfs_remove(SCRATCH); }
    free(ent); ent = 0;
    free(fidx); fidx = 0;
    nent = nfidx = 0;
    mounted = 0;
}

void vdisk_info(char *out, int cap)
{
    if (!mounted) { snprintf(out, (size_t)cap, "C: not mounted"); return; }
    snprintf(out, (size_t)cap, "C: = %s, %lu MB FAT16, %u KB clusters, %d entries, %lu KB written to scratch",
             base, (unsigned long)((uint64_t)vol_secs * SEC >> 20), (unsigned)(csize / 1024), nent - 1,
             (unsigned long)(nslots * csize / 1024));
}

/* ---- sync ---- */
typedef struct Pend { struct Pend *next; char tmp[VFS_PATH], to[VFS_PATH]; } Pend;
static Pend *pend;
static int s_new, s_changed, s_deleted, s_errors;

/* the file at `first` with `size` bytes, read through the disk, to path */
static int copy_out(uint32_t first, uint32_t size, const char *path)
{
    vfile *f = vfs_open(path, "w");
    uint8_t buf[SEC];
    uint32_t c = first, done = 0;
    if (!f) return 0;
    while (done < size && c >= 2 && c < nclus_total + 2) {
        uint32_t off;
        for (off = 0; off < csize && done < size; off += SEC) {
            int n = size - done > SEC ? SEC : (int)(size - done);
            data_read(c, off, buf, SEC);
            if (vfs_write(f, buf, n) != n) { vfs_close(f); return 0; }
            done += (uint32_t)n;
        }
        c = fat_get(c);
    }
    vfs_close(f);
    return done == size;
}

/* 1 if the file is still exactly its original run of SD clusters */
static int untouched(Ent *o, uint32_t first, uint32_t size)
{
    uint32_t k;
    if (o->first != first || o->size != size) return 0;
    for (k = 0; k < o->nclus; k++) {
        uint16_t nx = fat_get(o->first + k);
        if (slot_get(o->first + k)) return 0;
        if (k + 1 < o->nclus ? nx != o->first + k + 1 : nx < 0xFFF8) return 0;
    }
    return 1;
}

static int find_kid(int dir, const char *d11, int isdir)
{
    int j;
    if (dir < 0) return -1;
    for (j = 0; j < ent[dir].nkids; j++) {
        Ent *y = &ent[ent[dir].kid0 + j];
        if (y->state != 1 && y->isdir == isdir && !memcmp(y->dos, d11, 11)) return ent[dir].kid0 + j;
    }
    return -1;
}

static void walk(uint32_t first, const char *path, int orig, int depth)
{
    uint32_t c = first, n = 0, i;
    uint8_t e[32];
    if (depth > 16) return;
    for (;;) {
        if (first == 0) {                          /* the root directory */
            if (n >= ROOT_ENTS) break;
            psram_read(m_root + n * 32, e, 32);
        } else {
            uint32_t off = (n * 32) % csize;
            if (n && off == 0) { c = fat_get(c); if (c < 2 || c >= nclus_total + 2) break; }
            data_read(c, off, e, 32);
        }
        n++;
        if (e[0] == 0) break;
        if (e[0] == 0xE5 || e[0] == '.' || (e[11] & 0x08) || e[11] == 0x0F) continue;
        {
            char nm[16], to[VFS_PATH], tmp[VFS_PATH];
            uint32_t fc = (uint32_t)(e[26] | e[27] << 8), size = (uint32_t)(e[28] | e[29] << 8 | e[30] << 16 | (uint32_t)e[31] << 24);
            int isdir = (e[11] & 0x10) != 0, o = find_kid(orig, (const char *)e, isdir);
            dos_to_name((const char *)e, nm);
            if (o >= 0) ent_path(o, to, sizeof to);
            else snprintf(to, sizeof to, "%s/%s", path, nm);
            if (isdir) {
                if (o >= 0) ent[o].state = 1;
                else if (vfs_mkdir(to)) s_new++; else s_errors++;
                if (fc) walk(fc, to, o, depth + 1);
                continue;
            }
            if (o >= 0 && untouched(&ent[o], fc, size)) { ent[o].state = 1; continue; }
            if (o >= 0) { ent[o].state = 2; s_changed++; } else s_new++;
            if (strlen(to) + 5 >= VFS_PATH) { s_errors++; continue; }
            memcpy(tmp, to, strlen(to));
            memcpy(tmp + strlen(to), ".~mc", 5);
            if (!copy_out(fc, size, tmp)) { s_errors++; vfs_remove(tmp); continue; }
            {
                Pend *p = (Pend *)malloc(sizeof *p);
                if (!p) { s_errors++; continue; }
                snprintf(p->tmp, sizeof p->tmp, "%s", tmp);
                snprintf(p->to, sizeof p->to, "%s", to);
                p->next = pend; pend = p;
            }
        }
        (void)i;
    }
}

int vdisk_sync(char *msg, int cap)
{
    int i;
    if (!mounted) { snprintf(msg, (size_t)cap, "nothing to sync"); return 0; }
    pend = 0;
    s_new = s_changed = s_deleted = s_errors = 0;
    for (i = 0; i < nent; i++) ent[i].state = 0;
    ent[0].state = 1;
    walk(0, base, 0, 0);
    close_cur();
    /* what DOS deleted: files first, then folders, deepest first */
    for (i = nent - 1; i > 0; i--) {
        char path[VFS_PATH];
        if (ent[i].state != 0) continue;
        ent_path(i, path, sizeof path);
        if (vfs_remove(path)) s_deleted++; else if (!ent[i].isdir) s_errors++;
    }
    while (pend) {
        Pend *p = pend;
        pend = p->next;
        vfs_remove(p->to);
        if (!vfs_rename(p->tmp, p->to)) s_errors++;
        free(p);
    }
    vfs_sync();
    snprintf(msg, (size_t)cap, "C: saved to %s: %d new, %d changed, %d deleted%s", base, s_new, s_changed, s_deleted,
             s_errors ? " (some could not be written)" : "");
    return s_errors ? 1 : 0;
}
#endif

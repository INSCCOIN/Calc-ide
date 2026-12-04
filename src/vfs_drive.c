/* vfs_drive.c - drive letters and FAT image drives.
 *
 * The public vfs_* API lives here. Paths are routed by their drive:
 *
 *   /dir/file, C:/dir/file, sd:/x   the SD card (the platform backend)
 *   D:/dir/file ... Z:/dir/file     a FAT image file mounted with `mount`
 *
 * Image drives use FatFs volumes 1-4; their sectors are read from and
 * written to the image file through this same API, so an image can live
 * on the SD card (or even inside another image). On the host build the
 * SD card itself can also be an image (`calcide --image card.img`): then
 * the root is FatFs volume 0 (see platform/posix/diskio_posix.c).
 */
#include "vfs.h"
#include "vfs_backend.h"
#include "ff.h"
#include "diskio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* the backend, under its vfs_sd_* names */
int    vfs_sd_mount(void);
int    vfs_sd_unmount(void);
int    vfs_sd_mounted(void);
int    vfs_sd_sync(void);
vfs_sd_file *vfs_sd_open(const char *path, const char *mode);
int    vfs_sd_read(vfs_sd_file *f, void *buf, int n);
int    vfs_sd_write(vfs_sd_file *f, const void *buf, int n);
int    vfs_sd_seek(vfs_sd_file *f, int32_t off, int whence);
int32_t vfs_sd_tell(vfs_sd_file *f);
int32_t vfs_sd_size(vfs_sd_file *f);
int    vfs_sd_eof(vfs_sd_file *f);
int    vfs_sd_flush(vfs_sd_file *f);
int    vfs_sd_close(vfs_sd_file *f);
int    vfs_sd_stat(const char *path, int *isdir, uint32_t *size);
int    vfs_sd_mkdir(const char *path);
int    vfs_sd_remove(const char *path);
int    vfs_sd_rename(const char *from, const char *to);
void  *vfs_sd_opendir(const char *path);
int    vfs_sd_readdir(void *d, vdirent *e);
void   vfs_sd_closedir(void *d);
int    vfs_sd_space(uint32_t *total_kb, uint32_t *free_kb);
const char *vfs_sd_fstype(void);
int    vfs_sd_label(char *buf, int n);
const char *vfs_sd_error(void);

#define NDRV 4                      /* image drives: FatFs volumes 1..4 */

typedef struct {
    char letter;                    /* 0 = free slot */
    char path[VFS_PATH];            /* the image file */
    vfile *back;
    uint32_t sectors;
    int ro, mounted;
    FATFS fs;
} Drive;

static Drive drv[NDRV];
int vfs_root_is_image;              /* host --image: the SD card is volume 0 */
static FATFS root_fs;
static int root_mounted;

static FRESULT flast;
static char msg[96];
static int err_from_sd;             /* which error vfs_error() reports */

struct vfile { int fat; vfs_sd_file *sd; FIL fil; };
typedef struct { int fat; void *sd; DIR d; } Dir;

static void set_msg(const char *m) { snprintf(msg, sizeof msg, "%s", m); err_from_sd = 0; flast = FR_OK; }

static const char *fr_text(FRESULT r)
{
    switch (r) {
    case FR_OK: return "ok";
    case FR_DISK_ERR: return "disk error";
    case FR_NOT_READY: return "drive not ready";
    case FR_NO_FILE: return "file not found";
    case FR_NO_PATH: return "path not found";
    case FR_INVALID_NAME: return "invalid name";
    case FR_DENIED: return "access denied (directory not empty, or drive full?)";
    case FR_EXIST: return "already exists";
    case FR_WRITE_PROTECTED: return "drive is read-only";
    case FR_NO_FILESYSTEM: return "no FAT file system";
    case FR_INVALID_DRIVE: return "no such drive";
    case FR_MKFS_ABORTED: return "image too small or too large to format";
    case FR_TOO_MANY_OPEN_FILES: return "too many open files";
    case FR_INVALID_OBJECT: return "invalid file";
    case FR_NOT_ENOUGH_CORE: return "out of memory";
    default: return "file system error";
    }
}

const char *vfs_error(void)
{
    if (err_from_sd) return vfs_sd_error();
    if (msg[0]) return msg;
    return fr_text(flast);
}

/* remember a failure; success leaves the last error alone, so cleanup
 * after a failed step doesn't hide the reason */
static int fr(FRESULT r) { if (r != FR_OK) { flast = r; msg[0] = 0; err_from_sd = 0; } return r == FR_OK; }
static void from_sd(void) { err_from_sd = 1; }

static Drive *find(char letter)
{
    int i;
    letter = (char)toupper((unsigned char)letter);
    for (i = 0; i < NDRV; i++) if (drv[i].letter == letter && drv[i].mounted) return &drv[i];
    return 0;
}

/* Where does a path go? 0: the SD backend (path in *rest), 1: FatFs with
 * "N:/..." in fpath, -1: no such drive. */
static int route(const char *path, char *fpath, const char **rest)
{
    const char *p = path;
    int vol = -1;
    if (p[0] && p[1] == ':' && isalpha((unsigned char)p[0])) {
        char L = (char)toupper((unsigned char)p[0]);
        p += 2;
        if (L != 'C') {
            Drive *d = find(L);
            if (!d) { char m[40]; snprintf(m, sizeof m, "drive %c: is not mounted", L); set_msg(m); return -1; }
            vol = (int)(d - drv) + 1;
        }
    } else if (!strncasecmp(p, "sd:", 3)) p += 3;
    if (vol < 0 && vfs_root_is_image) vol = 0;
    if (vol < 0) { *rest = p[0] ? p : "/"; return 0; }
    {
        /* FatFs path, with doubled slashes folded */
        int n = snprintf(fpath, VFS_PATH + 8, "%d:", vol);
        if (*p != '/') fpath[n++] = '/';
        for (; *p && n < VFS_PATH + 6; p++) {
            if (*p == '/' && n > 0 && fpath[n - 1] == '/') continue;
            fpath[n++] = *p;
        }
        fpath[n] = 0;
    }
    return 1;
}

static void volname(const Drive *d, char *vol) { vol[0] = (char)('1' + (d - drv)); vol[1] = ':'; vol[2] = 0; }

static int is_root(const char *fpath) { return fpath[2] == 0 || (fpath[2] == '/' && fpath[3] == 0); }

/* ------------------------------------------------------------------ */
/* FatFs disk access for image drives (called from the diskio drivers) */
/* ------------------------------------------------------------------ */

static Drive *dslot(BYTE pdrv) { return pdrv >= 1 && pdrv <= NDRV && drv[pdrv - 1].back ? &drv[pdrv - 1] : 0; }

DSTATUS img_disk_status(BYTE pdrv)
{
    Drive *d = dslot(pdrv);
    if (!d) return STA_NOINIT;
    return d->ro ? STA_PROTECT : 0;
}

DRESULT img_disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    Drive *d = dslot(pdrv);
    int n = (int)count * 512;
    if (!d) return RES_NOTRDY;
    if (sector + count > d->sectors) return RES_PARERR;
    if (vfs_seek(d->back, (int32_t)(sector * 512), 0) != 0) return RES_ERROR;
    return vfs_read(d->back, buff, n) == n ? RES_OK : RES_ERROR;
}

DRESULT img_disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    Drive *d = dslot(pdrv);
    int n = (int)count * 512;
    if (!d) return RES_NOTRDY;
    if (d->ro) return RES_WRPRT;
    if (sector + count > d->sectors) return RES_PARERR;
    if (vfs_seek(d->back, (int32_t)(sector * 512), 0) != 0) return RES_ERROR;
    return vfs_write(d->back, buff, n) == n ? RES_OK : RES_ERROR;
}

DRESULT img_disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    Drive *d = dslot(pdrv);
    if (!d) return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC: return vfs_flush(d->back) == 0 ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT: *(LBA_t *)buff = d->sectors; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD *)buff = 512; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD *)buff = 1; return RES_OK;
    default: return RES_PARERR;
    }
}

/* ------------------------------------------------------------------ */
/* mounting                                                            */
/* ------------------------------------------------------------------ */

static int attach(Drive *d, const char *img, int ro)
{
    int32_t size;
    d->back = vfs_open(img, ro ? "r" : "r+");
    if (!d->back) return 0;
    size = vfs_size(d->back);
    if (size < 64 * 512) { vfs_close(d->back); d->back = 0; set_msg("image is too small (or over 2 GB)"); return 0; }
    d->sectors = (uint32_t)size / 512;
    d->ro = ro;
    snprintf(d->path, sizeof d->path, "%s", img);
    return 1;
}

static void detach(Drive *d)
{
    if (d->back) vfs_close(d->back);
    memset(d, 0, sizeof *d);
}

int vfs_drive_mount(const char *img, char letter, int ro)
{
    Drive *d = 0;
    char vol[4];
    int i;
    letter = (char)toupper((unsigned char)letter);
    if (letter < 'D' || letter > 'Z') { set_msg("use a drive letter from D: to Z:"); return 0; }
    if (find(letter)) { char m[40]; snprintf(m, sizeof m, "%c: is already mounted", letter); set_msg(m); return 0; }
    for (i = 0; i < NDRV; i++) {
        if (drv[i].mounted && !strcmp(drv[i].path, img)) { char m[60]; snprintf(m, sizeof m, "that image is already %c:", drv[i].letter); set_msg(m); return 0; }
        if (!d && !drv[i].back) d = &drv[i];
    }
    if (!d) { set_msg("all 4 image drives are in use"); return 0; }
    if (img[0] && img[1] == ':' && toupper((unsigned char)img[0]) == letter) { set_msg("an image cannot hold its own drive"); return 0; }
    if (!attach(d, img, ro)) return 0;
    volname(d, vol);
    if (!fr(f_mount(&d->fs, vol, 1))) {
        if (flast == FR_NO_FILESYSTEM) set_msg("no FAT file system in the image (make one with mkimg)");
        detach(d);
        return 0;
    }
    d->letter = letter;
    d->mounted = 1;
    return 1;
}

int vfs_drive_unmount(char letter)
{
    Drive *d = find(letter);
    char vol[4];
    int i;
    if (!d) { char m[40]; snprintf(m, sizeof m, "%c: is not mounted", toupper((unsigned char)letter)); set_msg(m); return 0; }
    for (i = 0; i < NDRV; i++)
        if (drv[i].mounted && drv[i].path[0] == d->letter && drv[i].path[1] == ':') {
            char m[60];
            snprintf(m, sizeof m, "%c: holds the image of %c: - unmount that first", d->letter, drv[i].letter);
            set_msg(m);
            return 0;
        }
    volname(d, vol);
    f_mount(0, vol, 0);
    if (d->back) vfs_flush(d->back);
    detach(d);
    if (vfs_cwd[0] == letter && vfs_cwd[1] == ':') strcpy(vfs_cwd, "/");
    return 1;
}

int vfs_drive_info(int i, char *letter, const char **img, int *ro)
{
    if (i < 0 || i >= NDRV || !drv[i].mounted) return 0;
    if (letter) *letter = drv[i].letter;
    if (img) *img = drv[i].path;
    if (ro) *ro = drv[i].ro;
    return 1;
}

int vfs_drive_count(void) { return NDRV; }

/* Make a FAT image file of `mb` megabytes and format it. */
int vfs_mkimage(const char *path, uint32_t mb, const char *label)
{
    Drive *d = 0;
    vfile *f;
    uint8_t zero[512];
    char vol[4];
    void *work;
    MKFS_PARM opt = {FM_ANY | FM_SFD, 0, 0, 0, 0};
    int i, ok;
    if (mb < 1 || mb > 2047) { set_msg("size must be 1 to 2047 MB"); return 0; }
    for (i = 0; i < NDRV; i++) if (!drv[i].back) { d = &drv[i]; break; }
    if (!d) { set_msg("unmount a drive first (all 4 slots are in use)"); return 0; }
    if (!(f = vfs_open(path, "w"))) return 0;
    memset(zero, 0, sizeof zero);
    /* the first sectors are written; the rest just extends the file */
    ok = 1;
    for (i = 0; i < 64 && ok; i++) ok = vfs_write(f, zero, 512) == 512;
    if (ok) ok = vfs_seek(f, (int32_t)(mb * 1024u * 1024u - 512), 0) == 0 && vfs_write(f, zero, 512) == 512;
    vfs_close(f);
    if (!ok) { vfs_remove(path); set_msg("could not write the image (disk full?)"); return 0; }
    if (!attach(d, path, 0)) return 0;
    volname(d, vol);
    work = malloc(FF_MAX_SS);
    if (!work) { detach(d); set_msg("out of memory"); return 0; }
    ok = fr(f_mkfs(vol, &opt, work, FF_MAX_SS));
    free(work);
    if (ok && label && *label) {
        FATFS *fs = (FATFS *)malloc(sizeof(FATFS));
        char lab[20];
        BYTE *vbr = (BYTE *)malloc(512);
        if (fs && f_mount(fs, vol, 1) == FR_OK) {
            snprintf(lab, sizeof lab, "%s%.11s", vol, label);
            f_setlabel(lab);        /* the root directory entry */
            f_mount(0, vol, 0);
        }
        /* ...and the copy in the boot sector, so fsck and PCs agree */
        if (vbr && img_disk_read((BYTE)(d - drv + 1), vbr, 0, 1) == RES_OK) {
            int at = (vbr[22] | vbr[23]) ? 43 : 71, k;
            for (k = 0; k < 11; k++) vbr[at + k] = label[k] && k < (int)strlen(label) ? (BYTE)toupper((unsigned char)label[k]) : ' ';
            img_disk_write((BYTE)(d - drv + 1), vbr, 0, 1);
        }
        free(vbr);
        free(fs);
    }
    vfs_flush(d->back);
    detach(d);
    return ok;
}

/* ------------------------------------------------------------------ */
/* the public API                                                      */
/* ------------------------------------------------------------------ */

int vfs_mount(void)
{
    if (vfs_root_is_image) {
        if (root_mounted) return 1;
        root_mounted = fr(f_mount(&root_fs, "0:", 1));
        return root_mounted;
    }
    if (!vfs_sd_mount()) { from_sd(); return 0; }
    return 1;
}

int vfs_unmount(void)
{
    int i;
    /* image drives live on the card: let them go first, innermost first */
    for (i = NDRV - 1; i >= 0; i--) if (drv[i].mounted) vfs_drive_unmount(drv[i].letter);
    for (i = 0; i < NDRV; i++) if (drv[i].mounted) vfs_drive_unmount(drv[i].letter);
    if (vfs_root_is_image) { f_mount(0, "0:", 0); root_mounted = 0; return 1; }
    return vfs_sd_unmount();
}

int vfs_mounted(void) { return vfs_root_is_image ? root_mounted : vfs_sd_mounted(); }

int vfs_sync(void)
{
    int i;
    for (i = 0; i < NDRV; i++) if (drv[i].back) vfs_flush(drv[i].back);
    if (vfs_root_is_image) return disk_ioctl(0, CTRL_SYNC, 0) == RES_OK;
    return vfs_sd_sync();
}

vfile *vfs_open(const char *path, const char *mode)
{
    char fp[VFS_PATH + 8];
    const char *rest;
    int r = route(path, fp, &rest);
    vfile *f;
    if (r < 0) return 0;
    if (r == 0 && !vfs_sd_mounted()) { set_msg("no SD card"); return 0; }
    f = (vfile *)calloc(1, sizeof *f);
    if (!f) { set_msg("out of memory"); return 0; }
    if (r == 0) {
        f->sd = vfs_sd_open(rest, mode);
        if (!f->sd) { from_sd(); free(f); return 0; }
        return f;
    } else {
        BYTE m;
        if (mode[0] == 'r') m = FA_READ | (strchr(mode, '+') ? FA_WRITE : 0);
        else if (mode[0] == 'w') m = FA_CREATE_ALWAYS | FA_WRITE | (strchr(mode, '+') ? FA_READ : 0);
        else if (mode[0] == 'a') m = FA_OPEN_APPEND | FA_WRITE | (strchr(mode, '+') ? FA_READ : 0);
        else { free(f); set_msg("bad mode"); return 0; }
        f->fat = 1;
        if (!fr(f_open(&f->fil, fp, m))) { free(f); return 0; }
        return f;
    }
}

int vfs_read(vfile *f, void *buf, int n)
{
    UINT got = 0;
    if (!f->fat) { int r = vfs_sd_read(f->sd, buf, n); if (r < 0) from_sd(); return r; }
    return fr(f_read(&f->fil, buf, (UINT)n, &got)) ? (int)got : -1;
}

int vfs_write(vfile *f, const void *buf, int n)
{
    UINT put = 0;
    if (!f->fat) { int r = vfs_sd_write(f->sd, buf, n); if (r < 0) from_sd(); return r; }
    return fr(f_write(&f->fil, buf, (UINT)n, &put)) ? (int)put : -1;
}

int vfs_seek(vfile *f, int32_t off, int whence)
{
    FSIZE_t base = 0;
    if (!f->fat) return vfs_sd_seek(f->sd, off, whence);
    if (whence == 1) base = f_tell(&f->fil);
    else if (whence == 2) base = f_size(&f->fil);
    if ((int64_t)base + off < 0) return -1;
    return fr(f_lseek(&f->fil, (FSIZE_t)((int64_t)base + off))) ? 0 : -1;
}

int32_t vfs_tell(vfile *f) { return f->fat ? (int32_t)f_tell(&f->fil) : vfs_sd_tell(f->sd); }
int32_t vfs_size(vfile *f) { return f->fat ? (int32_t)f_size(&f->fil) : vfs_sd_size(f->sd); }
int vfs_eof(vfile *f) { return f->fat ? f_eof(&f->fil) : vfs_sd_eof(f->sd); }
int vfs_flush(vfile *f) { if (!f->fat) return vfs_sd_flush(f->sd); return fr(f_sync(&f->fil)) ? 0 : -1; }

int vfs_close(vfile *f)
{
    int r;
    if (!f) return -1;
    if (!f->fat) { r = vfs_sd_close(f->sd); if (r) from_sd(); }
    else r = fr(f_close(&f->fil)) ? 0 : -1;
    free(f);
    return r;
}

int vfs_stat(const char *path, int *isdir, uint32_t *size)
{
    char fp[VFS_PATH + 8];
    const char *rest;
    FILINFO fi;
    int r = route(path, fp, &rest);
    if (r < 0) return 0;
    if (r == 0) { int ok = vfs_sd_stat(rest, isdir, size); if (!ok) from_sd(); return ok; }
    if (!fp[0] || (fp[0] == '0' && !root_mounted)) return 0;
    if (is_root(fp)) { if (isdir) *isdir = 1; if (size) *size = 0; return 1; }
    if (!fr(f_stat(fp, &fi))) return 0;
    if (isdir) *isdir = (fi.fattrib & AM_DIR) != 0;
    if (size) *size = (uint32_t)fi.fsize;
    return 1;
}

int vfs_mkdir(const char *path)
{
    char fp[VFS_PATH + 8];
    const char *rest;
    int r = route(path, fp, &rest);
    if (r < 0) return 0;
    if (r == 0) { int ok = vfs_sd_mkdir(rest); if (!ok) from_sd(); return ok; }
    return fr(f_mkdir(fp));
}

int vfs_remove(const char *path)
{
    char fp[VFS_PATH + 8];
    const char *rest;
    int r = route(path, fp, &rest), i;
    if (r < 0) return 0;
    for (i = 0; i < NDRV; i++)
        if (drv[i].mounted && !strcmp(drv[i].path, path)) { char m[60]; snprintf(m, sizeof m, "it is mounted as %c: - unmount it first", drv[i].letter); set_msg(m); return 0; }
    if (r == 0) { int ok = vfs_sd_remove(rest); if (!ok) from_sd(); return ok; }
    return fr(f_unlink(fp));
}

int vfs_rename(const char *from, const char *to)
{
    char fa[VFS_PATH + 8], fb[VFS_PATH + 8];
    const char *ra, *rb;
    int a = route(from, fa, &ra), b = route(to, fb, &rb);
    FILINFO fi;
    if (a < 0 || b < 0) return 0;
    if (a != b || (a == 1 && fa[0] != fb[0])) { set_msg("cannot rename across drives (use cp, then rm)"); return 0; }
    if (a == 0) { int ok = vfs_sd_rename(ra, rb); if (!ok) from_sd(); return ok; }
    /* FatFs will not replace a file, and the new name has no drive part */
    if (f_stat(fb, &fi) == FR_OK && !(fi.fattrib & AM_DIR)) f_unlink(fb);
    return fr(f_rename(fa, fb));
}

void *vfs_opendir(const char *path)
{
    char fp[VFS_PATH + 8];
    const char *rest;
    int r = route(path, fp, &rest);
    Dir *d;
    if (r < 0) return 0;
    d = (Dir *)calloc(1, sizeof *d);
    if (!d) { set_msg("out of memory"); return 0; }
    if (r == 0) {
        d->sd = vfs_sd_opendir(rest);
        if (!d->sd) { from_sd(); free(d); return 0; }
        return d;
    }
    d->fat = 1;
    if (!fr(f_opendir(&d->d, fp))) { free(d); return 0; }
    return d;
}

int vfs_readdir(void *dp, vdirent *e)
{
    Dir *d = (Dir *)dp;
    FILINFO fi;
    if (!d->fat) return vfs_sd_readdir(d->sd, e);
    for (;;) {
        if (!fr(f_readdir(&d->d, &fi)) || !fi.fname[0]) return 0;
        if (fi.fattrib & (AM_HID | AM_SYS)) continue;
        if (fi.fname[0] == '.') continue;
        snprintf(e->name, sizeof e->name, "%.127s", fi.fname);
        e->isdir = (fi.fattrib & AM_DIR) != 0;
        e->size = (uint32_t)fi.fsize;
        e->fdt = ((uint32_t)fi.fdate << 16) | fi.ftime;
        return 1;
    }
}

void vfs_closedir(void *dp)
{
    Dir *d = (Dir *)dp;
    if (!d) return;
    if (d->fat) f_closedir(&d->d);
    else vfs_sd_closedir(d->sd);
    free(d);
}

static const char *fat_type(FATFS *fs)
{
    switch (fs->fs_type) {
    case FS_FAT12: return "FAT12";
    case FS_FAT16: return "FAT16";
    case FS_FAT32: return "FAT32";
    case FS_EXFAT: return "exFAT";
    default: return "?";
    }
}

static int fat_space(const char *vol, uint32_t *total_kb, uint32_t *free_kb)
{
    FATFS *pfs;
    DWORD fre;
    if (!fr(f_getfree(vol, &fre, &pfs))) return 0;
    *total_kb = (uint32_t)(((uint64_t)(pfs->n_fatent - 2) * pfs->csize) / 2);
    *free_kb = (uint32_t)(((uint64_t)fre * pfs->csize) / 2);
    return 1;
}

int vfs_space(uint32_t *total_kb, uint32_t *free_kb)
{
    if (vfs_root_is_image) return root_mounted && fat_space("0:", total_kb, free_kb);
    return vfs_sd_space(total_kb, free_kb);
}

const char *vfs_fstype(void)
{
    if (vfs_root_is_image) return root_mounted ? fat_type(&root_fs) : "-";
    return vfs_sd_fstype();
}

int vfs_label(char *buf, int n)
{
    char lab[24];
    if (!vfs_root_is_image) return vfs_sd_label(buf, n);
    if (!root_mounted || f_getlabel("0:", lab, 0) != FR_OK) { buf[0] = 0; return 0; }
    snprintf(buf, (size_t)n, "%s", lab);
    return 1;
}

/* space, type and label of any drive letter ('C' = the SD card) */
int vfs_drive_space(char letter, uint32_t *total_kb, uint32_t *free_kb, const char **type, char *label, int n)
{
    Drive *d;
    char vol[4];
    letter = (char)toupper((unsigned char)letter);
    if (letter == 'C') {
        if (!vfs_mounted() || !vfs_space(total_kb, free_kb)) return 0;
        if (type) *type = vfs_fstype();
        if (label) vfs_label(label, n);
        return 1;
    }
    if (!(d = find(letter))) return 0;
    volname(d, vol);
    if (!fat_space(vol, total_kb, free_kb)) return 0;
    if (type) *type = fat_type(&d->fs);
    if (label) { char lab[24]; if (f_getlabel(vol, lab, 0) == FR_OK) snprintf(label, (size_t)n, "%s", lab); else label[0] = 0; }
    return 1;
}

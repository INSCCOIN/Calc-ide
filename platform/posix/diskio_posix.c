/* diskio_posix.c - FatFs media for the host build.
 *
 * Volume 0 is the "SD card" when the host runs with --image card.img: the
 * image file is read and written directly. Volumes 1-4 are image drives
 * (D: ... Z:), handled by src/vfs_drive.c on top of the vfs. */
#include "ff.h"
#include "diskio.h"
#include "vfs.h"
#include <stdio.h>
#include <time.h>

DSTATUS img_disk_status(BYTE pdrv);
DRESULT img_disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count);
DRESULT img_disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count);
DRESULT img_disk_ioctl(BYTE pdrv, BYTE cmd, void *buff);

static FILE *card;
static uint32_t card_sectors;

/* use a FAT image (raw card dump, with or without a partition table) as
 * the SD card; returns 0 if it can't be opened */
int vfs_root_image(const char *host_path)
{
    long sz;
    card = fopen(host_path, "r+b");
    if (!card) return 0;
    fseek(card, 0, SEEK_END);
    sz = ftell(card);
    card_sectors = (uint32_t)(sz / 512);
    vfs_root_is_image = 1;
    return 1;
}

DSTATUS disk_status(BYTE pdrv) { return pdrv ? img_disk_status(pdrv) : card ? 0 : STA_NOINIT; }
DSTATUS disk_initialize(BYTE pdrv) { return disk_status(pdrv); }

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv) return img_disk_read(pdrv, buff, sector, count);
    if (!card) return RES_NOTRDY;
    if (fseek(card, (long)sector * 512, SEEK_SET) != 0) return RES_ERROR;
    return fread(buff, 512, count, card) == count ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv) return img_disk_write(pdrv, buff, sector, count);
    if (!card) return RES_NOTRDY;
    if (fseek(card, (long)sector * 512, SEEK_SET) != 0) return RES_ERROR;
    return fwrite(buff, 512, count, card) == count ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv) return img_disk_ioctl(pdrv, cmd, buff);
    if (!card) return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC: fflush(card); return RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t *)buff = card_sectors; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD *)buff = 512; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD *)buff = 1; return RES_OK;
    default: return RES_PARERR;
    }
}

DWORD get_fattime(void)
{
    time_t t = time(0);
    struct tm *m = localtime(&t);
    return ((DWORD)(m->tm_year - 80) << 25) | ((DWORD)(m->tm_mon + 1) << 21) | ((DWORD)m->tm_mday << 16) |
           ((DWORD)m->tm_hour << 11) | ((DWORD)m->tm_min << 5) | ((DWORD)(m->tm_sec / 2));
}

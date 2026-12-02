/* vfs_backend.h - the SD card backends (vfs_fatfs.c on the PicoCalc,
 * vfs_posix.c on the host) are compiled under vfs_sd_* names; the drive
 * layer in vfs_drive.c provides the public vfs_* API on top of them and
 * adds image drives (D: ... Z:) mounted from FAT image files.
 *
 * A backend source defines VFS_BACKEND before including this file. */
#ifndef VFS_BACKEND_H
#define VFS_BACKEND_H
#include <stdint.h>

typedef struct vfs_sd_file vfs_sd_file;
struct vdirent_s;

#ifdef VFS_BACKEND
#define vfile vfs_sd_file
#define vfs_mount vfs_sd_mount
#define vfs_unmount vfs_sd_unmount
#define vfs_mounted vfs_sd_mounted
#define vfs_sync vfs_sd_sync
#define vfs_open vfs_sd_open
#define vfs_read vfs_sd_read
#define vfs_write vfs_sd_write
#define vfs_seek vfs_sd_seek
#define vfs_tell vfs_sd_tell
#define vfs_size vfs_sd_size
#define vfs_eof vfs_sd_eof
#define vfs_flush vfs_sd_flush
#define vfs_close vfs_sd_close
#define vfs_stat vfs_sd_stat
#define vfs_mkdir vfs_sd_mkdir
#define vfs_remove vfs_sd_remove
#define vfs_rename vfs_sd_rename
#define vfs_opendir vfs_sd_opendir
#define vfs_readdir vfs_sd_readdir
#define vfs_closedir vfs_sd_closedir
#define vfs_space vfs_sd_space
#define vfs_fstype vfs_sd_fstype
#define vfs_label vfs_sd_label
#define vfs_error vfs_sd_error
#endif

#endif

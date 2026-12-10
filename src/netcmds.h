/* netcmds.h - wireless shell commands (see netcmds.c, httpd.c) */
#ifndef NETCMDS_H
#define NETCMDS_H
void netcmds_init(void);        /* at boot, after the SD card is mounted */
int  c_wifi(int argc, char **argv);
int  c_net(int argc, char **argv);
int  c_wget(int argc, char **argv);
int  c_date(int argc, char **argv);
int  c_pkg(int argc, char **argv);
void pkg_boot(void);                    /* run packages set to start at power-on */
int  pkg_hint(const char *cmd, char *pkgname, int cap);   /* a package that brings this command */
int  c_update(int argc, char **argv);

/* download src (a URL or gh:...) to path via path.part; 0 if it worked,
 * else err says why. Shows a progress bar unless quiet. */
int   net_fetch(const char *src, const char *path, int quiet, char *err, int errlen);
/* a whole (small) file in memory, NUL-terminated; free() it. 0 on failure */
char *net_fetch_mem(const char *src, int max, int *len, char *err, int errlen);
void update_boot_check(void);       /* update.c: trial starts and rollback */
void update_boot_ok(void);
void update_boot_notice(void);     /* boot_update: just say if there is a newer one */
void netcmds_boot(void);            /* boot_join, boot_clock, boot_update */

#endif

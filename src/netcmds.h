/* netcmds.h - wireless shell commands (see netcmds.c, httpd.c) */
#ifndef NETCMDS_H
#define NETCMDS_H
void netcmds_init(void);        /* at boot, after the SD card is mounted */
int  c_wifi(int argc, char **argv);
int  c_net(int argc, char **argv);
int  c_ping(int argc, char **argv);
int  c_wget(int argc, char **argv);
int  c_httpd(int argc, char **argv);
#endif

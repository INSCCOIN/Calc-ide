/* netcfg.h - wireless settings, kept on the SD card in /bin/wireless/:
 *
 *   net.cfg        settings (key = value)
 *   networks.cfg   saved Wi-Fi networks: "name" "password", one per line
 *   certs.pem      root certificates trusted for HTTPS
 */
#ifndef NETCFG_H
#define NETCFG_H

#define NET_DIR       "/bin/wireless"
#define NET_CFG       NET_DIR "/net.cfg"
#define NET_NETWORKS  NET_DIR "/networks.cfg"
#define NET_CERTS     NET_DIR "/certs.pem"
#define NET_MAX_SAVED 16

typedef struct {
    int  autojoin;          /* join a saved network when one is needed */
    int  download_limit;    /* KB/s for wget and http_get; 0 = no limit */
    int  timeout;           /* seconds to wait for a server */
    int  join_timeout;      /* seconds to wait for Wi-Fi */
    int  httpd_port;
    int  xfer_port;
    int  tls_verify;        /* check HTTPS certificates against certs.pem */
    int  ping_count;
    char hostname[32];
    char github_branch[32]; /* the branch gh: URLs use */
    int  ntp;               /* set the clock from the network after joining */
    char ntp_server[64];
    char timezone[16];      /* "-5", "+5:30", "UTC" */
    char dst[8];            /* daylight saving: us, eu or none */
    char pkg_repo[160];     /* where `pkg` finds packages */
    char update_url[160];   /* where `update` finds firmware */
    int  boot_join;         /* join a saved network at power-on */
    int  boot_clock;        /* set the clock from the network at power-on */
    int  boot_update;       /* look for new firmware at power-on */
    int  share_port;        /* share: UDP and TCP port */
    char httpd_pin[8];      /* a fixed web IDE PIN (empty = a new one each time) */
} NetConf;

extern NetConf g_net;

void netcfg_load(void);                 /* defaults, then net.cfg */
void netcfg_apply(void);                /* time zone etc. after a change */
int  netcfg_save(void);
int  netcfg_set(const char *key, const char *val);  /* 0 if unknown */
int  netcfg_get(const char *key, char *out, int cap);  /* 0 if unknown */
int  netcfg_key(int i, char *out, int cap);       /* the settings package: i-th key */
void netcfg_print(void);
void netcfg_install_certs(void);        /* certs.pem from flash if missing */
extern void (*netcfg_certs_hook)(void);
int  netcfg_ensure_dir(void);           /* make /bin/wireless */

int  netcfg_networks(char (*ssid)[33], char (*pass)[65], int max);
int  netcfg_remember(const char *ssid, const char *pass);
int  netcfg_forget(const char *ssid);   /* 1 if it was saved */

/* make sure Wi-Fi is up, joining a saved network if allowed; prints
 * progress when verbose. Returns NET_OK or an error from net.h. */
int  net_ensure_up(int verbose);

/* name or a.b.c.d to an address, joining Wi-Fi first if needed */
int  net_lookup(const char *host, uint32_t *ip);

#endif

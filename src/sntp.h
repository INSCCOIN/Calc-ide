/* sntp.h - set the clock from a time server (NTP). */
#ifndef SNTP_H
#define SNTP_H

/* server is "host" or "host:port"; NET_OK or an error (err says why) */
int  sntp_sync(const char *server, int timeout_ms, char *err, int errlen);
/* after joining Wi-Fi: sync if net.cfg says so and it is due */
void sntp_after_join(int verbose);

#endif

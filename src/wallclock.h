/* wallclock.h - the date and time.
 *
 * The PicoCalc has no battery-backed clock, so the time comes from the
 * network (NTP, see sntp.c) or from `date set`, and counts on from there
 * until the power goes off. The PC build starts with the PC's clock.
 * Times are seconds since 1970 (UTC) in a uint32_t; the local time adds
 * the time zone from net.cfg (timezone, dst).
 */
#ifndef WALLCLOCK_H
#define WALLCLOCK_H

#include <stdint.h>

enum { WC_UNSET = 0, WC_NTP = 1, WC_MANUAL = 2, WC_HOST = 3 };
enum { WC_DST_NONE = 0, WC_DST_US = 1, WC_DST_EU = 2 };

typedef struct { int year, mon, day, hour, min, sec, wday, yday; } wc_tm;   /* mon 1-12, wday 0 = Sunday */

int      wc_valid(void);                /* 1 once the time is known */
uint32_t wc_now(void);                  /* UTC seconds since 1970, 0 if unknown */
void     wc_set(uint32_t utc, int source);
int      wc_source(void);               /* WC_* */
uint32_t wc_age(void);                  /* seconds since it was set */
const char *wc_source_name(void);

/* time zone: minutes east of UTC, and a daylight saving rule */
void     wc_set_zone(int minutes, int dst);
int      wc_parse_zone(const char *s, int *minutes);  /* "-5", "+5:30", "UTC+1" */
int      wc_parse_dst(const char *s);                  /* "us", "eu", else none */
int      wc_offset(uint32_t utc);       /* seconds to add for local time */
int      wc_in_dst(uint32_t utc);

void     wc_split(uint32_t t, wc_tm *tm);              /* no zone applied */
uint32_t wc_join(int year, int mon, int day, int hour, int min, int sec);
void     wc_local(uint32_t utc, wc_tm *tm);
uint32_t wc_from_local(int year, int mon, int day, int hour, int min, int sec);
/* "2026-12-03 14:05:09" in local time; "(time not set)" if unknown */
void     wc_format(char *out, int cap, uint32_t utc);
void     wc_zone_name(char *out, int cap, uint32_t utc);   /* "UTC-5" */

#endif

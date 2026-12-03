/* wallclock.c - the date and time (see wallclock.h). */
#include "wallclock.h"
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static uint32_t base_utc;       /* the time at base_us */
static uint64_t base_us;
static int source;
static int zone_min, dst_rule;

int wc_valid(void) { return wc_now() != 0; }
int wc_source(void) { if (!source) wc_now(); return source; }

uint32_t wc_now(void)
{
    if (!source) {
        uint32_t h = hal_host_time();
        if (!h) return 0;
        wc_set(h, WC_HOST);
    }
    return base_utc + (uint32_t)((hal_micros() - base_us) / 1000000u);
}

void wc_set(uint32_t utc, int src)
{
    base_us = hal_micros();
    base_utc = utc;
    source = utc ? src : WC_UNSET;
}

uint32_t wc_age(void) { return source ? (uint32_t)((hal_micros() - base_us) / 1000000u) : 0; }

const char *wc_source_name(void)
{
    switch (wc_source()) {
    case WC_NTP: return "network";
    case WC_MANUAL: return "set by hand";
    case WC_HOST: return "PC clock";
    default: return "not set";
    }
}

void wc_set_zone(int minutes, int dst)
{
    zone_min = minutes;
    dst_rule = dst;
}

int wc_parse_zone(const char *s, int *minutes)
{
    int sign = 1, h = 0, m = 0;
    while (*s == ' ') s++;
    if (!strncasecmp(s, "UTC", 3) || !strncasecmp(s, "GMT", 3)) s += 3;
    if (!*s) { *minutes = 0; return 1; }
    if (*s == '+') s++;
    else if (*s == '-') { sign = -1; s++; }
    if (!isdigit((unsigned char)*s)) return 0;
    h = (int)strtol(s, (char **)&s, 10);
    if (*s == ':' || *s == '.') {
        int frac = *s == '.';
        s++;
        if (!isdigit((unsigned char)*s)) return 0;
        m = (int)strtol(s, (char **)&s, 10);
        if (frac) m = m == 5 ? 30 : m == 75 ? 45 : m == 25 ? 15 : -1;
    }
    if (*s || h > 14 || m < 0 || m > 59) return 0;
    *minutes = sign * (h * 60 + m);
    return 1;
}

int wc_parse_dst(const char *s)
{
    if (!strcasecmp(s, "us") || !strcasecmp(s, "usa") || !strcasecmp(s, "na")) return WC_DST_US;
    if (!strcasecmp(s, "eu") || !strcasecmp(s, "europe") || !strcasecmp(s, "uk")) return WC_DST_EU;
    return WC_DST_NONE;
}

/* days since 1970-01-01 <-> civil date (proleptic Gregorian) */
static int32_t days_from_civil(int y, int m, int d)
{
    int32_t era;
    unsigned yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

void wc_split(uint32_t t, wc_tm *tm)
{
    int32_t z = (int32_t)(t / 86400u) + 719468, era;
    unsigned doe, yoe, doy, mp, secs = t % 86400u;
    int y;
    era = z / 146097;
    doe = (unsigned)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (int)yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    tm->day = (int)(doy - (153 * mp + 2) / 5 + 1);
    tm->mon = (int)(mp < 10 ? mp + 3 : mp - 9);
    tm->year = y + (tm->mon <= 2);
    tm->hour = (int)(secs / 3600);
    tm->min = (int)(secs / 60 % 60);
    tm->sec = (int)(secs % 60);
    tm->wday = (int)((t / 86400u + 4) % 7);     /* 1970-01-01 was a Thursday */
    tm->yday = (int)(t / 86400u - (uint32_t)days_from_civil(tm->year, 1, 1));
}

uint32_t wc_join(int year, int mon, int day, int hour, int min, int sec)
{
    return (uint32_t)days_from_civil(year, mon, day) * 86400u + (uint32_t)(hour * 3600 + min * 60 + sec);
}

/* the day of month of the n-th (n = 1..) Sunday, or the last (n = 0) */
static int sunday(int year, int mon, int n)
{
    static const int mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int len = mdays[mon - 1] + (mon == 2 && year % 4 == 0 && (year % 100 || year % 400 == 0));
    int wd1 = (int)((days_from_civil(year, mon, 1) % 7 + 11) % 7);   /* weekday of the 1st, 0 = Sunday */
    int first = 1 + (7 - wd1) % 7;
    if (n > 0) return first + 7 * (n - 1);
    return first + 7 * ((len - first) / 7);
}

int wc_in_dst(uint32_t utc)
{
    wc_tm t;
    uint32_t start, end;
    if (dst_rule == WC_DST_NONE) return 0;
    wc_split(utc, &t);
    if (dst_rule == WC_DST_US) {
        /* 2:00 local standard time, second Sunday of March to first Sunday of November */
        start = wc_join(t.year, 3, sunday(t.year, 3, 2), 2, 0, 0) - (uint32_t)(zone_min * 60);
        end = wc_join(t.year, 11, sunday(t.year, 11, 1), 1, 0, 0) - (uint32_t)(zone_min * 60);
    } else {
        /* 1:00 UTC, last Sunday of March to last Sunday of October */
        start = wc_join(t.year, 3, sunday(t.year, 3, 0), 1, 0, 0);
        end = wc_join(t.year, 10, sunday(t.year, 10, 0), 1, 0, 0);
    }
    return utc >= start && utc < end;
}

int wc_offset(uint32_t utc) { return zone_min * 60 + (wc_in_dst(utc) ? 3600 : 0); }

void wc_local(uint32_t utc, wc_tm *tm) { wc_split(utc + (uint32_t)wc_offset(utc), tm); }

uint32_t wc_from_local(int year, int mon, int day, int hour, int min, int sec)
{
    uint32_t u = wc_join(year, mon, day, hour, min, sec) - (uint32_t)(zone_min * 60);
    if (wc_in_dst(u - 3600)) u -= 3600;
    return u;
}

void wc_format(char *out, int cap, uint32_t utc)
{
    wc_tm t;
    if (!utc) { snprintf(out, (size_t)cap, "(time not set)"); return; }
    wc_local(utc, &t);
    snprintf(out, (size_t)cap, "%04d-%02d-%02d %02d:%02d:%02d", t.year, t.mon, t.day, t.hour, t.min, t.sec);
}

void wc_zone_name(char *out, int cap, uint32_t utc)
{
    int m = wc_offset(utc) / 60, a = m < 0 ? -m : m;
    if (a % 60) snprintf(out, (size_t)cap, "UTC%c%d:%02d", m < 0 ? '-' : '+', a / 60, a % 60);
    else if (a) snprintf(out, (size_t)cap, "UTC%c%d", m < 0 ? '-' : '+', a / 60);
    else snprintf(out, (size_t)cap, "UTC");
}

#ifdef PICO_BUILD
/* mbedTLS asks time() when it checks a certificate's dates; the link
 * (-Wl,--wrap=time) sends it here. 0 = unknown, and tls.c then skips the
 * date check. */
#include <time.h>
time_t __wrap_time(time_t *t)
{
    time_t now = (time_t)wc_now();
    if (t) *t = now;
    return now;
}
#endif

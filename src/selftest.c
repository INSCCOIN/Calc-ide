/* selftest.c - the 'selftest' command: check the hardware and the toolchain.
 *
 *   selftest          everything, including the display, keyboard and sound
 *                     checks that ask you what you saw or heard
 *   selftest quick    only the automatic checks
 *   selftest flash    also write and erase a page-file object (flash wear)
 *   selftest net      only the network: Wi-Fi, DNS, TCP, TLS and the time server
 *   selftest list     what each check does
 * Every run is saved in /files/selftest.txt.
 */
#include "selftest.h"
#include "crypt.h"
#include "console.h"
#include "config.h"
#include "hal.h"
#include "vfs.h"
#include "pf.h"
#include "vm.h"
#include "cc.h"
#include "sound.h"
#include "shell.h"
#include "cron.h"
#include "net.h"
#include "netcfg.h"
#include "tls.h"
#include "sntp.h"
#include "wallclock.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <strings.h>

static int npass, nfail, nskip;
static char report[3072];
static int nrep;

static void result(const char *name, int r, const char *detail)
{
    /* r: 1 pass, 0 fail, -1 skipped */
    if (nrep < (int)sizeof report - 100)
        nrep += snprintf(report + nrep, sizeof report - (size_t)nrep, "%-10s %s  %s\n", name,
                         r > 0 ? "PASS" : r == 0 ? "FAIL" : "SKIP", detail ? detail : "");
    con_printf("%-10s ", name);
    if (r > 0) { con_set_fg(10); con_puts("PASS"); npass++; }
    else if (r == 0) { con_set_fg(9); con_puts("FAIL"); nfail++; }
    else { con_set_fg(11); con_puts("SKIP"); nskip++; }
    con_default_color();
    if (detail && *detail) con_printf("  %s", detail);
    con_puts("\n");
    con_flush();
}

static int ask(const char *q)
{
    int k;
    con_set_fg(14);
    con_printf("%s (y/n) ", q);
    con_default_color();
    k = con_getkey();
    con_printf("%c\n", (k >= 32 && k < 127) ? k : '?');
    return k == 'y' || k == 'Y';
}

static void t_memory(void)
{
    char d[64];
    size_t n = hal_ram_largest();
    uint32_t *p, i, words, bad = 0;
    if (n > 64 * 1024) n = 64 * 1024;          /* enough to exercise the heap */
    p = (uint32_t *)malloc(n);
    if (!p) { result("memory", 0, "malloc failed"); return; }
    words = (uint32_t)(n / 4);
    for (i = 0; i < words; i++) p[i] = i * 2654435761u;
    for (i = 0; i < words; i++) if (p[i] != i * 2654435761u) bad++;
    for (i = 0; i < words; i++) p[i] = ~(i * 2654435761u);
    for (i = 0; i < words; i++) if (p[i] != ~(i * 2654435761u)) bad++;
    free(p);
    snprintf(d, sizeof d, "%u KB tested, %u KB free, largest %u KB", (unsigned)(n / 1024),
             (unsigned)(hal_ram_free() / 1024), (unsigned)(hal_ram_largest() / 1024));
    result("memory", bad == 0, bad ? "pattern mismatch" : d);
}

static void t_sd(void)
{
    char d[64];
    const char *path = "/calcide/selftest.tmp";
    uint8_t *buf, *back;
    int n = 32 * 1024, i, ok = 0, len = 0;
    uint32_t t0, tw, tr;
    if (!vfs_mounted()) { result("sd card", 0, "no card mounted"); return; }
    if (!vfs_stat("/calcide", 0, 0)) vfs_mkdir("/calcide");
    buf = (uint8_t *)malloc((size_t)n);
    if (!buf) { result("sd card", 0, "out of memory"); return; }
    for (i = 0; i < n; i++) buf[i] = (uint8_t)(i * 7 + (i >> 8));
    t0 = hal_millis();
    if (vfs_save(path, buf, n)) {
        tw = hal_millis() - t0;
        t0 = hal_millis();
        back = (uint8_t *)vfs_load(path, &len, 0);
        tr = hal_millis() - t0;
        if (back) {
            ok = len == n && memcmp(buf, back, (size_t)n) == 0;
            free(back);
        }
        vfs_remove(path);
        snprintf(d, sizeof d, "%s %s, write %u KB/s, read %u KB/s", vfs_fstype(), ok ? "32 KB verified" : "data mismatch",
                 (unsigned)(32 * 1000 / (tw ? tw : 1)), (unsigned)(32 * 1000 / (tr ? tr : 1)));
    } else snprintf(d, sizeof d, "write failed: %s", vfs_error());
    free(buf);
    result("sd card", ok, d);
}

static void t_pagefile(int write)
{
    char d[64];
    if (!pf_available()) { result("page file", 0, "not available"); return; }
    if (write) {
        char data[256];
        const void *p;
        int i, len = 0, kind, ok;
        for (i = 0; i < 256; i++) data[i] = (char)(i ^ 0x5A);
        ok = pf_put("selftest/tmp", data, 256, PF_RAW) == PF_OK;
        p = pf_find("selftest/tmp", &len, &kind);
        ok = ok && p && len == 256 && memcmp(p, data, 256) == 0;
        pf_delete("selftest/tmp");
        snprintf(d, sizeof d, "write/read %s, %d KB free", ok ? "ok" : "FAILED", pf_free_pages() * 4);
        result("page file", ok, d);
        return;
    }
    snprintf(d, sizeof d, "%d objects, %d KB free (selftest flash writes)", pf_count(), pf_free_pages() * 4);
    result("page file", 1, d);
}

/* compile a program that checks itself and exits with 42 when all is well */
static const char *probe =
    "#include <stdio.h>\n"
    "struct p { int x; double y; };\n"
    "long long f(int n) { return n < 2 ? 1 : n * f(n - 1); }\n"
    "int sum(int n, ...) { va_list a; int s = 0; va_start(a, n); while (n--) s += va_arg(a, int); va_end(a); return s; }\n"
    "int main(void) {\n"
    "    struct p q = {.x = 6, .y = 0.5};\n"
    "    char buf[32];\n"
    "    int ok = f(20) == 2432902008176640000LL;\n"
    "    ok = ok && q.x * q.y == 3.0 && sum(3, 1, 2, 3) == 6;\n"
    "    sprintf(buf, \"%.2f|%lld\", 1.0 / 3, -5LL);\n"
    "    ok = ok && strcmp(buf, \"0.33|-5\") == 0;\n"
    "    return ok ? 42 : 1;\n"
    "}\n";

static int quiet(const char *s, int n) { (void)s; return n; }

static void t_compiler(void)
{
    char d[64];
    const char *src = "/calcide/selftest.c", *out = "/calcide/selftest.cbc";
    char *argv[5];
    int rc;
    uint32_t t0;
    if (!vfs_mounted()) { result("compiler", -1, "needs the SD card"); return; }
    if (!vfs_stat("/calcide", 0, 0)) vfs_mkdir("/calcide");
    if (!vfs_save(src, probe, (int)strlen(probe))) { result("compiler", 0, "cannot write test file"); return; }
    argv[0] = "cc"; argv[1] = (char *)src; argv[2] = "-o"; argv[3] = (char *)out; argv[4] = 0;
    cc_out_hook = quiet;
    t0 = hal_millis();
    rc = cc_compile(4, argv);
    cc_out_hook = 0;
    if (rc != 0) { result("compiler", 0, "the test program did not compile"); vfs_remove(src); return; }
    snprintf(d, sizeof d, "compiled in %u ms", (unsigned)(hal_millis() - t0));
    result("compiler", 1, d);
    {
        char *av[2];
        av[0] = (char *)out;
        av[1] = 0;
        rc = vm_run_file(out, 1, av);
    }
    snprintf(d, sizeof d, "%u instructions in %u ms", (unsigned)vm_last.instructions, (unsigned)vm_last.ms);
    result("vm", rc == 42, rc == 42 ? d : "wrong result from the test program");
    vfs_remove(src);
    vfs_remove(out);
}

static void t_sensors(void)
{
    char d[64];
    int ch = 0, b = hal_battery(&ch);
    float t = hal_temp_c();
    if (b < 0) result("battery", 0, "keyboard controller did not answer");
    else {
        snprintf(d, sizeof d, "%d%%%s", b, ch ? ", charging" : "");
        result("battery", b <= 100, d);
    }
    snprintf(d, sizeof d, "%.1f C", t);
    result("temp", t > -20 && t < 95, d);
    snprintf(d, sizeof d, "%s at %d MHz", hal_chip(), hal_cpu_khz() / 1000);
    result("clock", hal_cpu_khz() > 10000, d);
    result("crypto", crypt_selftest(), "SHA-256, HMAC and ChaCha20 test vectors");
}

static void t_display(void)
{
    int cols = con_cols(), c, x, y = con_y();
    con_puts("\n\n\n\n");
    y = con_y() - 4;
    if (y < 0) y = 0;
    for (c = 0; c < 16; c++)
        for (x = c * cols / 16; x < (c + 1) * cols / 16; x++) {
            con_put_at(x, y, 0xDB, ATTR(c, 0));
            con_put_at(x, y + 1, 0xB1, ATTR(c, 0));
        }
    con_text_at(0, y + 2, "\xC9\xCD\xCD\xCB\xCD\xCD\xBB box \xDA\xC4\xC2\xC4\xBF", ATTR(15, 0), cols);
    con_flush();
    result("display", ask("16 colour bars, then double and single box lines?"), "");
}

static void t_keyboard(void)
{
    uint32_t end = hal_millis() + 10000;
    int k = -1;
    char d[48];
    con_set_fg(14);
    con_puts("Press any key (10 s)... ");
    con_default_color();
    con_flush();
    while ((int32_t)(end - hal_millis()) > 0) {
        k = con_inkey();
        if (k >= 0) break;
        hal_sleep_ms(5);
    }
    con_puts("\n");
    if (k < 0) { result("keyboard", 0, "no key within 10 s"); return; }
    if (k >= 32 && k < 127) snprintf(d, sizeof d, "got '%c' (code %d)", k, k);
    else snprintf(d, sizeof d, "got code 0x%02X", k);
    result("keyboard", 1, d);
}

static void t_sound(void)
{
    if (g_conf.mute) { result("sound", -1, "muted ('mute off' to test)"); return; }
    con_puts("Playing three rising notes...\n");
    con_flush();
    play_notes("T180 C5/8 E5/8 G5/4");
    result("sound", ask("Did you hear three rising notes?"), "");
}


/* folders, rename, copy and delete on the card */
static void t_files(void)
{
    const char *d = "/.selftest", *a = "/.selftest/a/b", *f1 = "/.selftest/a/b/one.txt", *f2 = "/.selftest/two.txt",
               *f3 = "/.selftest/three.txt";
    int ok = 1, len = 0, isdir = 0;
    char *t;
    if (!vfs_mounted()) { result("files", -1, "needs the SD card"); return; }
    ok = ok && vfs_mkdirs(a);
    ok = ok && vfs_save(f1, "CalcIDE file test\n", 18);
    ok = ok && vfs_copy(f1, f2);
    ok = ok && vfs_rename(f2, f3);
    t = ok ? vfs_load(f3, &len, 0) : 0;
    ok = ok && t && len == 18 && !memcmp(t, "CalcIDE file test\n", 18);
    free(t);
    ok = ok && !vfs_stat(f2, 0, 0) && vfs_stat("/.selftest/a", &isdir, 0) && isdir;
    vfs_remove(f3); vfs_remove(f1); vfs_remove(a); vfs_remove("/.selftest/a");
    ok = ok && vfs_remove(d) && !vfs_stat(d, 0, 0);
    result("files", ok, ok ? "mkdir, save, copy, rename, delete" : vfs_error());
}

/* the C library the programs see: strings, qsort, malloc, maths */
static const char *probe2 =
    "#include <stdio.h>\n#include <math.h>\n"
    "int cmp(void *a, void *b) { return *(int *)a - *(int *)b; }\n"
    "int main(void) {\n"
    "    int v[6] = {5, 3, 9, 1, 7, 2}, i, ok = 1;\n"
    "    char b[40], *p = malloc(1000);\n"
    "    qsort(v, 6, sizeof(int), cmp);\n"
    "    for (i = 1; i < 6; i++) ok = ok && v[i - 1] <= v[i];\n"
    "    ok = ok && p != 0;\n"
    "    memset(p, 'x', 999); p[999] = 0; ok = ok && strlen(p) == 999; free(p);\n"
    "    strcpy(b, \"Hello\"); strcat(b, \", world\");\n"
    "    ok = ok && strstr(b, \"world\") && toupper(b[1]) == 'E' && atoi(\"-123\") == -123;\n"
    "    ok = ok && fabs(sqrt(2.0) * sqrt(2.0) - 2.0) < 1e-9 && fabs(sin(M_PI / 2) - 1) < 1e-9;\n"
    "    sprintf(b, \"%5.1f|%-3d|%x|%s\", 2.25, 7, 255, \"ok\");\n"
    "    ok = ok && !strcmp(b, \"  2.2|7  |ff|ok\") || !strcmp(b, \"  2.3|7  |ff|ok\");\n"
    "    return ok ? 42 : 1;\n"
    "}\n";

static void t_library(void)
{
    char *argv[5], d[64];
    const char *src = "/calcide/selftest2.c", *out = "/calcide/selftest2.cbc";
    int rc;
    if (!vfs_mounted()) { result("library", -1, "needs the SD card"); return; }
    if (!vfs_save(src, probe2, (int)strlen(probe2))) { result("library", 0, "cannot write test file"); return; }
    argv[0] = "cc"; argv[1] = (char *)src; argv[2] = "-o"; argv[3] = (char *)out; argv[4] = 0;
    cc_out_hook = quiet;
    rc = cc_compile(4, argv);
    cc_out_hook = 0;
    if (rc == 0) { char *a[2]; a[0] = (char *)out; a[1] = 0; rc = vm_run_file(out, 1, a); }
    else rc = -1;
    vfs_remove(src);
    vfs_remove(out);
    snprintf(d, sizeof d, "strings, qsort, malloc, printf, maths");
    result("library", rc == 42, rc == 42 ? d : rc == -1 ? "the test program did not compile" : "a library function gave a wrong answer");
}

static void t_wallclock(void)
{
    char d[80], t[40];
    if (!wc_now()) { result("time", -1, "the clock is not set (date sync)"); return; }
    wc_format(t, sizeof t, wc_now());
    snprintf(d, sizeof d, "%s (from %s)", t, wc_source_name());
    result("time", 1, d);
}

static void t_settings(void)
{
    char d[80];
    int n = 0, i;
    if (!vfs_mounted()) { result("settings", -1, "needs the SD card"); return; }
    {
        char *t = vfs_load(CRON_FILE, 0, 0), *l;
        for (l = t; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : 0) if (*l != '#' && *l != '\n') n++;
        free(t);
    }
    i = vfs_stat("/bin/settings", 0, 0);
    snprintf(d, sizeof d, "/bin/settings %s, %d scheduled command%s", i ? "ok" : "missing (made on first save)", n, n == 1 ? "" : "s");
    result("settings", 1, d);
}

/* strict: `selftest net`; in a full run no internet only skips the rest */
static void t_net(int strict)
{
    char d[96], err[80], ssid[40];
    uint32_t ip = 0, t0;
    int h, rssi = 0;
    if (!net_supported()) { result("wifi", -1, "this build has no networking"); return; }
    if (!net_wifi_info(ssid, &ip, 0, &rssi)) { result("wifi", 0, "not connected (wifi join)"); return; }
    { char a[16]; net_ipstr(ip, a); snprintf(d, sizeof d, "%.30s, %d dBm, %s", ssid, rssi, a); }
    result("wifi", 1, d);
    t0 = hal_millis();
    if (net_resolve("pool.ntp.org", &ip, 5000) < 0) {
        result("dns", strict ? 0 : -1, strict ? "cannot look up pool.ntp.org" : "no internet: tcp, tls and ntp not tried");
        return;
    }
    snprintf(d, sizeof d, "pool.ntp.org in %u ms", (unsigned)(hal_millis() - t0));
    result("dns", 1, d);
    t0 = hal_millis();
    if (net_resolve("example.com", &ip, 5000) < 0 || (h = net_connect(ip, 443, 6000)) < 0) {
        result("tcp", 0, "cannot connect to example.com:443");
        result("tls", -1, "needs tcp");
    } else {
        tls_conn *c;
        snprintf(d, sizeof d, "example.com:443 in %u ms", (unsigned)(hal_millis() - t0));
        result("tcp", 1, d);
        t0 = hal_millis();
        c = tls_open(h, "example.com", 1, err, sizeof err);
        if (!c) result("tls", 0, err);
        else {
            snprintf(d, sizeof d, "handshake and certificate in %u ms", (unsigned)(hal_millis() - t0));
            result("tls", 1, d);
            tls_close(c);
        }
    }
    t0 = hal_millis();
    if (sntp_sync(g_net.ntp_server, 5000, err, sizeof err) < 0) result("ntp", 0, err);
    else { snprintf(d, sizeof d, "%.40s answered in %u ms", g_net.ntp_server, (unsigned)(hal_millis() - t0)); result("ntp", 1, d); }
}

static void list(void)
{
    con_puts("selftest checks:\n"
             "  memory    write and read back a pattern in RAM\n"
             "  sd card   write and read 64 KB; the speed\n"
             "  files     folders, copy, rename and delete\n"
             "  page file the flash object store (flash: also writes)\n"
             "  compiler  compile a test program; vm runs it\n"
             "  library   strings, qsort, malloc, printf and maths\n"
             "  battery, temp, clock, crypto, time, settings\n"
             "  wifi, dns, tcp, tls, ntp   (selftest net, or when Wi-Fi is up)\n"
             "  display, keyboard, sound   (ask you; not with quick)\n"
             "selftest [quick] [flash] | selftest net | selftest list\n");
}

int selftest_run(int argc, char **argv)
{
    int quick = 0, flash = 0, net = 0, i;
    uint32_t t0 = hal_millis();
    for (i = 1; i < argc; i++) {
        if (!strcasecmp(argv[i], "quick")) quick = 1;
        else if (!strcasecmp(argv[i], "flash")) flash = 1;
        else if (!strcasecmp(argv[i], "net")) net = 1;
        else if (!strcasecmp(argv[i], "list")) { list(); return 0; }
        else { con_puts("usage: selftest [quick] [flash] | selftest net | selftest list\n"); return 1; }
    }
    npass = nfail = nskip = 0;
    nrep = snprintf(report, sizeof report, "CalcIDE %s self test on %s\n", CALCIDE_VERSION, hal_chip());
    if (wc_now()) { char t[40]; wc_format(t, sizeof t, wc_now()); nrep += snprintf(report + nrep, sizeof report - (size_t)nrep, "%s\n", t); }
    con_set_fg(14);
    con_printf("CalcIDE %s self test%s\n", CALCIDE_VERSION, net ? ": network" : "");
    con_default_color();
    if (net) t_net(1);
    else {
        t_memory();
        t_sd();
        t_files();
        t_pagefile(flash);
        t_compiler();
        t_library();
        t_sensors();
        t_wallclock();
        t_settings();
        if (!quick && net_supported() && net_wifi_up()) t_net(0);
        if (!quick) {
            t_display();
            t_keyboard();
            t_sound();
        }
    }
    con_printf("%d passed, %d failed, %d skipped in %u.%u s\n", npass, nfail, nskip,
               (unsigned)((hal_millis() - t0) / 1000), (unsigned)((hal_millis() - t0) / 100 % 10));
    if (vfs_mounted()) {
        nrep += snprintf(report + nrep, sizeof report - (size_t)nrep, "%d passed, %d failed, %d skipped\n", npass, nfail, nskip);
        vfs_mkdirs("/files");
        if (vfs_save("/files/selftest.txt", report, nrep)) {
            con_set_fg(8);
            con_puts("saved in /files/selftest.txt\n");
            con_default_color();
        }
    }
    return nfail ? 1 : 0;
}

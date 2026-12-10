/* main.c - CalcIDE boot sequence.
 *
 * Boot order: hardware, SD card, /bin/settings/settings.conf (created with defaults on
 * first boot), console, banner, the autoexec command, then the shell.
 */
#include "hal.h"
#include "console.h"
#include "config.h"
#include "vfs.h"
#include "shell.h"
#include "netcmds.h"
#include "pf.h"
#include "splash.h"
#include "settings.h"
#include <string.h>
#include <stdio.h>

static void banner(void)
{
    char title[CON_MAXCOLS + 1];
    const char *t = "CalcIDE " CALCIDE_VERSION " for the PicoCalc";
    int cols = con_cols(), pad = (cols - (int)strlen(t)) / 2;
    snprintf(title, sizeof title, "%*s%s%*s", pad, "", t, cols - pad - (int)strlen(t), "");
    con_set_color(15, 1);
    con_puts(title);
    con_putc('\n');
    con_default_color();
    con_printf("Tiny-C compiler & VM  -  %s, %d MHz\n", hal_chip(), hal_cpu_khz() / 1000);
    con_printf("%u KB free", (unsigned)(hal_ram_free() / 1024));
    if (vfs_mounted()) {
        uint32_t t, f;
        if (vfs_space(&t, &f)) con_printf(", SD %u MB free", (unsigned)(f / 1024));
    } else con_printf(", no SD card");
    if (pf_available()) con_printf(", pf %d KB", pf_free_pages() * 4);
    con_puts("\n");
    con_set_fg(8);
    con_puts("Type 'help' for commands, 'edit FILE.c' to code.\n\n");
    con_default_color();
}

int calcide_main(void)
{
    int fresh = 0;
    conf_defaults();
    hal_init();                         /* may read early settings */
    if (vfs_mount()) {
        if (!conf_load()) fresh = 1;
    }
    hal_reconfigure();
    hal_backlight(g_conf.backlight);
    hal_kbdlight(g_conf.kbd_light);
    con_init();
    update_boot_check();                /* new firmware on trial? rollback? */
    shell_init();
    netcmds_init();                     /* /bin/wireless settings */
    clock_idle();                       /* cpu_mhz_idle, or cpu_mhz */
    if (!hal_safe_mode()) splash_show();
    lock_screen();                      /* lock PIN, even in safe mode */
    if (vfs_mounted()) {                /* the folders packages use; on first boot the defaults too */
        static const char *const dirs[] = {PKG_DIR, "/home", PKG_STAGE, "/include", 0};
        int i, isdir;
        if (fresh) conf_save();
        for (i = 0; dirs[i]; i++) if (!vfs_stat(dirs[i], &isdir, 0)) vfs_mkdirs(dirs[i]);
    }
    if (vfs_mounted() && g_conf.home[0]) {
        int isdir = 0;
        if (vfs_stat(g_conf.home, &isdir, 0) && isdir) snprintf(vfs_cwd, sizeof vfs_cwd, "%s", g_conf.home);
    }
    banner();
    if (fresh && vfs_mounted()) {
        con_set_fg(11);
        con_puts("First boot: created " CONF_PATH " and the folders.\n"
                 "Packages: 'pkg list'. Everything 0.66 had: 'pkg install classic'.\n\n");
        con_default_color();
    }
    update_boot_ok();                   /* it got this far: the firmware works */
    if (!hal_safe_mode() || hal_batch()) netcmds_boot();   /* boot_join, boot_clock, boot_update */
    if (hal_safe_mode() && !hal_batch()) con_puts("Safe mode (Esc at boot): clock and autoexec skipped\n");
    else {
        if (g_conf.autoexec[0]) shell_exec(g_conf.autoexec);
        pkg_boot();                     /* packages set to run at power-on (calcfetch...) */
    }
    con_flush();
    shell_main();
    con_flush();
    return 0;
}

/* cron.h - scheduled commands, kept in /bin/settings/cron.txt:
 *
 *   every 30m mqtt pub home/calc alive
 *   at 07:30 sync.sh
 *
 * They run while the shell prompt waits for a key (not during programs or
 * the editor). `cron` lists, adds and removes them. */
#ifndef CRON_H
#define CRON_H
#include <stdint.h>

#define CRON_FILE "/bin/settings/cron.txt"
#define CRON_MAX  16

void cron_load(void);
int  cron_due(void);            /* 1 if a job should run now (cheap) */
void cron_run_due(void);        /* runs them, printing their output */
int  c_cron(int argc, char **argv);
int  cron_ui(void);             /* cron edit: the full-screen editor */

/* for top: job i's command, seconds until it runs (-1 unknown), runs, last result */
int  cron_info(int i, char *cmd, int cap, int32_t *next, int *runs, int *last_rc);

#endif

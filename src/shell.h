/* shell.h - the CalcIDE command line. */
#ifndef SHELL_H
#define SHELL_H

#define CALCIDE_VERSION "1.3"

#define PKG_DIR   "/bin/pkg"                 /* installed packages */
#define PKG_CMDS  PKG_DIR "/commands.txt"    /* their commands */
#define PKG_STAGE "/home/downloads/pkg"      /* downloads, emptied after an install */

void shell_init(void);
void shell_main(void);                       /* never returns */
int  shell_exec(const char *line);           /* run one command line */
int  shell_exec_builtin(const char *line);   /* system() from a program */
void shell_pkg_commands_changed(void);       /* pkg changed commands.txt */
/* compile src to a .cbc next to it; *errline gets the first error line */
int  shell_compile(const char *src, char *out, int *errline);
int  shell_run_program(const char *path, const char *name);
int shell_check(const char *src, int *line, int *col, char *file, int fcap, char *msg, int cap);
extern char shell_err_file[];                /* file of the first compile error */
void clock_run(void);                        /* cpu_mhz_run while compiling/running */
void clock_idle(void);                       /* cpu_mhz_idle otherwise */

/* files embedded in the firmware (examples, the compiler's own source) */
typedef struct { const char *path; const unsigned char *data; unsigned len; } EmbeddedFile;
extern const EmbeddedFile embedded_files[];
extern const int embedded_count;

#endif

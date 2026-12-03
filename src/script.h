/* script.h - pipes, redirection, shell scripts and text filters. */
#ifndef SCRIPT_H
#define SCRIPT_H

int script_exec_line(const char *line);          /* handles | < > >> */
int script_run(const char *path, int argc, char **argv);
int script_find(const char *name, char *out);     /* NAME.sh here or in /bin */
int c_sh(int argc, char **argv);
int c_grep(int argc, char **argv);
int c_head(int argc, char **argv);
int c_tail(int argc, char **argv);
int c_wc(int argc, char **argv);
int c_sort(int argc, char **argv);

#endif

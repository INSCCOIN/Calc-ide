/* fmt.h - tidy the layout of C source (the fmt command, editor F8 / Ctrl+L) */
#ifndef FMT_H
#define FMT_H

/* the formatted text (malloc'd, NUL terminated) or 0; tab = spaces a level */
char *fmt_c(const char *in, int n, int tab, int *outlen);
int   fmt_is_c(const char *path);
int   c_fmt(int argc, char **argv);

#endif

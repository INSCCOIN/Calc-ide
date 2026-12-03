/* make.h - multi-file projects: project.txt lists the .c files */
#ifndef MAKE_H
#define MAKE_H
#define PROJECT_FILE "project.txt"
int c_make(int argc, char **argv);
/* the folder of file (or file itself if it is a folder) has a project.txt
 * that lists file (or file is the folder): dir gets the folder. 1 if so */
int make_find(const char *file, char *dir);
/* builds the project in dir to out (DIR/NAME.cbc); 0 if it worked,
 * else errline gets the first error's line and shell_err_file its file */
int make_build(const char *dir, char *out, int *errline);
#endif

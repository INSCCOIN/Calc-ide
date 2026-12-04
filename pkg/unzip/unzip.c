// unzip.c - extract a .zip archive (made here or on a computer).
//   unzip ARCHIVE.zip              into the current folder
//   unzip ARCHIVE.zip -d FOLDER    into FOLDER
//   unzip ARCHIVE.zip NAME         only that file
//   unzip -l ARCHIVE.zip           list      unzip -t ARCHIVE.zip  test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zip.h>

int main(int argc, char **argv)
{
    char *arc = 0, *dest = "", *only = 0;
    int i, list = 0, r;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l")) list = 1;
        else if (!strcmp(argv[i], "-t")) zip_test = 1;
        else if (!strcmp(argv[i], "-d") && i + 1 < argc) dest = argv[++i];
        else if (!arc) arc = argv[i];
        else only = argv[i];
    }
    if (!arc) { printf("usage: unzip ARCHIVE.zip [NAME] [-d FOLDER]\n       unzip -l|-t ARCHIVE.zip\n"); return 1; }
    if (list) { if (!zip_list(arc)) { printf("unzip: %s\n", zip_err); return 1; } return 0; }
    r = zip_extract(arc, dest, only);
    if (r < 0) { printf("unzip: %s\n", zip_err); return 1; }
    if (only && !zip_files) { printf("unzip: %s is not in %s\n", only, arc); return 1; }
    printf("%d file%s%s", zip_files, zip_files == 1 ? "" : "s", zip_test ? " tested" : "");
    if (r) printf(", %d failed", r);
    printf("\n");
    return r != 0;
}

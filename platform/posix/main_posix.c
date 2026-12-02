/* main_posix.c - entry point of the host build.
 *   calcide                  the "SD card" is a folder ($CALCIDE_ROOT or ./sdroot)
 *   calcide --image card.img the "SD card" is a FAT disk image (a raw card dump
 *                            or one made with mkimg), read and written in place */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int calcide_main(void);
int vfs_root_image(const char *host_path);
int main(int argc, char **argv)
{
    const char *img = getenv("CALCIDE_IMAGE");
    int i;
    for (i = 1; i < argc; i++) {
        if ((!strcmp(argv[i], "--image") || !strcmp(argv[i], "-i")) && i + 1 < argc) img = argv[++i];
        else if (!strncmp(argv[i], "--image=", 8)) img = argv[i] + 8;
        else { fprintf(stderr, "usage: calcide [--image card.img]\n"); return 2; }
    }
    if (img && *img && !vfs_root_image(img)) { fprintf(stderr, "calcide: cannot open image %s\n", img); return 1; }
    return calcide_main();
}

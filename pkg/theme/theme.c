/* theme - apply a colour theme.
 *   theme            list the themes in /bin/themes
 *   theme NAME       apply /bin/themes/NAME.theme and save it
 * A .theme file has "key = value" lines, the same keys as the set command
 * (fg, bg, editor_fg, keyword_color, ...). Theme packages put their files in
 * /bin/themes when they are installed. */
#include <stdio.h>
#include <string.h>

char list[2048];

int main(int argc, char **argv)
{
    char path[96], b[128], cmd[160], *k, *v, *e;
    FILE *f;
    int n = 0;
    if (argc < 2) {
        char *p = list;
        if (listdir("/bin/themes", list, sizeof list) <= 0) { printf("no themes: pkg install theme-ocean\n"); return 1; }
        printf("themes:");
        while (*p) {
            char *nl = strchr(p, '\n'), *name = strrchr(p, ' ');
            if (nl) *nl = 0;
            if (name && (e = strstr(name, ".theme"))) { *e = 0; printf(" %s", name + 1); }
            if (!nl) break;
            p = nl + 1;
        }
        printf("\nuse: theme NAME\n");
        return 0;
    }
    sprintf(path, "/bin/themes/%s.theme", argv[1]);
    if (!(f = fopen(path, "r"))) { printf("theme: no theme %s\n", argv[1]); return 1; }
    while (fgets(b, sizeof b, f)) {
        if ((e = strchr(b, '\n'))) *e = 0;
        if ((e = strchr(b, '\r'))) *e = 0;
        k = b;
        while (*k == ' ') k++;
        if (*k == '#' || !*k || !(v = strchr(k, '='))) continue;
        e = v;
        while (e > k && e[-1] == ' ') e--;
        *e = 0;
        v++;
        while (*v == ' ') v++;
        sprintf(cmd, "set %s %s", k, v);
        if (system(cmd) == 0) n++;
    }
    fclose(f);
    cls();
    printf("theme %s: %d settings\n", argv[1], n);
    return 0;
}

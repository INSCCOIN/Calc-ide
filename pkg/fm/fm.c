/* fm - a file manager.
 *   Up/Down move   Enter open (folder, or edit a file, or run a .cbc)
 *   Backspace up a folder   c copy   m move/rename   d delete   n new folder
 *   q or Esc quit */
#include <stdio.h>
#include <string.h>
#include <picocalc.h>

#define MAXN 200
char buf[8192];
char *name[MAXN];
int isdir[MAXN], size[MAXN];
int n, sel, top;
char cwd[160] = "/";

void load(void)
{
    char *p = buf;
    int c = listdir(cwd, buf, sizeof buf);
    n = 0;
    if (c < 0) { strcpy(cwd, "/"); listdir(cwd, buf, sizeof buf); }
    while (*p && n < MAXN) {
        char *nl = strchr(p, '\n'), *sp;
        if (nl) *nl = 0;
        isdir[n] = p[0] == 'D';
        size[n] = atoi(p + 2);
        sp = strchr(p + 2, ' ');
        name[n++] = sp ? sp + 1 : p;
        if (!nl) break;
        p = nl + 1;
    }
    if (sel >= n) sel = n ? n - 1 : 0;
}

void full(char *out, char *nm)
{
    sprintf(out, "%s%s%s", cwd, cwd[strlen(cwd) - 1] == '/' ? "" : "/", nm);
}

void draw(void)
{
    int rows = screen_rows() - 3, i;
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    cls();
    setcolor(BLACK, CYAN);
    printf(" %-38s\n", cwd);
    for (i = top; i < n && i < top + rows; i++) {
        if (i == sel) setcolor(BLACK, WHITE); else setcolor(isdir[i] ? YELLOW : WHITE, BLACK);
        if (isdir[i]) printf(" %-28s  <dir>  \n", name[i]);
        else printf(" %-28s %7d \n", name[i], size[i]);
    }
    setcolor(BLACK, CYAN);
    gotoxy(0, screen_rows() - 1);
    printf(" Ent open Bksp up c cp m mv d del n mkdir q");
    setcolor(WHITE, BLACK);
}

int ask(char *prompt, char *out, int cap)
{
    gotoxy(0, screen_rows() - 2);
    setcolor(WHITE, BLACK);
    printf("%-39s", "");
    gotoxy(0, screen_rows() - 2);
    printf("%s", prompt);
    cursor(1);
    if (!gets(out)) out[0] = 0;
    cursor(0);
    return out[0] != 0;
}

void up(void)
{
    char *s = strrchr(cwd, '/');
    if (s == cwd) cwd[1] = 0; else if (s) *s = 0;
    sel = 0;
    load();
}

int main(int argc, char **argv)
{
    char p[200], q[200], in[120];
    int k;
    if (argc > 1) strcpy(cwd, argv[1]);
    cursor(0);
    load();
    for (;;) {
        draw();
        k = getkey();
        if (k == 'q' || k == KEY_ESC) break;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel + 1 < n) sel++;
        else if (k == KEY_BACKSPACE || k == KEY_LEFT) up();
        else if (k == 'n' && ask("new folder: ", in, sizeof in)) { full(p, in); mkdir(p); load(); }
        else if (!n) continue;
        else if (k == KEY_ENTER || k == KEY_RIGHT) {
            full(p, name[sel]);
            if (isdir[sel]) { strcpy(cwd, p); sel = top = 0; load(); }
            else {
                char *e = strrchr(p, '.');
                sprintf(q, "%s %s", e && !strcmp(e, ".cbc") ? "run" : "edit", p);
                exec_after(q);
                break;
            }
        } else if (k == 'd') {
            full(p, name[sel]);
            sprintf(q, "delete %s? (y/n) ", name[sel]);
            if (ask(q, in, sizeof in) && (in[0] == 'y' || in[0] == 'Y')) {
                sprintf(q, "rm %s%s", isdir[sel] ? "-r " : "", p);
                system(q);
                load();
            }
        } else if (k == 'c' || k == 'm') {
            full(p, name[sel]);
            if (ask(k == 'c' ? "copy to: " : "move to: ", in, sizeof in)) {
                if (in[0] != '/') { full(q, in); strcpy(in, q); }
                sprintf(q, "%s %s %s", k == 'c' ? "cp" : "mv", p, in);
                system(q);
                load();
            }
        }
    }
    cls();
    cursor(1);
    return 0;
}

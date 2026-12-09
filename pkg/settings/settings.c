// settings - every setting of the OS, the Wi-Fi and installed packages.
//
//   settings            the menu
//   settings PAGE       straight to a page: system, display, editor, sound,
//                       memory, keyboard, wifi, or a package's name
//
// Up/Down choose, Left/Right change a number, Enter types a new value,
// Esc goes back. Every change is saved at once (set / net set / setting).
// Memory and clock changes (vm_mem_kb, code_cache_kb, cpu_mhz...) say when
// they need a restart.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

#define MAXI 80

typedef struct {
    char key[32];
    char val[100];
    char kind[24];   // "int LO HI", "color", "text", "net", "bool", "choice a,b"
    char help[80];
    char label[40];
    int src;         // 0 set, 1 net set, 2 setting PKG
} Item;

Item items[MAXI];
int nitems;
char pkgname[32];
char line[300];

// which core keys go on which page (by prefix or name)
char *page_names[] = {"system", "display", "editor", "sound", "memory", "keyboard", "wifi", 0};
char *page_titles[] = {"System", "Display and colours", "Editor", "Sound", "Memory and speed",
                       "Keyboard and response", "Wi-Fi and network", 0};

int on_page(char *key, int page)
{
    char *disp = " fg bg width font cursor cursor_style backlight lcd_bits lcd_madctl lcd_invert bl_swap splash splash_ms splash_image prompt theme ";
    char *ed = " line_numbers tabsize autoindent max_files auto_close show_stats ";
    char *snd = " mute volume key_click key_click_hz key_click_ms ";
    char *mem = " vm_mem_kb vm_stack_kb wifi_reserve_kb wifi_off_reserve_kb code_cache_kb cpu_mhz cpu_mhz_idle cpu_mhz_run ";
    char *kb = " key_repeat_delay key_repeat_rate kbd_backlight break_key history history_save ";
    char k[40];
    sprintf(k, " %s ", key);
    if (page == 1) return strstr(disp, k) != 0;
    if (page == 2) return strstr(ed, k) != 0;
    if (page == 3) return strstr(snd, k) != 0;
    if (page == 4) return strstr(mem, k) != 0;
    if (page == 5) return strstr(kb, k) != 0;
    if (page == 0) return !strstr(disp, k) && !strstr(ed, k) && !strstr(snd, k) && !strstr(mem, k) && !strstr(kb, k)
                          && strcmp(key, "lcd_bits");
    return 0;
}

// split "a<TAB>b<TAB>c<TAB>d" into up to 4 fields
int fields(char *s, char **f)
{
    int n = 1;
    f[0] = s;
    while (*s && n < 4) {
        if (*s == '\t') { *s = 0; f[n++] = s + 1; }
        s++;
    }
    return n;
}

void load_core(int page)
{
    int i;
    char *f[4];
    nitems = 0;
    if (page == 6) {
        for (i = 0; conf_key(1000 + i, line, sizeof line) && nitems < MAXI; i++) {
            Item *it = &items[nitems];
            int n = fields(line, f);
            strncpy(it->key, f[0], 31);
            strncpy(it->val, n > 1 ? f[1] : "", 99);
            strcpy(it->kind, "text");
            strncpy(it->help, n > 3 ? f[3] : "", 79);
            strncpy(it->label, f[0], 39);
            it->src = 1;
            nitems++;
        }
        return;
    }
    for (i = 0; conf_key(i, line, sizeof line) && nitems < MAXI; i++) {
        Item *it = &items[nitems];
        int n = fields(line, f);
        if (!on_page(f[0], page)) continue;
        strncpy(it->key, f[0], 31);
        strncpy(it->val, n > 1 ? f[1] : "", 99);
        strncpy(it->kind, n > 2 ? f[2] : "text", 23);
        it->help[0] = 0;
        strncpy(it->label, f[0], 39);
        it->src = 0;
        nitems++;
    }
}

// a package's settings.txt: label | key | type | default | help
int load_pkg(char *name)
{
    char path[120], cfg[120];
    FILE *fp;
    nitems = 0;
    strncpy(pkgname, name, 31);
    sprintf(path, "/bin/pkg/%s/settings.txt", name);
    sprintf(cfg, "/bin/settings/%s.cfg", name);
    fp = fopen(path, "r");
    if (!fp) return 0;
    while (fgets(line, sizeof line, fp) && nitems < MAXI) {
        char *f[5], *p = line;
        int k;
        Item *it = &items[nitems];
        if (line[0] == '#' || !strchr(line, '|')) continue;
        for (k = 0; k < 5; k++) {
            char *e;
            while (*p == ' ') p++;
            f[k] = p;
            e = strchr(p, '|');
            if (e && k < 4) { *e = 0; p = e + 1; } else p = p + strlen(p);
            e = f[k] + strlen(f[k]);
            while (e > f[k] && (e[-1] == ' ' || e[-1] == '\n' || e[-1] == '\r')) { e--; *e = 0; }
        }
        strncpy(it->label, f[0], 39);
        strncpy(it->key, f[1], 31);
        strncpy(it->kind, f[2], 23);
        strncpy(it->val, f[3], 99);
        strncpy(it->help, f[4], 79);
        it->src = 2;
        nitems++;
    }
    fclose(fp);
    // the saved values
    fp = fopen(cfg, "r");
    if (fp) {
        while (fgets(line, sizeof line, fp)) {
            int i;
            char *v = strchr(line, ' ');
            if (!v) continue;
            *v = 0;
            v++;
            if (strchr(v, '\r')) *strchr(v, '\r') = 0;
            if (strchr(v, '\n')) *strchr(v, '\n') = 0;
            for (i = 0; i < nitems; i++) if (!strcmp(items[i].key, line)) strncpy(items[i].val, v, 99);
        }
        fclose(fp);
    }
    return nitems;
}

int apply(Item *it, char *v)
{
    char cmd[200];
    int r;
    if (it->src == 0) sprintf(cmd, "set %s %s", it->key, v[0] ? v : "\"\"");
    else if (it->src == 1) sprintf(cmd, "net set %s %s", it->key, v);
    else sprintf(cmd, "setting %s %s %s", pkgname, it->key, v[0] ? v : "\"\"");
    r = system(cmd);
    if (r == 0) strncpy(it->val, v, 99);
    return r;
}

int needs_restart(char *key)
{
    return !strcmp(key, "code_cache_kb") || !strcmp(key, "lcd_bits") || !strcmp(key, "lcd_madctl");
}

void bar(int y, char *t, int fg, int bg)
{
    int i, w = screen_cols();
    gotoxy(0, y);
    textcolor(fg);
    textbackground(bg);
    printf("%s", t);
    for (i = strlen(t); i < w; i++) printf(" ");
    textcolor(WHITE);
    textbackground(BLACK);
}

void draw(char *title, int sel, int top, char *msg)
{
    int i, rows = screen_rows() - 4, w = screen_cols();
    char t[80];
    cls();
    sprintf(t, " Settings: %s", title);
    bar(0, t, WHITE, BLUE);
    for (i = 0; i < rows && top + i < nitems; i++) {
        Item *it = &items[top + i];
        gotoxy(0, 1 + i);
        if (top + i == sel) { textcolor(BLACK); textbackground(CYAN); }
        printf(" %-*.*s %-*.*s", w / 2 - 1, w / 2 - 1, it->label, w - w / 2 - 2, w - w / 2 - 2,
               !strcmp(it->kind, "secret") ? (it->val[0] ? "****" : "") : it->val);
        textcolor(WHITE);
        textbackground(BLACK);
    }
    gotoxy(0, rows + 1);
    textcolor(GRAY);
    if (nitems) {
        Item *it = &items[sel];
        printf("%.*s", w, it->help[0] ? it->help : it->kind);
    }
    textcolor(WHITE);
    bar(rows + 2, msg[0] ? msg : " Up/Down  Left/Right change  Enter type  Esc back", BLACK, WHITE);
}

void edit_page(char *title)
{
    int sel = 0, top = 0, k, rows = screen_rows() - 4;
    char msg[80], v[100];
    msg[0] = 0;
    for (;;) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        draw(title, sel, top, msg);
        msg[0] = 0;
        k = getkey();
        if (k == KEY_ESC || k == 'q') return;
        if (!nitems) continue;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel < nitems - 1) sel++;
        else if (k == KEY_LEFT || k == KEY_RIGHT) {
            Item *it = &items[sel];
            int lo = 0, hi = 1000000, x, step = 1;
            if (!strncmp(it->kind, "int", 3)) {
                sscanf(it->kind + 3, " %d %d", &lo, &hi);
                if (sscanf(it->kind + 3, " %d..%d", &lo, &hi) < 2) sscanf(it->kind + 3, " %d %d", &lo, &hi);
                if (hi - lo > 200) step = (hi - lo) / 100;
                x = atoi(it->val) + (k == KEY_RIGHT ? step : -step);
                if (x < lo) x = lo;
                if (x > hi) x = hi;
                sprintf(v, "%d", x);
                if (apply(it, v)) strcpy(msg, " not accepted");
                else if (needs_restart(it->key)) strcpy(msg, " saved; takes effect after a restart");
            } else if (!strcmp(it->kind, "bool") || !strcmp(it->val, "0") || !strcmp(it->val, "1")) {
                strcpy(v, atoi(it->val) ? "0" : "1");
                if (apply(it, v)) strcpy(msg, " not accepted");
            }
        } else if (k == KEY_ENTER || k == 13) {
            Item *it = &items[sel];
            int n = 0, c;
            gotoxy(0, screen_rows() - 1);
            textcolor(BLACK);
            textbackground(WHITE);
            printf(" %s = ", it->key);
            for (c = strlen(it->key) + 4; c < screen_cols(); c++) printf(" ");
            gotoxy(strlen(it->key) + 4, screen_rows() - 1);
            if (!strcmp(it->kind, "secret")) n = getpass("", v, sizeof v);
            else {
                v[0] = 0;
                for (;;) {
                    c = getkey();
                    if (c == KEY_ENTER || c == 13) break;
                    if (c == KEY_ESC) { n = -1; break; }
                    if ((c == KEY_BACKSPACE || c == 127) && n > 0) { n--; v[n] = 0; printf("\b \b"); }
                    else if (c >= 32 && c < 127 && n < 98) { v[n++] = c; v[n] = 0; printf("%c", c); }
                }
            }
            textcolor(WHITE);
            textbackground(BLACK);
            if (n >= 0) {
                if (apply(it, v)) strcpy(msg, " not accepted");
                else if (needs_restart(it->key)) strcpy(msg, " saved; takes effect after a restart");
                else strcpy(msg, " saved");
            }
        }
    }
}

// installed packages that have settings
char pkgs[24][32];
int npkgs;

void find_pkgs(void)
{
    char *buf = malloc(4096), *p;
    int n;
    npkgs = 0;
    if (!buf) return;
    n = listdir("/bin/pkg", buf, 4096);
    p = buf;
    while (n-- > 0 && *p && npkgs < 24) {
        char kind, name[64], path[120];
        int size, info[2];
        char *e = strchr(p, '\n');
        if (e) *e = 0;
        if (sscanf(p, "%c %d %63s", &kind, &size, name) == 3 && kind == 'D') {
            sprintf(path, "/bin/pkg/%s/settings.txt", name);
            if (stat_path(path, info)) strncpy(pkgs[npkgs++], name, 31);
        }
        p = e ? e + 1 : p + strlen(p);
    }
    free(buf);
}

int open_page(char *name)
{
    int i;
    char t[60];
    for (i = 0; page_names[i]; i++)
        if (!strcmp(page_names[i], name)) { load_core(i); edit_page(page_titles[i]); return 1; }
    if (load_pkg(name)) { sprintf(t, "package %s", name); edit_page(t); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    int sel = 0, k, i, n;
    if (argc > 1) {
        if (!open_page(argv[1])) { printf("settings: no page called %s\n", argv[1]); return 1; }
        cls();
        return 0;
    }
    find_pkgs();
    for (;;) {
        int rows;
        n = 7 + npkgs;
        cls();
        bar(0, " Settings", WHITE, BLUE);
        for (i = 0; i < n; i++) {
            gotoxy(0, 1 + i);
            if (i == sel) { textcolor(BLACK); textbackground(CYAN); }
            if (i < 7) printf(" %-30s", page_titles[i]);
            else printf(" Package: %-21s", pkgs[i - 7]);
            textcolor(WHITE);
            textbackground(BLACK);
        }
        rows = screen_rows();
        bar(rows - 1, " Up/Down  Enter open  Esc quit", BLACK, WHITE);
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_UP && sel > 0) sel--;
        if (k == KEY_DOWN && sel < n - 1) sel++;
        if (k == KEY_ENTER || k == 13) open_page(sel < 7 ? page_names[sel] : pkgs[sel - 7]);
    }
    cls();
    return 0;
}

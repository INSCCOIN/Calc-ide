// settings - every setting of the OS, the Wi-Fi and installed packages.
//
//   settings            the list of sections
//   settings PAGE       straight to a section: system, display, colours,
//                       editor, sound, memory, keyboard, wifi, or a package
//
// In a section:
//   Up/Down  PgUp/PgDn    choose a setting
//   Left/Right            change it: numbers step, on/off flips, colours
//                         and choices go round. Colours show at once in
//                         the preview at the bottom.
//   Enter                 type a new value
//   H                     what the setting does, its range and its default
//   R                     reset this setting to its default
//   D                     reset the whole section to its defaults
//   Esc                   back
// Every change is saved at once (set / net set / setting). Memory and clock
// changes say when they need a restart.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

#define MAXI 80

typedef struct {
    char key[32];
    char val[100];
    char def[100];
    char kind[40];   // "int LO HI", "color", "text", "net", "bool", "choice a,b", "secret"
    char help[100];
    char label[40];
    int src;         // 0 set, 1 net set, 2 setting PKG
} Item;

Item items[MAXI];
int nitems;
char pkgname[32];
char line[400];
char msg[80];

char *cnames[] = {"black", "red", "green", "brown", "blue", "magenta", "cyan", "lightgray",
                  "darkgray", "lightred", "lightgreen", "yellow", "lightblue", "lightmagenta", "lightcyan", "white", 0};

#define NPAGES 8
char *page_names[] = {"system", "display", "colours", "editor", "sound", "memory", "keyboard", "wifi", 0};
char *page_titles[] = {"System", "Display", "Colours", "Editor", "Sound", "Memory and speed",
                       "Keyboard", "Wi-Fi and network", 0};
char *page_keys[] = {
    "",     // system: everything not on another page
    " width font cursor cursor_style backlight lcd_bits lcd_madctl lcd_invert bl_swap splash splash_ms splash_image ",
    " fg bg editor_fg editor_bg keyword_color type_color string_color comment_color number_color preproc_color linenum_color status_fg status_bg match_color ",
    " syntax line_numbers tabsize autoindent max_files auto_close live_check fmt_save ",
    " mute volume key_click key_click_hz key_click_ms ",
    " vm_mem_kb vm_stack_kb wifi_reserve_kb wifi_off_reserve_kb code_cache_kb cpu_mhz cpu_mhz_idle cpu_mhz_run ",
    " key_repeat_delay key_repeat_rate kbd_backlight break_key history history_save ",
    "",     // wifi: from net set
};

// name, label, what it does
char *about[] = {
    "width", "Screen columns", "40 or 64 characters a line; 64 uses a smaller font",
    "font", "Font", "0 the normal font, 1 the alternative one",
    "fg", "Text colour", "the shell's text colour",
    "bg", "Background", "the shell's background colour",
    "editor_fg", "Editor text", "plain text in the editor",
    "editor_bg", "Editor background", "the editor's background",
    "keyword_color", "Keywords", "if, for, while, return... in the editor",
    "type_color", "Types", "int, char, float, struct... in the editor",
    "string_color", "Strings", "\"text in quotes\" in the editor",
    "comment_color", "Comments", "// and /* */ comments in the editor",
    "number_color", "Numbers", "numbers in the editor",
    "preproc_color", "#include lines", "#include and #define lines in the editor",
    "linenum_color", "Line numbers", "the line numbers down the left of the editor",
    "status_fg", "Status bar text", "the editor's top and bottom bars",
    "status_bg", "Status bar", "the editor's top and bottom bars",
    "match_color", "Find highlight", "what Find and Replace highlight",
    "syntax", "Syntax colours", "colour C code in the editor (1 on, 0 off)",
    "line_numbers", "Line numbers", "show line numbers in the editor",
    "tabsize", "Tab size", "spaces a Tab inserts",
    "autoindent", "Auto indent", "a new line starts under the one before",
    "cursor", "Cursor", "show the text cursor",
    "cursor_style", "Cursor style", "0 an underline, 1 a block",
    "mute", "Mute", "no sound at all",
    "volume", "Volume", "0 to 100",
    "backlight", "Screen brightness", "0 (off) to 255",
    "kbd_backlight", "Keyboard light", "0 (off) to 255",
    "cpu_mhz", "CPU speed", "MHz; 0 is the chip's own speed (150 on a Pico 2). Above 150 overclocks",
    "vm_mem_kb", "Program memory", "KB for a running program; 0 gives it all free memory",
    "vm_stack_kb", "Program stack", "KB of stack for a running program (deep recursion needs more)",
    "wifi_reserve_kb", "Wi-Fi reserve", "KB kept free for Wi-Fi and HTTPS while a program runs",
    "wifi_off_reserve_kb", "Reserve, Wi-Fi off", "KB kept free while a program runs without Wi-Fi",
    "code_cache_kb", "Code cache", "KB of flash keeping compiled programs (needs a restart)",
    "history", "History lines", "commands Up remembers",
    "key_click", "Key click", "a click on every key press",
    "lcd_bits", "LCD colour bits", "16 or 18; only for odd screens (needs a restart)",
    "lcd_madctl", "LCD orientation", "the screen's MADCTL byte; 72 is normal (needs a restart)",
    "lcd_invert", "LCD invert", "1 for the PicoCalc's screen",
    "bl_swap", "Swap backlights", "1 if the screen and keyboard lights are the wrong way round",
    "cpu_mhz_idle", "CPU at the prompt", "MHz while waiting at the prompt; 0 = cpu_mhz",
    "cpu_mhz_run", "CPU running", "MHz while compiling or running; 0 = cpu_mhz",
    "splash", "Boot splash", "show the splash screen at power-on",
    "splash_ms", "Splash time", "milliseconds the splash stays",
    "show_stats", "Run stats", "after a program, show its time and memory",
    "auto_close", "Auto close", "typing ( [ { or a quote adds the closing one",
    "i2c_sda", "I2C SDA pin", "GP pin for i2c_open()'s data line: 0, 4, 8, 12, 16, 20 or 28",
    "i2c_scl", "I2C SCL pin", "GP pin for the clock line: the one after SDA",
    "i2c_khz", "I2C speed", "kHz; 100 suits most sensors, 400 is fast mode",
    "live_check", "Live errors", "when you stop typing in a .c file, compile it and underline the first error",
    "fmt_save", "Tidy on save", "run fmt on C files when saving (needs the fmt package)",
    "max_files", "Open files", "files the editor can have open at once (1 to 8)",
    "history_save", "Save history", "keep command history on the SD card",
    "key_click_hz", "Click pitch", "Hz of the key click",
    "key_click_ms", "Click length", "milliseconds of the key click",
    "key_repeat_delay", "Repeat delay", "ms a key is held before it repeats",
    "key_repeat_rate", "Repeat rate", "repeats a second",
    "prompt", "Prompt", "$p is the folder, $t the time, $d the date",
    "home", "Home folder", "where cd with no folder goes",
    "autoexec", "Autoexec", "a script run at power-on (empty: none)",
    "splash_image", "Splash image", "a BMP shown at power-on instead of the splash",
    "break_key", "Break key", "the key that stops a program: both, esc, or brk",
    "script_path", "Script path", "folders searched for NAME.sh commands",
    "lock_pin", "Lock PIN", "the PIN 'lock' asks for (shown as ****)",
    0
};

int on_page(char *key, int page)
{
    char k[40];
    int i;
    sprintf(k, " %s ", key);
    if (page >= 1 && page <= 6) return strstr(page_keys[page], k) != 0;
    if (page == 0) {
        for (i = 1; i <= 6; i++) if (strstr(page_keys[i], k)) return 0;
        return 1;
    }
    return 0;
}

void describe(Item *it)
{
    int i;
    for (i = 0; about[i]; i += 3)
        if (!strcmp(about[i], it->key)) {
            strncpy(it->label, about[i + 1], 39);
            strncpy(it->help, about[i + 2], 99);
            return;
        }
    strncpy(it->label, it->key, 39);
}

// split "a<TAB>b<TAB>..." into up to 5 fields
int fields(char *s, char **f)
{
    int n = 1, i;
    for (i = 0; i < 5; i++) f[i] = "";
    f[0] = s;
    while (*s && n < 5) {
        if (*s == '\t') { *s = 0; f[n++] = s + 1; }
        s++;
    }
    return n;
}

void load_core(int page)
{
    int i;
    char *f[5];
    nitems = 0;
    if (page == 7) {
        for (i = 0; conf_key(1000 + i, line, sizeof line) && nitems < MAXI; i++) {
            Item *it = &items[nitems];
            memset(it, 0, sizeof(Item));
            fields(line, f);
            strncpy(it->key, f[0], 31);
            strncpy(it->val, f[1], 99);
            strncpy(it->help, f[3], 99);
            strncpy(it->def, f[4], 99);
            strcpy(it->kind, strstr(f[3], "(1/0)") ? "bool" : "text");
            strncpy(it->label, f[0], 39);
            it->src = 1;
            nitems++;
        }
        return;
    }
    for (i = 0; conf_key(i, line, sizeof line) && nitems < MAXI; i++) {
        Item *it = &items[nitems];
        fields(line, f);
        if (!on_page(f[0], page)) continue;
        memset(it, 0, sizeof(Item));
        strncpy(it->key, f[0], 31);
        strncpy(it->val, f[1], 99);
        strncpy(it->kind, f[2][0] ? f[2] : "text", 39);
        if (!strcmp(it->kind, "int 0 1")) strcpy(it->kind, "bool");
        if (!strcmp(it->key, "lock_pin")) strcpy(it->kind, "secret");
        if (!strcmp(it->key, "break_key")) strcpy(it->kind, "choice both,esc,brk");
        strncpy(it->def, f[3], 99);
        describe(it);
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
        memset(it, 0, sizeof(Item));
        strncpy(it->label, f[0], 39);
        strncpy(it->key, f[1], 31);
        strncpy(it->kind, f[2], 39);
        strncpy(it->val, f[3], 99);
        strncpy(it->def, f[3], 99);
        strncpy(it->help, f[4], 99);
        it->src = 2;
        nitems++;
    }
    fclose(fp);
    fp = fopen(cfg, "r");       // the saved values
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

int needs_restart(char *key)
{
    return !strcmp(key, "code_cache_kb") || !strcmp(key, "lcd_bits") || !strcmp(key, "lcd_madctl");
}

int apply(Item *it, char *v)
{
    char cmd[220];
    int r;
    if (it->src == 0) sprintf(cmd, "set %s %s", it->key, v[0] ? v : "\"\"");
    else if (it->src == 1) sprintf(cmd, "net set %s %s", it->key, v[0] ? v : "\"\"");
    else sprintf(cmd, "setting %s %s %s", pkgname, it->key, v[0] ? v : "\"\"");
    r = system(cmd);
    if (r == 0) {
        strncpy(it->val, v, 99);
        if (needs_restart(it->key)) strcpy(msg, " saved; takes effect after a restart");
    } else strcpy(msg, " not accepted");
    return r;
}

int color_num(char *v)
{
    int i;
    for (i = 0; cnames[i]; i++) if (!strcmp(cnames[i], v)) return i;
    if (v[0] >= '0' && v[0] <= '9') return atoi(v) & 15;
    return 7;
}

// the value as it is shown
void shown(Item *it, char *out, int w)
{
    if (!strcmp(it->kind, "secret")) strcpy(out, it->val[0] ? "****" : "(none)");
    else if (!strcmp(it->kind, "bool")) strcpy(out, atoi(it->val) ? "on" : "off");
    else if (!it->val[0]) strcpy(out, "(none)");
    else { strncpy(out, it->val, w); out[w] = 0; }
}

void bar(int y, char *t, int fg, int bg)
{
    int i, w = screen_cols();
    gotoxy(0, y);
    textcolor(fg);
    textbackground(bg);
    printf("%.*s", w, t);
    for (i = strlen(t); i < w; i++) printf(" ");
    textcolor(WHITE);
    textbackground(BLACK);
}

char *val_of(char *key)
{
    int i;
    for (i = 0; i < nitems; i++) if (!strcmp(items[i].key, key)) return items[i].val;
    return "lightgray";
}

void put(char *s, char *fgkey, char *bgkey)
{
    textcolor(color_num(val_of(fgkey)));
    textbackground(color_num(val_of(bgkey)));
    printf("%s", s);
}

// the colours page: a shell line and a few lines of code in the colours chosen
int preview_rows(int page) { return page == 2 ? 6 : 0; }

void preview(int y)
{
    int w = screen_cols(), i;
    gotoxy(0, y);
    put(" /> ls -l   (the shell)", "fg", "bg");
    for (i = 23; i < w; i++) printf(" ");
    gotoxy(0, y + 1);
    put(" main.c*  Ln 3  Col 9", "status_fg", "status_bg");
    for (i = 21; i < w; i++) printf(" ");
    gotoxy(0, y + 2);
    put("  1 ", "linenum_color", "editor_bg");
    put("#include <stdio.h>", "preproc_color", "editor_bg");
    for (i = 22; i < w; i++) printf(" ");
    gotoxy(0, y + 3);
    put("  2 ", "linenum_color", "editor_bg");
    put("int", "type_color", "editor_bg");
    put(" main(", "editor_fg", "editor_bg");
    put("void", "type_color", "editor_bg");
    put(") {  ", "editor_fg", "editor_bg");
    put("// hi", "comment_color", "editor_bg");
    for (i = 4 + 3 + 6 + 4 + 5 + 5; i < w; i++) printf(" ");
    gotoxy(0, y + 4);
    put("  3 ", "linenum_color", "editor_bg");
    put("    ", "editor_fg", "editor_bg");
    put("return", "keyword_color", "editor_bg");
    put(" ", "editor_fg", "editor_bg");
    put("42", "number_color", "editor_bg");
    put("; ", "editor_fg", "editor_bg");
    put("\"ok\"", "string_color", "editor_bg");
    put(" ", "editor_fg", "editor_bg");
    put("main", "editor_fg", "match_color");
    for (i = 4 + 4 + 6 + 1 + 2 + 2 + 4 + 1 + 4; i < w; i++) printf(" ");
    textcolor(WHITE);
    textbackground(BLACK);
}

void draw(char *title, int page, int sel, int top)
{
    int i, prows = preview_rows(page), rows = screen_rows() - 4 - prows, w = screen_cols(), lw;
    char t[100], v[100];
    cls();
    sprintf(t, " Settings > %s", title);
    bar(0, t, WHITE, BLUE);
    lw = w / 2;
    for (i = 0; i < rows && top + i < nitems; i++) {
        Item *it = &items[top + i];
        gotoxy(0, 1 + i);
        if (top + i == sel) { textcolor(BLACK); textbackground(CYAN); }
        shown(it, v, w - lw - 4);
        printf(" %-*.*s ", lw - 2, lw - 2, it->label);
        if (!strcmp(it->kind, "color")) {
            int c = color_num(it->val);
            textbackground(c);
            textcolor(c == 0 || c == 4 || c == 8 ? WHITE : BLACK);
            printf(" %-*.*s", w - lw - 2, w - lw - 2, v);
        } else printf("%-*.*s", w - lw - 1, w - lw - 1, v);
        textcolor(WHITE);
        textbackground(BLACK);
    }
    if (prows) preview(rows + 1);
    gotoxy(0, rows + 1 + prows);
    textcolor(GRAY);
    if (nitems) {
        Item *it = &items[sel];
        if (strcmp(it->val, it->def) && it->kind[0] != 's') printf(" default: %.*s", w - 11, it->def[0] ? it->def : "(none)");
    }
    textcolor(WHITE);
    bar(rows + 2 + prows, msg[0] ? msg : " <> change  Enter type  H help  R reset", BLACK, WHITE);
}

// word-wrapped text from column x
void wrap(char *s, int x, int y, int w)
{
    int n;
    while (*s) {
        n = strlen(s);
        if (n > w) {
            n = w;
            while (n > 0 && s[n] != ' ') n--;
            if (!n) n = w;
        }
        gotoxy(x, y++);
        printf("%.*s", n, s);
        s += n;
        while (*s == ' ') s++;
    }
}

void show_help(Item *it)
{
    int w = screen_cols(), y = 3;
    char t[120];
    cls();
    sprintf(t, " Help: %s", it->label);
    bar(0, t, WHITE, BLUE);
    gotoxy(1, 2);
    textcolor(YELLOW);
    printf("%s", it->key);
    textcolor(WHITE);
    if (it->help[0]) { wrap(it->help, 1, y + 1, w - 2); y += 2 + strlen(it->help) / (w - 2) + 1; }
    else { gotoxy(1, y + 1); printf("(no description)"); y += 3; }
    gotoxy(1, y++);
    if (!strncmp(it->kind, "int", 3)) {
        int lo = 0, hi = 0;
        sscanf(it->kind + 3, " %d %d", &lo, &hi);
        printf("a number from %d to %d", lo, hi);
    } else if (!strcmp(it->kind, "color")) printf("a colour: Left/Right go through the 16");
    else if (!strcmp(it->kind, "bool")) printf("on or off: Left/Right flip it");
    else if (!strncmp(it->kind, "choice", 6)) printf("one of: %s", it->kind + 7);
    else printf("text: Enter to type it");
    gotoxy(1, y++);
    if (it->kind[0] != 's') printf("now: %s", it->val[0] ? it->val : "(none)");
    gotoxy(1, y++);
    if (it->kind[0] != 's') printf("default: %s", it->def[0] ? it->def : "(none)");
    if (needs_restart(it->key)) { gotoxy(1, y++); printf("takes effect after a restart"); }
    gotoxy(1, y + 1);
    textcolor(GRAY);
    printf("set from the shell: %s %s VALUE", it->src == 0 ? "set" : it->src == 1 ? "net set" : "setting PKG", it->key);
    textcolor(WHITE);
    bar(screen_rows() - 1, " any key: back", BLACK, WHITE);
    getkey();
}

// the next or previous choice of a "choice a,b,c" or colour
void step_list(Item *it, int dir, char *out)
{
    char list[60], *p, *names[20];
    int n = 0, i, at = 0;
    if (!strcmp(it->kind, "color")) {
        i = color_num(it->val);
        strcpy(out, cnames[(i + dir + 16) % 16]);
        return;
    }
    strncpy(list, it->kind + 7, 59);
    list[59] = 0;
    for (p = strtok(list, ","); p && n < 20; p = strtok(0, ",")) names[n++] = p;
    if (!n) { strcpy(out, it->val); return; }
    for (i = 0; i < n; i++) if (!strcmp(names[i], it->val)) at = i;
    strcpy(out, names[(at + dir + n) % n]);
}

void change(Item *it, int dir)
{
    char v[100];
    if (!strncmp(it->kind, "int", 3)) {
        int lo = 0, hi = 1000000, x, step = 1;
        if (sscanf(it->kind + 3, " %d..%d", &lo, &hi) < 2) sscanf(it->kind + 3, " %d %d", &lo, &hi);
        if (hi - lo > 200) step = (hi - lo) / 100;
        x = atoi(it->val) + dir * step;
        if (x < lo) x = lo;
        if (x > hi) x = hi;
        sprintf(v, "%d", x);
        apply(it, v);
    } else if (!strcmp(it->kind, "bool")) {
        strcpy(v, atoi(it->val) ? "0" : "1");
        apply(it, v);
    } else if (!strcmp(it->kind, "color") || !strncmp(it->kind, "choice", 6)) {
        step_list(it, dir, v);
        apply(it, v);
    } else strcpy(msg, " Enter to type a new value");
}

void type_value(Item *it)
{
    char v[100];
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
    if (n >= 0 && !apply(it, v) && !msg[0]) strcpy(msg, " saved");
}

int ask(char *q)
{
    int k;
    bar(screen_rows() - 1, q, BLACK, YELLOW);
    k = getkey();
    return k == 'y' || k == 'Y';
}

void edit_page(char *title, int page)
{
    int sel = 0, top = 0, k, i;
    msg[0] = 0;
    for (;;) {
        int rows = screen_rows() - 4 - preview_rows(page);
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        draw(title, page, sel, top);
        msg[0] = 0;
        k = getkey();
        if (k == KEY_ESC || k == 'q' || k == 'Q') return;
        if (!nitems) continue;
        if (k == KEY_UP) sel = sel > 0 ? sel - 1 : nitems - 1;
        else if (k == KEY_DOWN) sel = sel < nitems - 1 ? sel + 1 : 0;
        else if (k == KEY_PGUP) sel = sel > rows ? sel - rows : 0;
        else if (k == KEY_PGDN) sel = sel + rows < nitems ? sel + rows : nitems - 1;
        else if (k == KEY_LEFT || k == KEY_RIGHT) change(&items[sel], k == KEY_RIGHT ? 1 : -1);
        else if (k == KEY_ENTER || k == 13) {
            Item *it = &items[sel];
            if (!strcmp(it->kind, "bool") || !strcmp(it->kind, "color") || !strncmp(it->kind, "choice", 6)) change(it, 1);
            else type_value(it);
        } else if (k == 'h' || k == 'H' || k == KEY_F1) show_help(&items[sel]);
        else if (k == 'r' || k == 'R') {
            Item *it = &items[sel];
            if (!strcmp(it->kind, "secret")) strcpy(msg, " the PIN has no default");
            else if (!strcmp(it->val, it->def)) strcpy(msg, " already the default");
            else if (!apply(it, it->def) && !msg[0]) sprintf(msg, " %s back to %s", it->label, it->def[0] ? it->def : "(none)");
        } else if (k == 'd' || k == 'D') {
            int n = 0;
            if (!ask(" Reset every setting here to its default? y/n")) continue;
            for (i = 0; i < nitems; i++)
                if (strcmp(items[i].kind, "secret") && strcmp(items[i].val, items[i].def)) { apply(&items[i], items[i].def); n++; }
            sprintf(msg, " %d setting%s reset", n, n == 1 ? "" : "s");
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
    if (!strcmp(name, "colors")) name = "colours";
    for (i = 0; page_names[i]; i++)
        if (!strcmp(page_names[i], name)) { load_core(i); edit_page(page_titles[i], i); return 1; }
    if (load_pkg(name)) { sprintf(t, "Package: %s", name); edit_page(t, -1); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    int sel = 0, k, i, n;
    if (argc > 1) {
        if (!open_page(argv[1])) { printf("settings: no section called %s\n", argv[1]); return 1; }
        cls();
        return 0;
    }
    find_pkgs();
    for (;;) {
        n = NPAGES + npkgs;
        cls();
        bar(0, " Settings", WHITE, BLUE);
        for (i = 0; i < n; i++) {
            gotoxy(0, 1 + i + (i >= NPAGES));
            if (i == NPAGES) { textcolor(GRAY); printf(" Packages"); gotoxy(0, 2 + i); }
            if (i == sel) { textcolor(BLACK); textbackground(CYAN); }
            else textcolor(WHITE);
            if (i < NPAGES) printf("  %-28s", page_titles[i]);
            else printf("  %-28s", pkgs[i - NPAGES]);
            textcolor(WHITE);
            textbackground(BLACK);
        }
        bar(screen_rows() - 1, " Up/Down  Enter open  Esc quit", BLACK, WHITE);
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_UP) sel = sel > 0 ? sel - 1 : n - 1;
        if (k == KEY_DOWN) sel = sel < n - 1 ? sel + 1 : 0;
        if (k == KEY_ENTER || k == 13 || k == KEY_RIGHT) open_page(sel < NPAGES ? page_names[sel] : pkgs[sel - NPAGES]);
    }
    cls();
    return 0;
}

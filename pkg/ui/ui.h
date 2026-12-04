// ui.h - menus, list pickers, input boxes and bars for PicoCalc programs.
//     #include <ui.h>
// Installed to /include by the ui package (pkg install ui).
//
//   ui_title("My app");                  a bar across the top
//   ui_status("Enter pick  Esc back");   a bar across the bottom
//   k = ui_menu("Pick one", items, n, 0);         index, or -1 for Esc
//   k = ui_list("Files", items, n, 0, "ad");   like ui_menu, and A or D end it
//                                  too (-2 when empty); ui_key says which key
//   ui_hint = "A add  D delete";   the status bar lists show
//   ui_input("Name:", buf, sizeof buf)    1 if Enter, 0 if Esc (UI_TIMEOUT if idle);
//                                         buf holds the starting text
//   ui_idle_ms = 60000;                   lists and inputs return UI_TIMEOUT when idle
//   ui_password("Password:", buf, max)    the same, typed as *
//   ui_confirm("Delete it?")              1 for y
//   ui_message("Title", "long text ...")  a wrapped text box, any key
//   ui_wrap(x, y, w, h, text)             wrapped text; returns the rows used
// Colours: UI_BAR_FG/UI_BAR_BG and UI_SEL_FG/UI_SEL_BG can be changed.
#ifndef UI_H
#define UI_H
#include <stdio.h>
#include <string.h>
#include <picocalc.h>

int UI_BAR_FG = BLACK, UI_BAR_BG = CYAN, UI_SEL_FG = BLACK, UI_SEL_BG = WHITE;
int ui_key;                 // the key that ended ui_list
char *ui_keys = "";         // extra keys that end ui_list (e.g. "adx")
char *ui_hint = "Up/Down pick  Enter choose  Esc back";   // the status bar of lists
int ui_idle_ms;             // if set, lists and inputs give up after this long
                            // without a key and return UI_TIMEOUT
#define UI_TIMEOUT -3

// a key, or UI_TIMEOUT after ui_idle_ms without one
int ui_getkey(void)
{
    int start = millis(), k;
    if (ui_idle_ms <= 0) return getkey();
    for (;;) {
        k = inkey();
        if (k) return k;
        if (millis() - start >= ui_idle_ms) return UI_TIMEOUT;
        delay(20);
    }
}

void ui_bar(int y, char *text, int fg, int bg)
{
    int w = screen_cols() - 1;
    gotoxy(0, y);
    textcolor(fg);
    textbackground(bg);
    printf(" %-*.*s", w - 1, w - 1, text);
    textbackground(BLACK);
    textcolor(WHITE);
}

void ui_title(char *text) { ui_bar(0, text, UI_BAR_FG, UI_BAR_BG); }
void ui_status(char *text) { ui_bar(screen_rows() - 1, text, BLACK, WHITE); }

void ui_clear_rows(int from, int to)
{
    int y;
    for (y = from; y <= to; y++) { gotoxy(0, y); printf("%*s", screen_cols() - 1, ""); }
}

// a scrolling list between the title and the status bar
int ui_list(char *title, char **items, int n, int sel, char *keys)
{
    int top = 0, rows = screen_rows() - 2, i, k, w = screen_cols() - 1;
    if (sel < 0 || sel >= n) sel = 0;
    cls();
    for (;;) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        ui_title(title);
        ui_status(ui_hint);
        for (i = 0; i < rows; i++) {
            gotoxy(0, 1 + i);
            if (top + i >= n) { printf("%*s", w, ""); continue; }
            textcolor(top + i == sel ? UI_SEL_FG : WHITE);
            textbackground(top + i == sel ? UI_SEL_BG : BLACK);
            printf(" %-*.*s", w - 1, w - 1, items[top + i]);
            textbackground(BLACK);
        }
        if (!n) { gotoxy(1, 2); textcolor(GRAY); printf("(empty)"); textcolor(WHITE); }
        refresh();
        k = ui_getkey();
        ui_key = k;
        if (k == UI_TIMEOUT) return UI_TIMEOUT;
        if (k == KEY_ESC) return -1;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel < n - 1) sel++;
        else if (k == KEY_PGUP) sel = sel > rows ? sel - rows : 0;
        else if (k == KEY_PGDN) sel = sel + rows < n - 1 ? sel + rows : n - 1;
        else if (k == KEY_HOME) sel = 0;
        else if (k == KEY_END) sel = n - 1;
        else if ((k == KEY_ENTER || k == '\r' || k == '\n') && n) return sel;
        else if (k > 0 && k < 256 && keys && strchr(keys, tolower(k))) return n ? sel : -2;
    }
}

int ui_menu(char *title, char **items, int n, int sel)
{
    return ui_list(title, items, n, sel, "");
}

// reads a line at the bottom of the screen; mask: show * for each character
int ui_read(char *prompt, char *buf, int max, int mask)
{
    int n = strlen(buf), k, w = screen_cols() - 1, y = screen_rows() - 1, i, show;
    if (n >= max) n = max - 1, buf[n] = 0;
    for (;;) {
        gotoxy(0, y);
        textcolor(BLACK);
        textbackground(BRIGHT_YELLOW);
        printf(" %s ", prompt);
        textbackground(BLACK);
        textcolor(BRIGHT_WHITE);
        show = w - strlen(prompt) - 3;
        i = n > show ? n - show : 0;
        for (; i < n; i++) putchar(mask ? '*' : buf[i]);
        textcolor(BLACK);
        textbackground(WHITE);
        putchar(' ');
        textbackground(BLACK);
        textcolor(WHITE);
        printf("%*s", w - (int)strlen(prompt) - 3 - (n < show ? n : show), "");
        refresh();
        k = ui_getkey();
        if (k == UI_TIMEOUT) return UI_TIMEOUT;
        if (k == KEY_ESC) return 0;
        if (k == KEY_ENTER || k == '\r' || k == '\n') return 1;
        if ((k == KEY_BACKSPACE || k == 127 || k == 8) && n > 0) buf[--n] = 0;
        else if (k >= 32 && k < 127 && n < max - 1) { buf[n++] = k; buf[n] = 0; }
    }
}

int ui_input(char *prompt, char *buf, int max) { return ui_read(prompt, buf, max, 0); }
int ui_password(char *prompt, char *buf, int max) { buf[0] = 0; return ui_read(prompt, buf, max, 1); }

int ui_confirm(char *q)
{
    int k;
    char t[100];
    snprintf(t, sizeof t, "%s (y/n)", q);
    ui_bar(screen_rows() - 1, t, BRIGHT_WHITE, RED);
    refresh();
    k = getkey();
    return k == 'y' || k == 'Y';
}

// word-wrapped text in a box; returns the rows used
int ui_wrap(int x, int y, int w, int h, char *text)
{
    int row = 0, n, j;
    char *p = text;
    while (*p && row < h) {
        while (*p == ' ') p++;
        n = 0;
        while (p[n] && p[n] != '\n' && n < w) n++;
        if (p[n] && p[n] != '\n' && n == w) {    // break at a space
            j = n;
            while (j > 0 && p[j] != ' ') j--;
            if (j > 0) n = j;
        }
        gotoxy(x, y + row);
        printf("%-*.*s", w, n, p);
        p += n;
        if (*p == '\n') p++;
        row++;
    }
    return row;
}

void ui_message(char *title, char *text)
{
    cls();
    ui_title(title);
    ui_wrap(1, 2, screen_cols() - 3, screen_rows() - 4, text);
    ui_status("any key");
    refresh();
    getkey();
    cls();
}

#endif

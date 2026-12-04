// ui - a demo of ui.h, the menu and input library for your programs.
// Look at /pkg/ui/demo.c and /include/ui.h to use it.
#include <stdio.h>
#include <ui.h>

char *items[] = {"Say hello", "Type a password", "A long message", "Pick a fruit", "Quit"};
char *fruit[] = {"Apple", "Banana", "Cherry", "Date", "Elderberry", "Fig", "Grape"};

int main(void)
{
    char name[40], pass[40], t[80];
    int k = 0;
    for (;;) {
        k = ui_menu("ui.h demo", items, 5, k);
        if (k < 0 || k == 4) break;
        if (k == 0) {
            strcpy(name, "PicoCalc");
            if (ui_input("Your name:", name, sizeof name)) { sprintf(t, "Hello, %s!", name); ui_message("Hello", t); }
        } else if (k == 1) {
            if (ui_password("Password:", pass, sizeof pass)) { sprintf(t, "You typed %d characters.", (int)strlen(pass)); ui_message("Password", t); }
        } else if (k == 2) {
            ui_message("ui.h", "ui.h gives your programs a title bar, a status bar, menus and scrolling lists, "
                       "input and password boxes, yes/no questions and wrapped text like this. "
                       "#include <ui.h> once the ui package is installed, and look at /pkg/ui/demo.c.");
        } else if (k == 3) {
            int f;
            f = ui_list("Fruit", fruit, 7, 0, "");
            if (f >= 0 && ui_confirm(fruit[f])) ui_message("Fruit", fruit[f]);
        }
    }
    cls();
    return 0;
}

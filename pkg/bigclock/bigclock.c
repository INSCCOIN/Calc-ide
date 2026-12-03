// bigclock.c - a big digital clock. The time comes from the network
// (join Wi-Fi first, or: date set 2026-12-03 14:05). Any key stops.
#include <stdio.h>
#include <picocalc.h>

// 3x5 digits, one row per string, '#' = block
char *font[11][5] = {
    {"###", "# #", "# #", "# #", "###"}, {"  #", "  #", "  #", "  #", "  #"},
    {"###", "  #", "###", "#  ", "###"}, {"###", "  #", "###", "  #", "###"},
    {"# #", "# #", "###", "  #", "  #"}, {"###", "#  ", "###", "  #", "###"},
    {"###", "#  ", "###", "# #", "###"}, {"###", "  #", "  #", "  #", "  #"},
    {"###", "# #", "###", "# #", "###"}, {"###", "# #", "###", "  #", "###"},
    {"   ", " # ", "   ", " # ", "   "}};
char *days[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
char *months[12] = {"January", "February", "March", "April", "May", "June", "July",
                    "August", "September", "October", "November", "December"};

void glyph(int g, int x, int y)
{
    int r, c;
    for (r = 0; r < 5; r++)
        for (c = 0; c < 3; c++) {
            gotoxy(x + c * 2, y + r);
            if (font[g][r][c] == '#') { textbackground(CYAN); printf("  "); textbackground(BLACK); }
            else printf("  ");
        }
}

int main(void)
{
    int v[8], last = -1, x, y;
    char line[48];
    if (!date_now(v)) {
        printf("The time is not set.\n");
        printf("Join Wi-Fi (wifi join NAME), or: date set 2026-12-03 14:05\n");
        return 1;
    }
    cursor(0);
    cls();
    while (!kbhit()) {
        date_now(v);
        if (v[5] != last) {
            last = v[5];
            x = (screen_cols() - 38) / 2;
            y = 8;
            glyph(v[3] / 10, x, y);
            glyph(v[3] % 10, x + 7, y);
            glyph(10, x + 13, y);
            glyph(v[4] / 10, x + 17, y);
            glyph(v[4] % 10, x + 24, y);
            gotoxy(x + 31, y + 4);
            textcolor(BRIGHT_CYAN);
            printf(":%02d", v[5]);
            textcolor(WHITE);
            sprintf(line, "%s, %d %s %d", days[v[6]], v[2], months[v[1] - 1], v[0]);
            gotoxy((screen_cols() - strlen(line)) / 2, y + 8);
            printf("%s    ", line);
            refresh();
        }
        delay(100);
    }
    getkey();
    cls();
    cursor(1);
    return 0;
}

/* top - a live system monitor. Any key quits. */
#include <stdio.h>
#include <picocalc.h>

int main(void)
{
    int t0 = millis(), up, b;
    cursor(0);
    for (;;) {
        cls();
        setcolor(YELLOW, BLACK);
        printf("CalcIDE system monitor            any key: quit\n\n");
        setcolor(WHITE, BLACK);
        up = millis() / 1000;
        printf("uptime     %dh %02dm %02ds\n", up / 3600, up / 60 % 60, up % 60);
        printf("CPU        %d MHz, %d C\n", cpu_mhz(), cpu_temp());
        b = battery();
        if (b >= 0) printf("battery    %d%%%s\n", b, battery_charging() ? " (charging)" : "");
        printf("heap free  %d bytes (this program)\n\n", heap_free());
        system("mem");
        system("date");
        for (b = 0; b < 20; b++) { if (kbhit()) { getkey(); cursor(1); return 0; } delay(50); }
    }
}

// weather.c - the weather from wttr.in.  weather [PLACE]
// e.g. weather, weather London, weather "New York"
#include <stdio.h>
#include <string.h>

char url[200], body[2048], err[120];

// spaces in a place name become +
void add_place(char *dst, char *s)
{
    while (*dst) dst++;
    while (*s) {
        *dst++ = *s == ' ' ? '+' : *s;
        s++;
    }
    *dst = 0;
}

int main(int argc, char **argv)
{
    int i, n;
    if (!wifi_up()) {
        net_error(err, sizeof(err));
        printf("No network: %s\n", err);
        return 1;
    }
    strcpy(url, "https://wttr.in/");
    for (i = 1; i < argc; i++) {
        if (i > 1) strcat(url, "+");
        add_place(url, argv[i]);
    }
    // format: place, condition, temperature, wind, humidity
    strcat(url, "?format=%l:+%C+%t,+wind+%w,+humidity+%h\\n&m");
    n = http_get_str(url, body, sizeof(body));
    if (n < 0) {
        net_error(err, sizeof(err));
        printf("weather: %s\n", err);
        return 1;
    }
    // drop characters the PicoCalc font does not have
    for (i = 0; body[i]; i++)
        if ((unsigned char)body[i] >= 128) body[i] = ' ';
    printf("%s", body);
    if (n && body[n - 1] != '\n') printf("\n");
    return 0;
}

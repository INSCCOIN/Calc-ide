// json - look inside a JSON file.
//   json FILE              the whole file, indented
//   json FILE PATH         one value: json weather.json main.temp
//   json FILE PATH -k      the names in an object, or the size of an array
// Paths: dots between names, [n] for the n-th item: list[0].weather[0].main
// For programs: #include <json.h> (see /include/json.h).
#include <json.h>

int main(int argc, char **argv)
{
    FILE *f;
    char *js, *out;
    int n, i, t;
    char v[200];
    if (argc < 2) {
        printf("usage: json FILE [PATH] [-k]\n  json data.json list[0].name\n");
        return 1;
    }
    f = fopen(argv[1], "r");
    if (!f) { printf("json: cannot open %s\n", argv[1]); return 1; }
    n = fsize(f);
    js = malloc(n + 1);
    if (!js) { printf("json: too big\n"); return 1; }
    n = fread(js, 1, n, f);
    js[n] = 0;
    fclose(f);
    if (argc < 3) {
        out = malloc(n * 3 + 64);
        if (!out) { printf("%s\n", js); return 0; }
        json_pretty(js, out, n * 3 + 64);
        printf("%s\n", out);
        return 0;
    }
    t = json_type(js, argv[2]);
    if (t == J_NONE) { printf("json: nothing at %s\n", argv[2]); return 1; }
    if (argc > 3 && !strcmp(argv[3], "-k")) {
        if (t == J_OBJ) for (i = 0; json_key(js, argv[2], i, v, sizeof v); i++) printf("%s\n", v);
        else if (t == J_ARR) printf("%d items\n", json_len(js, argv[2]));
        else printf("json: %s is not an object or array\n", argv[2]);
        return 0;
    }
    if (t == J_OBJ || t == J_ARR) {
        char *p = json_find(js, argv[2], &n);
        char save = p[n];
        p[n] = 0;
        out = malloc(n * 3 + 64);
        if (out) { json_pretty(p, out, n * 3 + 64); printf("%s\n", out); }
        p[n] = save;
        return 0;
    }
    json_str(js, argv[2], v, sizeof v);
    printf("%s\n", v);
    return 0;
}

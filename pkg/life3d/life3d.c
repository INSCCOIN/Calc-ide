// life3d - cellular automata in 3D, drawn with gfx3d.
//
// A cube of 12x12x12 cells (its sides wrap round). Each generation a cell
// counts its 26 neighbours: an empty one with the right count is born,
// a live one with the right count survives, the rest die. The rules are
// written B (born) / S (survive); new cells are yellow, old ones go red.
//
//   Left/Right turn   Up/Down tilt   + - closer, further
//   Space pause       N one step (paused)   R new random start
//   1-4 the rule      W wireframe   Esc quit
//   life3d -b         time 20 generations (no drawing)
#include <gfx3d.h>

#define N 12
#define NN (N * N * N)

char cells[NN], next_[NN], age[NN];
int gen, alive, rule, paused;
char *rname[4] = {"B5/S45", "B4/S34", "B5/S456", "B6/S567"};
char *rlabel[4] = {"4555", "ROCKS", "GROWTH", "5766"};
int born[4], surv[4];
float dens[4] = {0.25f, 0.25f, 0.25f, 0.25f};
int rad[4] = {5, 3, 3, 5};       // the size of the random start
Mesh *cube;

int bits(int lo, int hi) { int m = 0, i; for (i = lo; i <= hi; i++) m |= 1 << i; return m; }

void rules(void)
{
    born[0] = 1 << 5;        surv[0] = bits(4, 5);
    born[1] = 1 << 4;        surv[1] = bits(3, 4);
    born[2] = 1 << 5;        surv[2] = bits(4, 6);
    born[3] = 1 << 6;        surv[3] = bits(5, 7);
}

int at(int x, int y, int z) { return ((x + N) % N) + ((y + N) % N) * N + ((z + N) % N) * N * N; }

void seed(void)
{
    int x, y, z, c = N / 2, r = rad[rule];
    memset(cells, 0, NN);
    memset(age, 0, NN);
    for (z = 0; z < N; z++)
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++)
                if (abs(x - c) <= r && abs(y - c) <= r && abs(z - c) <= r && rand() % 1000 < dens[rule] * 1000)
                    cells[at(x, y, z)] = 1;
    gen = 0;
    alive = 0;
    for (x = 0; x < NN; x++) alive += cells[x];
}

void step(void)
{
    int x, y, z, dx, dy, dz, n, i;
    alive = 0;
    for (z = 0; z < N; z++)
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                n = 0;
                for (dz = -1; dz <= 1; dz++)
                    for (dy = -1; dy <= 1; dy++)
                        for (dx = -1; dx <= 1; dx++)
                            if ((dx || dy || dz) && cells[at(x + dx, y + dy, z + dz)]) n++;
                i = at(x, y, z);
                next_[i] = cells[i] ? (surv[rule] >> n) & 1 : (born[rule] >> n) & 1;
                if (next_[i]) { alive++; if (age[i] < 100) age[i]++; } else age[i] = 0;
            }
    memcpy(cells, next_, NN);
    gen++;
}

int hidden(int x, int y, int z)     // covered on all six sides: no need to draw it
{
    if (x == 0 || y == 0 || z == 0 || x == N - 1 || y == N - 1 || z == N - 1) return 0;
    return cells[at(x - 1, y, z)] && cells[at(x + 1, y, z)] && cells[at(x, y - 1, z)]
        && cells[at(x, y + 1, z)] && cells[at(x, y, z - 1)] && cells[at(x, y, z + 1)];
}

void draw(float yaw, float pitch, float dist)
{
    int x, y, z, i, a, h;
    float ya = yaw * 3.14159f / 180, pa = pitch * 3.14159f / 180, o = (N - 1) / 2.0f;
    d3_look_at(sinf(ya) * cosf(pa) * dist, sinf(pa) * dist, -cosf(ya) * cosf(pa) * dist, 0, 0, 0);
    d3_clear(G_BLACK);
    // the edges of the cube
    d3_line(-o - 0.5f, -o - 0.5f, -o - 0.5f, o + 0.5f, -o - 0.5f, -o - 0.5f, G_DARKGRAY);
    d3_line(-o - 0.5f, -o - 0.5f, -o - 0.5f, -o - 0.5f, o + 0.5f, -o - 0.5f, G_DARKGRAY);
    d3_line(-o - 0.5f, -o - 0.5f, -o - 0.5f, -o - 0.5f, -o - 0.5f, o + 0.5f, G_DARKGRAY);
    d3_line(o + 0.5f, o + 0.5f, o + 0.5f, -o - 0.5f, o + 0.5f, o + 0.5f, G_DARKGRAY);
    d3_line(o + 0.5f, o + 0.5f, o + 0.5f, o + 0.5f, -o - 0.5f, o + 0.5f, G_DARKGRAY);
    d3_line(o + 0.5f, o + 0.5f, o + 0.5f, o + 0.5f, o + 0.5f, -o - 0.5f, G_DARKGRAY);
    for (z = 0; z < N; z++)
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                i = at(x, y, z);
                if (!cells[i] || hidden(x, y, z)) continue;
                a = age[i];
                h = a <= 1 ? D3_YELLOW : a <= 3 ? D3_ORANGE : a <= 8 ? D3_RED : D3_MAGENTA;
                d3_paint(cube, h);
                d3_draw(cube, x - o, y - o, z - o, 0, 0, 0, 1);
            }
    g_printf(2, 2, G_WHITE, "GEN %d  %d ALIVE", gen, alive);
    g_printf(2, g_h - 7, G_GRAY, "%d %s %s%s", rule + 1, rlabel[rule], rname[rule], paused ? "  PAUSED" : "");
}

int main(int argc, char **argv)
{
    float yaw = 35, pitch = 25, dist = 24;
    int t, k, last = 0, i;
    srand(millis());
    rules();
    if (argc > 1 && !strcmp(argv[1], "-b")) {
        seed();
        t = millis();
        for (i = 0; i < 20; i++) step();
        printf("life3d: 20 generations of %d cells in %d ms; %d alive\n", NN, millis() - t, alive);
        return 0;
    }
    d3_init(160, 160, 2);
    cube = d3_cube(0.85f, D3_YELLOW);
    d3_light(0.5f, 0.9f, -0.3f);
    d3_ambient(0.35f);
    seed();
    for (;;) {
        k = inkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_LEFT) yaw -= 8;
        if (k == KEY_RIGHT) yaw += 8;
        if (k == KEY_UP && pitch < 80) pitch += 6;
        if (k == KEY_DOWN && pitch > -80) pitch -= 6;
        if ((k == '+' || k == '=') && dist > 12) dist -= 2;
        if (k == '-' && dist < 50) dist += 2;
        if (k == ' ') paused = !paused;
        if (k == 'n' || k == 'N') step();
        if (k == 'r' || k == 'R') seed();
        if (k == 'w' || k == 'W') d3_wire(!d3__wire);
        if (k >= '1' && k <= '4') { rule = k - '1'; seed(); }
        if (!paused && millis() - last > 250) {
            step();
            last = millis();
            if (!alive) seed();
        }
        if (!paused) yaw += 0.7f;
        draw(yaw, pitch, dist);
        g_frame(20);
    }
    cls();
    printf("life3d: %d generations\n", gen);
    return 0;
}

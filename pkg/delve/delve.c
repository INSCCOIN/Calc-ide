// delve - a roguelike. Go down ten levels of a dungeon, find the Heart
// Stone at the bottom and take it from the Warden who keeps it.
// Every level is new each game; when you die, you start again.
//
// Arrows move (walk into a monster to fight it). Space waits a turn.
// > or Enter goes down the stairs. Q drinks a potion, B throws a bomb at
// everything you can see. Esc quits. Things you walk over are picked up.
//
// Drawn with game.h: an 8x8 sprite for every monster and thing, and
// g_show sends only the part of the screen that changed each turn.
#include <game.h>

#define MW 40           // the map
#define MH 30
#define VW 20           // the part on screen, in cells
#define VH 17
#define R 7             // how far you can see
#define WALL 0
#define FLOOR 1
#define STAIRS 2
#define NM 24           // monsters at most
#define NI 32           // things on the floor at most

char map[MH][MW], seen[MH][MW], vis[MH][MW];
int rx[12], ry[12], rw[12], rh[12], nr;

// the hero
int px, py, hp, maxhp, atk, def, lvl, xp, gold, potions, bombs, depth, turns, kills;
char killer[24];

// monsters: kind, place, health, awake
int mk[NM], mx[NM], my[NM], mhp[NM], mwake[NM], nm;
char *mname[9] = {"RAT", "BAT", "SLIME", "GOBLIN", "SKELETON", "ORC", "WRAITH", "TROLL", "WARDEN"};
int mhp0[9] =  {4, 3, 8, 10, 14, 18, 16, 30, 60};
int matk[9] =  {2, 2, 3, 4, 5, 6, 7, 8, 10};
int mdef[9] =  {0, 0, 1, 1, 2, 2, 1, 3, 4};
int mxp[9] =   {1, 1, 2, 4, 6, 9, 12, 18, 50};
int mdeep[9] = {1, 1, 2, 3, 4, 5, 6, 7, 99};

// things: kind, place
#define T_GOLD 0
#define T_POTION 1
#define T_SWORD 2
#define T_ARMOUR 3
#define T_MAP 4
#define T_BOMB 5
#define T_STONE 6
int ik[NI], ix[NI], iy[NI], ni;

char msg[3][48];
Sprite spr[20];
int hit_m = -1, hurt;   // flashes for one frame

// ---- sprites: one string a row, 0-9 A-F are colours, . is see-through ----
char *s_hero[8] = {"..EEE...", "..EBE...", "...E....", ".99999..", "E.999.E.", "..9.9...", "..9.9...", ".66.66.."};
char *s_rat[8] = {"........", "........", "........", "....77..", "C.7777C7", ".C77777.", "..7..7..", "........"};
char *s_bat[8] = {"........", "5......5", "55.55.55", "5555C555", ".555555.", "..5..5..", "........", "........"};
char *s_slime[8] = {"........", "........", "...AA...", "..AAAA..", ".AFAAFA.", ".AAAAAA.", "AAAAAAAA", "........"};
char *s_goblin[8] = {"........", "A.AAA.A.", ".ACAC A.", "..AAA...", ".66666..", "A.666.A.", "..6.6...", ".AA.AA.."};
char *s_skel[8] = {"..FFF...", "..0F0...", "..FFF...", "...F....", ".FFFFF..", "F.FFF.F.", "..F.F...", ".FF.FF.."};
char *s_orc[8] = {"..222...", ".2C2C2..", ".22222..", "..F2F...", "8888888.", "2.888.2.", "..8.8...", ".22.22.."};
char *s_wraith[8] = {"..777...", ".7B7B7..", ".77777..", ".77777..", "7777777.", ".77777..", "7.7.7.7.", "........"};
char *s_troll[8] = {".22222..", "2E2E222.", "2222222.", ".2FFF2..", "22222222", "2.2222.2", ".22..22.", "222..222"};
char *s_warden[8] = {"D.DDD.D.", ".DDDDD..", "DCDDDCD.", ".DDDDD..", "4444444.", "D44444D.", ".44.44..", "DD...DD."};
char *s_gold[8] = {"........", "........", "........", "..EE....", ".E66E.E.", ".EEEE6E.", "EEE6EEE.", "........"};
char *s_potion[8] = {"...77...", "...66...", "..7..7..", ".7CCCC7.", ".7CDCC7.", ".7CCCC7.", "..7777..", "........"};
char *s_sword[8] = {"......F.", ".....F7.", "....F7..", "...F7...", "E.F7....", ".E7.....", ".6E.....", "6..E...."};
char *s_armour[8] = {"........", ".B9..9B.", ".B9999B.", ".B9999B.", "..B99B..", "..B99B..", "..BBBB..", "........"};
char *s_map[8] = {"........", ".FFFFF..", ".F777F6.", ".FFFFF6.", ".F77FF6.", ".FFFFF6.", "..66666.", "........"};
char *s_bomb[8] = {"......E.", ".....6..", "...88...", "..8888..", ".888F88.", ".888888.", "..8888..", "........"};
char *s_stone[8] = {"........", "...D....", "..DDD...", ".DDFDD..", "DDDDDDD.", ".DDDDD..", "..DDD...", "...D...."};
char *s_stairs[8] = {"........", "......77", "......87", "....7788", "....87..", "..7788..", "..87....", "7788...."};

void sprites(void)
{
    spr[0] = g_sprite_make(s_rat, 8);    spr[1] = g_sprite_make(s_bat, 8);
    spr[2] = g_sprite_make(s_slime, 8);  spr[3] = g_sprite_make(s_goblin, 8);
    spr[4] = g_sprite_make(s_skel, 8);   spr[5] = g_sprite_make(s_orc, 8);
    spr[6] = g_sprite_make(s_wraith, 8); spr[7] = g_sprite_make(s_troll, 8);
    spr[8] = g_sprite_make(s_warden, 8);
    spr[10] = g_sprite_make(s_gold, 8);  spr[11] = g_sprite_make(s_potion, 8);
    spr[12] = g_sprite_make(s_sword, 8); spr[13] = g_sprite_make(s_armour, 8);
    spr[14] = g_sprite_make(s_map, 8);   spr[15] = g_sprite_make(s_bomb, 8);
    spr[16] = g_sprite_make(s_stone, 8);
    spr[17] = g_sprite_make(s_hero, 8);  spr[18] = g_sprite_make(s_stairs, 8);
    g_color(64, 42, 38, 48);    // floor in sight
    g_color(65, 128, 96, 64);   // wall in sight
    g_color(66, 84, 62, 42);    //   its mortar
    g_color(67, 44, 44, 56);    // a wall you remember
    g_color(68, 34, 34, 44);    // a floor you remember
    g_color(69, 160, 30, 30);   // the health bar
}

void say(char *s)
{
    strcpy(msg[0], msg[1]);
    strcpy(msg[1], msg[2]);
    strncpy(msg[2], s, 47);
    msg[2][47] = 0;
}

// ---- the level ----

int overlaps(int x, int y, int w, int h)
{
    int i;
    for (i = 0; i < nr; i++)
        if (x - 1 <= rx[i] + rw[i] && rx[i] - 1 <= x + w && y - 1 <= ry[i] + rh[i] && ry[i] - 1 <= y + h) return 1;
    return 0;
}

void dig(int x0, int y0, int x1, int y1)        // an L-shaped corridor
{
    int x, y, xfirst = rand() % 2;
    if (xfirst) {
        for (x = x0; x != x1; x += x1 > x0 ? 1 : -1) map[y0][x] = FLOOR;
        for (y = y0; y != y1; y += y1 > y0 ? 1 : -1) map[y][x1] = FLOOR;
    } else {
        for (y = y0; y != y1; y += y1 > y0 ? 1 : -1) map[y][x0] = FLOOR;
        for (x = x0; x != x1; x += x1 > x0 ? 1 : -1) map[y1][x] = FLOOR;
    }
    map[y1][x1] = FLOOR;
}

int monster_at(int x, int y)
{
    int i;
    for (i = 0; i < nm; i++) if (mhp[i] > 0 && mx[i] == x && my[i] == y) return i;
    return -1;
}

int thing_at(int x, int y)
{
    int i;
    for (i = 0; i < ni; i++) if (ik[i] >= 0 && ix[i] == x && iy[i] == y) return i;
    return -1;
}

void free_spot(int *x, int *y, int far)
{
    int i, t;
    for (t = 0; t < 500; t++) {
        i = 1 + rand() % (nr - 1);
        *x = rx[i] + rand() % rw[i];
        *y = ry[i] + rand() % rh[i];
        if (map[*y][*x] != FLOOR || monster_at(*x, *y) >= 0 || thing_at(*x, *y) >= 0) continue;
        if (far && abs(*x - px) + abs(*y - py) < 6) continue;
        return;
    }
}

void add_monster(int k, int x, int y)
{
    if (nm >= NM) return;
    mk[nm] = k; mx[nm] = x; my[nm] = y; mhp[nm] = mhp0[k] + depth / 2; mwake[nm] = 0;
    nm++;
}

void add_thing(int k)
{
    int x, y;
    if (ni >= NI) return;
    free_spot(&x, &y, 0);
    ik[ni] = k; ix[ni] = x; iy[ni] = y;
    ni++;
}

void make_level(void)
{
    int i, t, x, y, w, h, k, n;
    memset(map, WALL, sizeof map);
    memset(seen, 0, sizeof seen);
    nr = 0; nm = 0; ni = 0;
    for (t = 0; t < 300 && nr < 10; t++) {
        w = 4 + rand() % 7; h = 3 + rand() % 4;
        x = 1 + rand() % (MW - w - 2); y = 1 + rand() % (MH - h - 2);
        if (overlaps(x, y, w, h)) continue;
        rx[nr] = x; ry[nr] = y; rw[nr] = w; rh[nr] = h; nr++;
        for (k = y; k < y + h; k++) memset(map[k] + x, FLOOR, w);
    }
    for (i = 0; i + 1 < nr; i++) dig(rx[i] + rw[i] / 2, ry[i] + rh[i] / 2, rx[i + 1] + rw[i + 1] / 2, ry[i + 1] + rh[i + 1] / 2);
    for (i = 0; i < 2; i++) { t = rand() % nr; k = rand() % nr; dig(rx[t] + rw[t] / 2, ry[t] + rh[t] / 2, rx[k] + rw[k] / 2, ry[k] + rh[k] / 2); }
    px = rx[0] + rw[0] / 2;
    py = ry[0] + rh[0] / 2;
    x = rx[nr - 1] + rw[nr - 1] / 2;
    y = ry[nr - 1] + rh[nr - 1] / 2;
    if (depth < 10) map[y][x] = STAIRS;
    else {                              // the bottom: the Warden and the stone
        add_monster(8, x, y);
        ik[0] = T_STONE; ix[0] = x; iy[0] = y; ni = 1;
    }
    n = 3 + depth * 2;
    if (n > 20) n = 20;
    for (i = 0; i < n; i++) {
        do k = rand() % 8; while (mdeep[k] > depth || (depth > 4 && k < 2 && rand() % 2));
        free_spot(&x, &y, 1);
        add_monster(k, x, y);
    }
    for (i = 0; i < 2 + rand() % 3; i++) add_thing(T_GOLD);
    for (i = 0; i < 1 + rand() % 2; i++) add_thing(T_POTION);
    if (rand() % 3 == 0) add_thing(T_SWORD);
    if (rand() % 3 == 0) add_thing(T_ARMOUR);
    if (rand() % 4 == 0) add_thing(T_MAP);
    if (rand() % 3 == 0) add_thing(T_BOMB);
}

// ---- what you can see ----

int clear_line(int x0, int y0, int x1, int y1)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, e2;
    while (1) {
        if (x0 == x1 && y0 == y1) return 1;
        if (map[y0][x0] == WALL && (x0 != px || y0 != py)) return 0;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

void look(void)
{
    int x, y;
    memset(vis, 0, sizeof vis);
    for (y = py - R; y <= py + R; y++)
        for (x = px - R; x <= px + R; x++) {
            if (x < 0 || y < 0 || x >= MW || y >= MH) continue;
            if ((x - px) * (x - px) + (y - py) * (y - py) > R * R + 1) continue;
            if (map[y][x] != WALL && clear_line(px, py, x, y)) { vis[y][x] = 1; seen[y][x] = 1; }
        }
    // a wall is in sight when a floor next to it is (no gaps along room edges)
    for (y = py - R - 1; y <= py + R + 1; y++)
        for (x = px - R - 1; x <= px + R + 1; x++) {
            if (x < 0 || y < 0 || x >= MW || y >= MH || map[y][x] != WALL) continue;
            if ((y > 0 && vis[y - 1][x] == 1) || (y < MH - 1 && vis[y + 1][x] == 1) || (x > 0 && vis[y][x - 1] == 1) || (x < MW - 1 && vis[y][x + 1] == 1)
                || (y > 0 && x > 0 && vis[y - 1][x - 1] == 1) || (y > 0 && x < MW - 1 && vis[y - 1][x + 1] == 1)
                || (y < MH - 1 && x > 0 && vis[y + 1][x - 1] == 1) || (y < MH - 1 && x < MW - 1 && vis[y + 1][x + 1] == 1)) {
                vis[y][x] = 2; seen[y][x] = 1;
            }
        }
}

// ---- drawing ----

void draw(void)
{
    int cx, cy, x, y, sx, sy, i, w;
    char s[48];
    cx = px - VW / 2; if (cx < 0) cx = 0; if (cx > MW - VW) cx = MW - VW;
    cy = py - VH / 2; if (cy < 0) cy = 0; if (cy > MH - VH) cy = MH - VH;
    g_clear(G_BLACK);
    for (y = 0; y < VH; y++)
        for (x = 0; x < VW; x++) {
            int m = map[cy + y][cx + x];
            sx = x * 8; sy = y * 8;
            if (!seen[cy + y][cx + x]) continue;
            if (vis[cy + y][cx + x]) {
                if (m == WALL) {
                    g_rect(sx, sy, 8, 8, 65);
                    g_rect(sx, sy + 3, 8, 1, 66); g_rect(sx, sy + 7, 8, 1, 66);
                    g_rect(sx + 3, sy, 1, 3, 66); g_rect(sx + 6, sy + 4, 1, 3, 66);
                } else {
                    g_rect(sx, sy, 8, 8, 64);
                    if (m == STAIRS) g_sprite(&spr[18], sx, sy, 0);
                }
            } else {
                if (m == WALL) g_rect(sx, sy, 8, 8, 67);
                else if (m == STAIRS) g_sprite(&spr[18], sx, sy, 0);
                else g_pset(sx + 4, sy + 4, 68);
            }
        }
    for (i = 0; i < ni; i++)
        if (ik[i] >= 0 && vis[iy[i]][ix[i]] && ix[i] >= cx && ix[i] < cx + VW && iy[i] >= cy && iy[i] < cy + VH)
            g_sprite(&spr[10 + ik[i]], (ix[i] - cx) * 8, (iy[i] - cy) * 8, 0);
    for (i = 0; i < nm; i++)
        if (mhp[i] > 0 && vis[my[i]][mx[i]] && mx[i] >= cx && mx[i] < cx + VW && my[i] >= cy && my[i] < cy + VH) {
            g_sprite(&spr[mk[i]], (mx[i] - cx) * 8, (my[i] - cy) * 8, mx[i] > px ? G_FLIPX : 0);
            if (i == hit_m) g_box((mx[i] - cx) * 8, (my[i] - cy) * 8, 8, 8, G_LRED);
        }
    g_sprite(&spr[17], (px - cx) * 8, (py - cy) * 8, 0);
    if (hurt) g_box((px - cx) * 8, (py - cy) * 8, 8, 8, G_LRED);
    // the status lines
    y = VH * 8 + 1;
    g_rect(0, y - 1, g_w, 1, G_DARKGRAY);
    w = 40 * hp / maxhp; if (w < 0) w = 0;
    g_rect(1, y + 1, 40, 5, G_DARKGRAY);
    g_rect(1, y + 1, w, 5, 69);
    sprintf(s, "%d/%d", hp, maxhp);
    g_text(44, y + 1, s, G_WHITE);
    sprintf(s, "D%d L%d $%d", depth, lvl, gold);
    g_text(76, y + 1, s, G_YELLOW);
    sprintf(s, "%dP %dB", potions, bombs);
    g_text(g_w - strlen(s) * 4 - 1, y + 1, s, G_LCYAN);
    g_text(1, y + 8, msg[1], G_GRAY);
    g_text(1, y + 15, msg[2], G_WHITE);
}

// ---- fighting ----

int roll(int a, int d) { int n = a + rand() % 3 - 1 - d; return n < 1 ? 1 : n; }

void gain(int n)
{
    char s[48];
    xp += n;
    while (xp >= lvl * 10) {
        xp -= lvl * 10;
        lvl++;
        maxhp += 5; hp += 5; atk++;
        sprintf(s, "YOU FEEL STRONGER: LEVEL %d", lvl);
        say(s);
        g_sfx(400, 1600, 300);
    }
}

void hit_monster(int i)
{
    char s[48];
    int d = roll(atk, mdef[mk[i]]);
    mhp[i] -= d;
    mwake[i] = 1;
    hit_m = i;
    if (mhp[i] <= 0) {
        sprintf(s, "YOU KILL THE %s", mname[mk[i]]);
        kills++;
        gain(mxp[mk[i]]);
        g_sfx(300, 80, 120);
        if (rand() % 4 == 0 && ni < NI) { ik[ni] = T_GOLD; ix[ni] = mx[i]; iy[ni] = my[i]; ni++; }
    } else {
        sprintf(s, "YOU HIT THE %s (%d)", mname[mk[i]], d);
        g_sfx(500, 200, 60);
    }
    say(s);
}

void monster_hits(int i)
{
    char s[48];
    int d = roll(matk[mk[i]], def);
    hp -= d;
    hurt = 1;
    sprintf(s, "THE %s HITS YOU (%d)", mname[mk[i]], d);
    say(s);
    g_sfx(200, 90, 80);
    if (hp <= 0) strcpy(killer, mname[mk[i]]);
}

int can_step(int x, int y)
{
    return x >= 0 && y >= 0 && x < MW && y < MH && map[y][x] != WALL && monster_at(x, y) < 0 && (x != px || y != py);
}

void monsters(void)
{
    int i, dx, dy, d;
    for (i = 0; i < nm && hp > 0; i++) {
        if (mhp[i] <= 0) continue;
        if (vis[my[i]][mx[i]]) mwake[i] = 1;
        if (!mwake[i]) continue;
        if (mk[i] == 7 && mhp[i] < mhp0[7] + depth / 2 && turns % 2) mhp[i]++;  // trolls heal
        if (mk[i] == 2 && turns % 2) continue;                              // slimes are slow
        dx = px - mx[i]; dy = py - my[i];
        if (abs(dx) + abs(dy) == 1) { monster_hits(i); continue; }
        if (mk[i] == 1 && rand() % 2) {                                    // bats flutter
            d = rand() % 4;
            dx = d == 0 ? 1 : d == 1 ? -1 : 0; dy = d == 2 ? 1 : d == 3 ? -1 : 0;
            if (can_step(mx[i] + dx, my[i] + dy)) { mx[i] += dx; my[i] += dy; }
            continue;
        }
        dx = dx > 0 ? 1 : dx < 0 ? -1 : 0;
        dy = dy > 0 ? 1 : dy < 0 ? -1 : 0;
        if (abs(px - mx[i]) >= abs(py - my[i])) {
            if (dx && can_step(mx[i] + dx, my[i])) mx[i] += dx;
            else if (dy && can_step(mx[i], my[i] + dy)) my[i] += dy;
        } else {
            if (dy && can_step(mx[i], my[i] + dy)) my[i] += dy;
            else if (dx && can_step(mx[i] + dx, my[i])) mx[i] += dx;
        }
    }
}

// ---- things ----

int pick_up(void)       // 1 if it was the Heart Stone
{
    char s[48];
    int i = thing_at(px, py), n, x, y;
    if (i < 0) return 0;
    n = ik[i];
    ik[i] = -1;
    if (n == T_GOLD) { x = 5 + rand() % (10 * depth); gold += x; sprintf(s, "%d GOLD", x); say(s); g_sfx_coin(); }
    else if (n == T_POTION) { potions++; say("A POTION (Q TO DRINK)"); g_sfx_coin(); }
    else if (n == T_SWORD) { atk += 2; say("A BETTER SWORD: +2 ATTACK"); g_sfx(600, 1400, 200); }
    else if (n == T_ARMOUR) { def++; say("ARMOUR: +1 DEFENCE"); g_sfx(600, 1400, 200); }
    else if (n == T_BOMB) { bombs++; say("A BOMB (B TO THROW)"); g_sfx_coin(); }
    else if (n == T_MAP) {
        for (y = 0; y < MH; y++) for (x = 0; x < MW; x++) if (map[y][x] != WALL) seen[y][x] = 1;
        say("A MAP OF THIS LEVEL");
        g_sfx(800, 1600, 200);
    } else if (n == T_STONE) return 1;
    return 0;
}

void bomb(void)
{
    int i, n = 0;
    char s[48];
    if (!bombs) { say("YOU HAVE NO BOMBS"); return; }
    bombs--;
    g_sfx_boom();
    for (i = 0; i < nm; i++)
        if (mhp[i] > 0 && vis[my[i]][mx[i]]) {
            mhp[i] -= 6 + rand() % 5;
            mwake[i] = 1;
            if (mhp[i] <= 0) { n++; kills++; gain(mxp[mk[i]]); }
        }
    sprintf(s, "BOOM! %d KILLED", n);
    say(s);
    g_rect(0, 0, VW * 8, VH * 8, G_YELLOW);       // a flash
    g_frame(30);
}

// ---- the game ----

int ending(int won)
{
    int bd = 0, bg = 0, k, y = 40;
    char s[48];
    pf_read("delve/best", &bd, 4);
    pf_read("delve/gold", &bg, 4);
    if (depth > bd || (depth == bd && gold > bg)) { pf_write("delve/best", &depth, 4); pf_write("delve/gold", &gold, 4); }
    draw();
    g_rect(10, y, g_w - 20, 64, G_BLACK);
    g_box(10, y, g_w - 20, 64, won ? G_YELLOW : G_LRED);
    if (won) g_text(20, y + 6, "THE HEART STONE IS YOURS!", G_YELLOW);
    else { sprintf(s, "KILLED BY A %s", killer); g_text(20, y + 6, s, G_LRED); }
    sprintf(s, "DEPTH %d  LEVEL %d  GOLD %d", depth, lvl, gold); g_text(20, y + 16, s, G_WHITE);
    sprintf(s, "%d KILLS IN %d TURNS", kills, turns); g_text(20, y + 24, s, G_WHITE);
    sprintf(s, "BEST: DEPTH %d WITH %d GOLD", depth > bd ? depth : bd, depth > bd || (depth == bd && gold > bg) ? gold : bg);
    g_text(20, y + 36, s, G_GRAY);
    g_text(20, y + 50, "AGAIN? Y/N", G_LCYAN);
    g_sfx(won ? 400 : 300, won ? 1600 : 60, 600);
    do { k = inkey(); g_frame(30); } while (k != 'y' && k != 'Y' && k != 'n' && k != 'N' && k != KEY_ESC);
    return k == 'y' || k == 'Y';
}

int play(void)
{
    int k, nx, ny, i, acted;
    char s[48];
    hp = maxhp = 20; atk = 3; def = 0; lvl = 1; xp = 0; gold = 0; potions = 1; bombs = 0; depth = 1; turns = 0; kills = 0;
    memset(msg, 0, sizeof msg);
    make_level();
    say("FIND THE STAIRS DOWN (>)");
    look();
    while (1) {
        draw();
        g_frame(30);
        hit_m = -1; hurt = 0;
        k = inkey();
        if (k <= 0) continue;
        if (k == KEY_ESC) return 0;
        nx = px; ny = py; acted = 0;
        if (k == KEY_LEFT || k == 'h') nx--;
        else if (k == KEY_RIGHT || k == 'l') nx++;
        else if (k == KEY_UP || k == 'k') ny--;
        else if (k == KEY_DOWN || k == 'j') ny++;
        else if (k == ' ' || k == '.') acted = 1;
        else if (k == 'q' || k == 'Q') {
            if (!potions) { say("YOU HAVE NO POTIONS"); continue; }
            potions--;
            i = 10 + rand() % 6;
            hp = hp + i > maxhp ? maxhp : hp + i;
            say("YOU FEEL BETTER");
            g_sfx(500, 900, 200);
            acted = 1;
        } else if (k == 'b' || k == 'B') { bomb(); acted = 1; }
        else if (k == '>' || k == KEY_ENTER) {
            if (map[py][px] != STAIRS) { say("THERE ARE NO STAIRS HERE"); continue; }
            depth++;
            make_level();
            sprintf(s, depth == 10 ? "DEPTH 10: THE WARDEN WAITS" : "DOWN TO DEPTH %d", depth);
            say(s);
            g_sfx(800, 200, 300);
            look();
            continue;
        } else continue;
        if (nx != px || ny != py) {
            i = monster_at(nx, ny);
            if (i >= 0) { hit_monster(i); acted = 1; }
            else if (map[ny][nx] != WALL) {
                px = nx; py = ny; acted = 1;
                if (pick_up()) { look(); return ending(1) ? 1 : 0; }
                if (map[py][px] == STAIRS) say("STAIRS DOWN: PRESS > OR ENTER");
            }
        }
        if (!acted) continue;
        turns++;
        look();
        monsters();
        if (hp <= 0) { hp = 0; return ending(0) ? 1 : 0; }
    }
}

int main(void)
{
    srand(millis());
    g_init(160, 160, 2);
    sprites();
    while (play()) ;
    cls();
    cursor(1);
    return 0;
}

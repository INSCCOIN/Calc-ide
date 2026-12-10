// gfx3d - a 3D tour: lit shapes on a floor, a camera you can move.
//   Left/Right  turn around the scene     Up/Down  higher, lower
//   + / -       closer, further           W        wireframe on/off
//   S           smooth shading on/off     Space    next scene
//   Esc         quit
// demo3d -s 120 (a smaller, faster picture), -b (benchmark: 100 frames),
// -f (flat shading to start with)
#include <gfx3d.h>

Mesh *floor_, *cube, *ball, *ring, *pyr, *cyl, *cone;

void scene_shapes(int t)
{
    int sm = d3__smooth;
    d3_smooth(0);                                   // flat sides stay flat
    d3_draw(floor_, 0, -1, 0, 0, 0, 0, 1);
    d3_draw(cube, -1.6f, 0, 0, t * 2, t * 3, 0, 1);
    d3_draw(pyr, 1.6f, -0.2f, 0, 0, t * -2, 0, 1);
    d3_smooth(sm);
    d3_draw(ball, 0, 0.1f, 0, 0, t, 0, 1);
    d3_draw(cyl, -0.9f, -0.4f, 1.6f, 0, t, 0, 1);
    d3_draw(cone, 0.9f, -0.4f, 1.6f, 0, 0, 0, 1);
}

void scene_torus(int t)
{
    int sm = d3__smooth;
    d3_smooth(0);
    d3_draw(floor_, 0, -1.4f, 0, 0, 0, 0, 1);
    d3_smooth(sm);
    d3_draw(ring, 0, 0, 0, t * 2, t, t * 0.5f, 1.2f);
    d3_draw(ball, 0, 0, 0, 0, 0, 0, 0.6f);
}

void scene_orbit(int t)
{
    int i;
    float a;
    d3_draw(ball, 0, 0, 0, 0, t, 0, 1.2f);          // the sun
    for (i = 0; i < 3; i++) {
        a = (t * (1.5f + i * 0.7f) + i * 120) * 3.14159f / 180.0f;
        int sm = d3__smooth;
        d3_smooth(0);
        d3_draw(cube, cosf(a) * (1.6f + i * 0.7f), 0, sinf(a) * (1.6f + i * 0.7f), t * 3, t * 2, 0, 0.35f);
        d3_smooth(sm);
    }
    for (i = 0; i < 40; i++)                        // stars
        d3_point((i * 37 % 19) - 9.0f, (i * 53 % 11) - 3.0f, (i * 71 % 17) - 8.0f, G_WHITE, 1);
}

int main(int argc, char **argv)
{
    int t = 0, scene = 0, size = 160, bench = 0, i, frames = 0, t0, fps = 0, start = millis(), flat = 0;
    float yaw = 30, height = 1.4f, dist = 5;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) size = atoi(argv[++i]);
        if (!strcmp(argv[i], "-b")) bench = 1;
        if (!strcmp(argv[i], "-f")) flat = 1;
    }
    if (size < 64) size = 64;
    if (size > 320) size = 320;
    d3_init(size, size, size > 160 ? 1 : 320 / size);
    g_ramp(16, 64, 10, 10, 50, 80, 120, 200);       // the sky
    floor_ = d3_plane(8, 8, D3_WHITE, D3_BLUE);
    cube = d3_cube(1, D3_RED);
    ball = d3_sphere(0.7f, 10, 14, D3_YELLOW);
    ring = d3_torus(1.2f, 0.35f, 16, 8, D3_CYAN);
    pyr = d3_pyramid(1.1f, D3_GREEN);
    cyl = d3_cylinder(0.4f, 1.2f, 12, D3_MAGENTA);
    cone = d3_cone(0.5f, 1.2f, 12, D3_ORANGE);
    d3_smooth(!flat);
    t0 = millis();
    for (;;) {
        float a = yaw * 3.14159f / 180.0f;
        if (g_pressed(KEY_ESC) || g_pressed('q')) break;
        if (g_key(KEY_LEFT)) yaw -= 3;
        if (g_key(KEY_RIGHT)) yaw += 3;
        if (g_key(KEY_UP) && height < 6) height += 0.1f;
        if (g_key(KEY_DOWN) && height > -0.5f) height -= 0.1f;
        if ((g_key('+') || g_key('=')) && dist > 2) dist -= 0.1f;
        if (g_key('-') && dist < 12) dist += 0.1f;
        if (g_pressed('w') || g_pressed('W')) d3_wire(!d3__wire);
        if (g_pressed('s') || g_pressed('S')) d3_smooth(!d3__smooth);
        if (g_pressed(' ')) scene = (scene + 1) % 3;
        d3_look_at(sinf(a) * dist, height, -cosf(a) * dist, 0, 0, 0);
        if (scene == 2) d3_clear(G_BLACK);
        else d3_sky(16, 64);
        if (scene == 0) scene_shapes(t);
        if (scene == 1) scene_torus(t);
        if (scene == 2) scene_orbit(t);
        g_printf(2, 2, G_WHITE, "%d FPS %d TRIS", fps, d3_tris);
        if (bench) d3_show(); else g_frame(30);
        t++;
        frames++;
        if (millis() - t0 >= 1000) { fps = frames * 1000 / (millis() - t0); frames = 0; t0 = millis(); }
        if (bench && t >= 100) break;
    }
    cls();
    if (bench) printf("gfx3d: 100 frames at %dx%d in %d ms: %d fps\n", size, size, millis() - start, 100000 / (millis() - start + 1));
    return 0;
}

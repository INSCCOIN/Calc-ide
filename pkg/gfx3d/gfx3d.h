// gfx3d.h - filled, lit 3D with a depth buffer.          #include <gfx3d.h>
// Installed to /include by the gfx3d package (pkg install gfx3d; it brings
// gfx and game).
//
// The screen
//   d3_init(160, 160, 2)     a 160x160 picture shown 2x: 25 KB of colour and
//                            50 KB of depth. 120x120 x2 (42 KB) suits a Pico;
//                            320x320 x1 needs 300 KB (a Pico 2 with Wi-Fi off)
//   d3_clear(c)              clear colour and depth; d3_sky(top, n) a gradient
//   d3_show()                put the picture on the screen (or g_frame(fps))
// Space: x right, y up, z away from you. Angles in degrees.
//   d3_camera(x, y, z, yaw, pitch)        where the eye is and where it looks
//   d3_look_at(ex, ey, ez, tx, ty, tz)    or: from here, at that point
//   d3_fov(60)                            field of view
//   d3_light(dx, dy, dz)  d3_ambient(0.25) the light's direction (towards it)
// Shapes (a Mesh: vertices, triangles and a colour per triangle)
//   Mesh *m = d3_cube(1, D3_RED);         d3_box(w, h, d, hue)
//   d3_sphere(r, rings, segs, hue)        d3_cylinder(r, h, segs, hue)
//   d3_cone(r, h, segs, hue)              d3_pyramid(size, hue)
//   d3_torus(R, r, rings, segs, hue)      d3_plane(size, cells, hue1, hue2)
//   d3_load_obj("/ship.obj", hue)         Wavefront .obj (v and f lines)
//   d3_mesh(nv, nf) then fill m->v, m->f, m->hue yourself      d3_free(m)
//   d3_paint(m, hue)                      recolour all of it
// Drawing
//   d3_draw(m, x, y, z, rx, ry, rz, scale)  place, turn and draw a mesh
//   d3_line(x0, y0, z0, x1, y1, z1, c)      a depth-tested line
//   d3_point(x, y, z, c, size)              a dot (stars, particles)
//   d3_project(x, y, z, &sx, &sy)           where a point lands (1 if seen)
//   d3_wire(1)                              wireframe instead of filled
//   d3_smooth(1)                            smooth (Gouraud) shading: light
//                                           worked out at each corner and blended
//                                           across; d3_smooth(0) flat faces again.
//                                           It uses the mesh's corner normals
//                                           (made once; d3_normals(m) after you
//                                           move its vertices)
//   d3_tris                                 triangles drawn since d3_clear
// Colours: 8 hues of 16 shades (palette 128-255), D3_RED, D3_GREEN,
// D3_BLUE, D3_YELLOW, D3_CYAN, D3_MAGENTA, D3_WHITE, D3_ORANGE; change one
// with d3_hue(n, r, g, b). Palette 0-127 is still game.h's / gfx.h's.
#ifndef GFX3D_H
#define GFX3D_H
#include <gfx.h>

#define D3_RED 0
#define D3_GREEN 1
#define D3_BLUE 2
#define D3_YELLOW 3
#define D3_CYAN 4
#define D3_MAGENTA 5
#define D3_WHITE 6
#define D3_ORANGE 7
#define D3_NEAR 0.1f

typedef struct {
    int nv, nf;
    float *v;               // x y z for each vertex
    int *f;                 // a b c (vertex numbers) for each triangle
    unsigned char *hue;     // a hue for each triangle
    float *vn;              // a normal for each vertex (d3_smooth), made when needed
} Mesh;

unsigned short *d3_z;       // depth: bigger is nearer, 0 = nothing
int d3_tris, d3__wire, d3__smooth;
float d3__cam[3], d3__view[9], d3__focal = 138.0f, d3__fov = 60.0f;
float d3__light[3] = {0.4f, 0.8f, -0.45f}, d3__amb = 0.25f;
float *d3__tv;              // vertices in camera space
int d3__tvcap;

void d3_hue(int n, int r, int g, int b)
{
    int l;
    for (l = 0; l < 16; l++) {
        float k = 0.12f + 0.88f * l / 15.0f;
        g_color(128 + (n & 7) * 16 + l, (int)(r * k), (int)(g * k), (int)(b * k));
    }
}

static void d3__norm(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

void d3_fov(float deg)
{
    if (deg < 10) deg = 10;
    if (deg > 150) deg = 150;
    d3__fov = deg;
    d3__focal = (g_w / 2) / tanf(deg * 3.14159265f / 360.0f);
}

void d3_camera(float x, float y, float z, float yaw, float pitch)
{
    float a = yaw * 3.14159265f / 180.0f, p = pitch * 3.14159265f / 180.0f;
    float cy = cosf(a), sy = sinf(a), cp = cosf(p), sp = sinf(p);
    d3__cam[0] = x; d3__cam[1] = y; d3__cam[2] = z;
    // yaw, then pitch: the forward direction ends on +z
    d3__view[0] = cy;       d3__view[1] = 0;   d3__view[2] = -sy;
    d3__view[3] = -sy * sp; d3__view[4] = cp;  d3__view[5] = -cy * sp;
    d3__view[6] = sy * cp;  d3__view[7] = sp;  d3__view[8] = cy * cp;
}

void d3_look_at(float ex, float ey, float ez, float tx, float ty, float tz)
{
    float dx = tx - ex, dy = ty - ey, dz = tz - ez;
    float yaw = atan2f(dx, dz) * 180.0f / 3.14159265f;
    float pitch = atan2f(dy, sqrtf(dx * dx + dz * dz)) * 180.0f / 3.14159265f;
    d3_camera(ex, ey, ez, yaw, pitch);
}

void d3_light(float dx, float dy, float dz)
{
    d3__light[0] = dx; d3__light[1] = dy; d3__light[2] = dz;
    d3__norm(d3__light);
}

void d3_ambient(float a) { d3__amb = a < 0 ? 0 : a > 1 ? 1 : a; }
void d3_wire(int on) { d3__wire = on; }
void d3_smooth(int on) { d3__smooth = on; }
void d3_normals(Mesh *m);

int d3_init(int w, int h, int scale)
{
    g_init(w, h, scale);
    if (d3_z) free(d3_z);
    d3_z = malloc(g_w * g_h * 2);
    if (!d3_z) { printf("gfx3d: not enough memory for a %dx%d depth buffer\n", g_w, g_h); exit(1); }
    d3_hue(D3_RED, 255, 60, 50);
    d3_hue(D3_GREEN, 70, 230, 80);
    d3_hue(D3_BLUE, 70, 110, 255);
    d3_hue(D3_YELLOW, 255, 230, 60);
    d3_hue(D3_CYAN, 60, 230, 240);
    d3_hue(D3_MAGENTA, 230, 80, 230);
    d3_hue(D3_WHITE, 240, 240, 240);
    d3_hue(D3_ORANGE, 255, 140, 30);
    d3_fov(60);
    d3_camera(0, 0, -5, 0, 0);
    d3_light(0.4f, 0.8f, -0.45f);
    memset(d3_z, 0, g_w * g_h * 2);
    return 1;
}

void d3_clear(int c)
{
    g_clear(c);
    memset(d3_z, 0, g_w * g_h * 2);
    d3_tris = 0;
}

// a sky: palette colours top..top+n-1 from the top of the screen down
void d3_sky(int top, int n)
{
    g_gradient(0, 0, g_w, g_h, top, n, 1);
    memset(d3_z, 0, g_w * g_h * 2);
    d3_tris = 0;
}

void d3_show(void) { g_show(); }

// world -> camera
static void d3__to_cam(float x, float y, float z, float *o)
{
    float *m = d3__view;
    x -= d3__cam[0]; y -= d3__cam[1]; z -= d3__cam[2];
    o[0] = m[0] * x + m[1] * y + m[2] * z;
    o[1] = m[3] * x + m[4] * y + m[5] * z;
    o[2] = m[6] * x + m[7] * y + m[8] * z;
}

int d3_project(float x, float y, float z, int *sx, int *sy)
{
    float c[3];
    d3__to_cam(x, y, z, c);
    if (c[2] < D3_NEAR) return 0;
    *sx = (int)(g_w / 2 + c[0] / c[2] * d3__focal);
    *sy = (int)(g_h / 2 - c[1] / c[2] * d3__focal);
    return *sx >= 0 && *sy >= 0 && *sx < g_w && *sy < g_h;
}

// ---- the rasteriser: one triangle, screen x, y and depth (1/z) ----
// a screen triangle: x, y, depth and shade (0-15) for each corner, into the
// colour and depth buffers. The firmware (1.2) does the pixels.
int d3__fv[12];
static void d3__fill(float *p0, float *p1, float *p2, int c)
{
    float *p[3];
    int i, r;
    p[0] = p0; p[1] = p1; p[2] = p2;
    for (i = 0; i < 3; i++) {
        d3__fv[i * 3] = (int)(p[i][0] * 16.0f) + 8;
        d3__fv[i * 3 + 1] = (int)(p[i][1] * 16.0f) + 8;
        d3__fv[i * 3 + 2] = (int)p[i][2];
        d3__fv[9 + i] = (int)(p[i][3] * 256.0f);
    }
    r = fill_tri8(g_buf, d3_z, g__d(), d3__fv, c, d3__smooth);
    if (r >= 0) g__mark(r >> 16, r & 65535);
}

static float d3__depth(float z) { float d = 65000.0f * D3_NEAR / z; return d > 65000.0f ? 65000.0f : d < 1 ? 1 : d; }

// a camera-space triangle: clip at the near plane, project, fill
static void d3__tri_cam(float *a, float *b, float *c, int col)
{
    float p[4][4], *in[3], q[4][4];
    int n = 0, i, j;
    in[0] = a; in[1] = b; in[2] = c;
    for (i = 0; i < 3; i++) {           // Sutherland-Hodgman against z = near
        float *s = in[i], *e = in[(i + 1) % 3];
        int sin_ = s[2] >= D3_NEAR, ein = e[2] >= D3_NEAR;
        if (sin_) { for (j = 0; j < 4; j++) p[n][j] = s[j]; n++; }
        if (sin_ != ein) {
            float t = (D3_NEAR - s[2]) / (e[2] - s[2]);
            for (j = 0; j < 4; j++) p[n][j] = s[j] + (e[j] - s[j]) * t;
            p[n][2] = D3_NEAR;
            n++;
        }
    }
    if (n < 3) return;
    for (i = 0; i < n; i++) {
        q[i][0] = g_w / 2 + p[i][0] / p[i][2] * d3__focal;
        q[i][1] = g_h / 2 - p[i][1] / p[i][2] * d3__focal;
        q[i][2] = d3__depth(p[i][2]);
        q[i][3] = p[i][3];
    }
    if (d3__wire) {
        for (i = 0; i < n; i++) g_cline((int)q[i][0], (int)q[i][1], (int)q[(i + 1) % n][0], (int)q[(i + 1) % n][1], col);
    } else {
        d3__fill(q[0], q[1], q[2], col);
        if (n == 4) d3__fill(q[0], q[2], q[3], col);
    }
    d3_tris++;
}

void d3_draw(Mesh *m, float x, float y, float z, float rx, float ry, float rz, float s)
{
    float k = 3.14159265f / 180.0f, cx = cosf(rx * k), sx = sinf(rx * k), cy = cosf(ry * k), sy = sinf(ry * k);
    float cz = cosf(rz * k), sz = sinf(rz * k), r[9], lc[3], *tv;
    int i;
    if (!m || !m->nv) return;
    if (d3__smooth && !m->vn) d3_normals(m);
    if (m->nv * 4 > d3__tvcap) {
        free(d3__tv);
        d3__tvcap = m->nv * 4;
        d3__tv = malloc(d3__tvcap * sizeof(float));
        if (!d3__tv) { d3__tvcap = 0; return; }
    }
    // turn about z, then x, then y: r = Ry Rx Rz
    r[0] = cy * cz + sy * sx * sz; r[1] = -cy * sz + sy * sx * cz; r[2] = sy * cx;
    r[3] = cx * sz;                r[4] = cx * cz;                 r[5] = -sx;
    r[6] = -sy * cz + cy * sx * sz; r[7] = sy * sz + cy * sx * cz; r[8] = cy * cx;
    tv = d3__tv;
    for (i = 0; i < m->nv; i++) {
        float *v = m->v + i * 3, wx, wy, wz;
        wx = (r[0] * v[0] + r[1] * v[1] + r[2] * v[2]) * s + x;
        wy = (r[3] * v[0] + r[4] * v[1] + r[5] * v[2]) * s + y;
        wz = (r[6] * v[0] + r[7] * v[1] + r[8] * v[2]) * s + z;
        d3__to_cam(wx, wy, wz, tv + i * 4);
        tv[i * 4 + 3] = 0;
        if (d3__smooth && m->vn) {      // light at this corner, 0-15
            float *q = m->vn + i * 3, l;
            l = (r[0] * q[0] + r[1] * q[1] + r[2] * q[2]) * d3__light[0]
              + (r[3] * q[0] + r[4] * q[1] + r[5] * q[2]) * d3__light[1]
              + (r[6] * q[0] + r[7] * q[1] + r[8] * q[2]) * d3__light[2];
            if (l < 0) l = 0;
            tv[i * 4 + 3] = (d3__amb + (1 - d3__amb) * l) * 15.0f;
        }
    }
    // the light, turned like the camera
    lc[0] = d3__view[0] * d3__light[0] + d3__view[1] * d3__light[1] + d3__view[2] * d3__light[2];
    lc[1] = d3__view[3] * d3__light[0] + d3__view[4] * d3__light[1] + d3__view[5] * d3__light[2];
    lc[2] = d3__view[6] * d3__light[0] + d3__view[7] * d3__light[1] + d3__view[8] * d3__light[2];
    for (i = 0; i < m->nf; i++) {
        int *f = m->f + i * 3;
        float *a = tv + f[0] * 4, *b = tv + f[1] * 4, *c = tv + f[2] * 4;
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
        float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        float n[3], l;
        int shade;
        if (a[2] < D3_NEAR && b[2] < D3_NEAR && c[2] < D3_NEAR) continue;
        n[0] = uy * vz - uz * vy;
        n[1] = uz * vx - ux * vz;
        n[2] = ux * vy - uy * vx;
        if (n[0] * a[0] + n[1] * a[1] + n[2] * a[2] >= 0) continue;    // facing away
        if (d3__smooth && m->vn) { d3__tri_cam(a, b, c, 128 + (m->hue[i] & 7) * 16); continue; }
        d3__norm(n);
        l = n[0] * lc[0] + n[1] * lc[1] + n[2] * lc[2];
        if (l < 0) l = 0;
        l = d3__amb + (1 - d3__amb) * l;
        shade = (int)(l * 15.0f + 0.5f);
        if (shade > 15) shade = 15;
        d3__tri_cam(a, b, c, 128 + (m->hue[i] & 7) * 16 + shade);
    }
}

void d3_line(float x0, float y0, float z0, float x1, float y1, float z1, int col)
{
    float a[3], b[3], t;
    int i, n, sx0, sy0, sx1, sy1;
    float da, db;
    d3__to_cam(x0, y0, z0, a);
    d3__to_cam(x1, y1, z1, b);
    if (a[2] < D3_NEAR && b[2] < D3_NEAR) return;
    if (a[2] < D3_NEAR) { t = (D3_NEAR - a[2]) / (b[2] - a[2]); for (i = 0; i < 3; i++) a[i] += (b[i] - a[i]) * t; }
    if (b[2] < D3_NEAR) { t = (D3_NEAR - b[2]) / (a[2] - b[2]); for (i = 0; i < 3; i++) b[i] += (a[i] - b[i]) * t; }
    sx0 = (int)(g_w / 2 + a[0] / a[2] * d3__focal); sy0 = (int)(g_h / 2 - a[1] / a[2] * d3__focal);
    sx1 = (int)(g_w / 2 + b[0] / b[2] * d3__focal); sy1 = (int)(g_h / 2 - b[1] / b[2] * d3__focal);
    da = d3__depth(a[2]); db = d3__depth(b[2]);
    n = abs(sx1 - sx0) > abs(sy1 - sy0) ? abs(sx1 - sx0) : abs(sy1 - sy0);
    if (n > 2000) return;
    for (i = 0; i <= n; i++) {
        float f = n ? (float)i / n : 0;
        int x = sx0 + (int)((sx1 - sx0) * f), y = sy0 + (int)((sy1 - sy0) * f), d = (int)(da + (db - da) * f) + 1;
        if (x < 0 || y < 0 || x >= g_w || y >= g_h) continue;
        if (d >= d3_z[y * g_w + x]) { d3_z[y * g_w + x] = (unsigned short)d; g_buf[y * g_w + x] = (unsigned char)col; g__mark(y, y); }
    }
}

void d3_point(float x, float y, float z, int col, int size)
{
    float c[3];
    int sx, sy, d, i, j;
    d3__to_cam(x, y, z, c);
    if (c[2] < D3_NEAR) return;
    sx = (int)(g_w / 2 + c[0] / c[2] * d3__focal);
    sy = (int)(g_h / 2 - c[1] / c[2] * d3__focal);
    d = (int)d3__depth(c[2]);
    if (size < 1) size = 1;
    for (j = 0; j < size; j++)
        for (i = 0; i < size; i++) {
            int px = sx + i - size / 2, py = sy + j - size / 2;
            if (px < 0 || py < 0 || px >= g_w || py >= g_h) continue;
            if (d >= d3_z[py * g_w + px]) { d3_z[py * g_w + px] = (unsigned short)d; g_buf[py * g_w + px] = (unsigned char)col; g__mark(py, py); }
        }
}

// ---- meshes ----
Mesh *d3_mesh(int nv, int nf)
{
    Mesh *m = calloc(1, sizeof(Mesh));
    if (!m) return 0;
    m->v = calloc(nv * 3 + 1, sizeof(float));
    m->f = calloc(nf * 3 + 1, sizeof(int));
    m->hue = calloc(nf + 1, 1);
    if (!m->v || !m->f || !m->hue) { free(m->v); free(m->f); free(m->hue); free(m); printf("gfx3d: out of memory\n"); return 0; }
    return m;
}

// a normal at each vertex: the faces around it, added up (bigger faces count more)
void d3_normals(Mesh *m)
{
    int i, j;
    if (!m) return;
    if (!m->vn) m->vn = calloc(m->nv * 3 + 1, sizeof(float));
    if (!m->vn) return;
    memset(m->vn, 0, m->nv * 3 * sizeof(float));
    for (i = 0; i < m->nf; i++) {
        int *f = m->f + i * 3;
        float *a = m->v + f[0] * 3, *b = m->v + f[1] * 3, *c = m->v + f[2] * 3, n[3];
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
        float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        n[0] = uy * vz - uz * vy;
        n[1] = uz * vx - ux * vz;
        n[2] = ux * vy - uy * vx;
        for (j = 0; j < 3; j++) {
            float *o = m->vn + f[j] * 3;
            o[0] += n[0]; o[1] += n[1]; o[2] += n[2];
        }
    }
    for (i = 0; i < m->nv; i++) d3__norm(m->vn + i * 3);
}

void d3_free(Mesh *m)
{
    if (!m) return;
    free(m->vn);
    free(m->v);
    free(m->f);
    free(m->hue);
    free(m);
}

void d3_paint(Mesh *m, int hue) { if (m) memset(m->hue, hue, m->nf); }

static void d3__v(Mesh *m, float x, float y, float z) { float *v = m->v + m->nv * 3; v[0] = x; v[1] = y; v[2] = z; m->nv++; }
static void d3__f(Mesh *m, int a, int b, int c, int hue) { int *f = m->f + m->nf * 3; f[0] = a; f[1] = b; f[2] = c; m->hue[m->nf] = hue; m->nf++; }

// turn every triangle so it faces away from the point (ox, oy, oz) (or
// towards it, for 'in'); dir: 0 any centre, 1 away from the y axis (tubes)
static void d3__outward(Mesh *m, int from)
{
    int i;
    for (i = from; i < m->nf; i++) {
        int *f = m->f + i * 3, t;
        float *a = m->v + f[0] * 3, *b = m->v + f[1] * 3, *c = m->v + f[2] * 3;
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        float cx = (a[0] + b[0] + c[0]) / 3, cy = (a[1] + b[1] + c[1]) / 3, cz = (a[2] + b[2] + c[2]) / 3;
        if (nx * cx + ny * cy + nz * cz < 0) { t = f[1]; f[1] = f[2]; f[2] = t; }
    }
}

Mesh *d3_box(float w, float h, float d, int hue)
{
    Mesh *m = d3_mesh(8, 12);
    int i, q[24] = {0,1,3,2, 4,6,7,5, 0,4,5,1, 2,3,7,6, 0,2,6,4, 1,5,7,3};
    if (!m) return 0;
    for (i = 0; i < 8; i++) d3__v(m, (i & 4 ? w : -w) / 2, (i & 2 ? h : -h) / 2, (i & 1 ? d : -d) / 2);
    for (i = 0; i < 6; i++) {
        d3__f(m, q[i * 4], q[i * 4 + 1], q[i * 4 + 2], hue);
        d3__f(m, q[i * 4], q[i * 4 + 2], q[i * 4 + 3], hue);
    }
    d3__outward(m, 0);
    return m;
}

Mesh *d3_cube(float size, int hue) { return d3_box(size, size, size, hue); }

Mesh *d3_pyramid(float size, int hue)
{
    Mesh *m = d3_mesh(5, 6);
    float s = size / 2;
    if (!m) return 0;
    d3__v(m, -s, -s, -s); d3__v(m, s, -s, -s); d3__v(m, s, -s, s); d3__v(m, -s, -s, s); d3__v(m, 0, s, 0);
    d3__f(m, 0, 1, 2, hue); d3__f(m, 0, 2, 3, hue);
    d3__f(m, 0, 1, 4, hue); d3__f(m, 1, 2, 4, hue); d3__f(m, 2, 3, 4, hue); d3__f(m, 3, 0, 4, hue);
    d3__outward(m, 0);
    return m;
}

Mesh *d3_sphere(float r, int rings, int segs, int hue)
{
    Mesh *m;
    int i, j;
    if (rings < 2) rings = 2;
    if (segs < 3) segs = 3;
    m = d3_mesh((rings + 1) * segs, rings * segs * 2);
    if (!m) return 0;
    for (i = 0; i <= rings; i++) {
        float a = 3.14159265f * i / rings, y = r * cosf(a), rr = r * sinf(a);
        for (j = 0; j < segs; j++) {
            float b = 6.2831853f * j / segs;
            d3__v(m, rr * cosf(b), y, rr * sinf(b));
        }
    }
    for (i = 0; i < rings; i++)
        for (j = 0; j < segs; j++) {
            int a = i * segs + j, b = i * segs + (j + 1) % segs, c = a + segs, d = b + segs;
            if (i > 0) d3__f(m, a, b, d, hue);
            if (i < rings - 1) d3__f(m, a, d, c, hue);
        }
    d3__outward(m, 0);
    return m;
}

Mesh *d3_cylinder(float r, float h, int segs, int hue)
{
    Mesh *m;
    int j;
    if (segs < 3) segs = 3;
    m = d3_mesh(segs * 2 + 2, segs * 4);
    if (!m) return 0;
    for (j = 0; j < segs; j++) {
        float b = 6.2831853f * j / segs;
        d3__v(m, r * cosf(b), -h / 2, r * sinf(b));
        d3__v(m, r * cosf(b), h / 2, r * sinf(b));
    }
    d3__v(m, 0, -h / 2, 0);
    d3__v(m, 0, h / 2, 0);
    for (j = 0; j < segs; j++) {
        int a = j * 2, b = ((j + 1) % segs) * 2;
        d3__f(m, a, b, b + 1, hue);
        d3__f(m, a, b + 1, a + 1, hue);
        d3__f(m, segs * 2, b, a, hue);
        d3__f(m, segs * 2 + 1, a + 1, b + 1, hue);
    }
    d3__outward(m, 0);
    return m;
}

Mesh *d3_cone(float r, float h, int segs, int hue)
{
    Mesh *m;
    int j;
    if (segs < 3) segs = 3;
    m = d3_mesh(segs + 2, segs * 2);
    if (!m) return 0;
    for (j = 0; j < segs; j++) {
        float b = 6.2831853f * j / segs;
        d3__v(m, r * cosf(b), -h / 2, r * sinf(b));
    }
    d3__v(m, 0, -h / 2, 0);
    d3__v(m, 0, h / 2, 0);
    for (j = 0; j < segs; j++) {
        d3__f(m, j, (j + 1) % segs, segs + 1, hue);
        d3__f(m, segs, (j + 1) % segs, j, hue);
    }
    d3__outward(m, 0);
    return m;
}

Mesh *d3_torus(float R, float r, int rings, int segs, int hue)
{
    Mesh *m;
    int i, j;
    if (rings < 3) rings = 3;
    if (segs < 3) segs = 3;
    m = d3_mesh(rings * segs, rings * segs * 2);
    if (!m) return 0;
    for (i = 0; i < rings; i++) {
        float a = 6.2831853f * i / rings;
        for (j = 0; j < segs; j++) {
            float b = 6.2831853f * j / segs, d = R + r * cosf(b);
            d3__v(m, d * cosf(a), r * sinf(b), d * sinf(a));
        }
    }
    for (i = 0; i < rings; i++)
        for (j = 0; j < segs; j++) {
            int a = i * segs + j, b = i * segs + (j + 1) % segs, c = ((i + 1) % rings) * segs + j, d = ((i + 1) % rings) * segs + (j + 1) % segs;
            d3__f(m, a, c, d, hue);
            d3__f(m, a, d, b, hue);
        }
    // outward from the tube's middle circle
    for (i = 0; i < m->nf; i++) {
        int *f = m->f + i * 3, t;
        float *pa = m->v + f[0] * 3, *pb = m->v + f[1] * 3, *pc = m->v + f[2] * 3;
        float ux = pb[0] - pa[0], uy = pb[1] - pa[1], uz = pb[2] - pa[2], vx = pc[0] - pa[0], vy = pc[1] - pa[1], vz = pc[2] - pa[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        float cx = (pa[0] + pb[0] + pc[0]) / 3, cy = (pa[1] + pb[1] + pc[1]) / 3, cz = (pa[2] + pb[2] + pc[2]) / 3;
        float l = sqrtf(cx * cx + cz * cz);
        if (l > 0) { cx -= cx / l * R; cz -= cz / l * R; }
        if (nx * cx + ny * cy + nz * cz < 0) { t = f[1]; f[1] = f[2]; f[2] = t; }
    }
    return m;
}

// a flat floor at y = 0, facing up, in a checkerboard of two hues
Mesh *d3_plane(float size, int cells, int hue1, int hue2)
{
    Mesh *m;
    int i, j;
    float s = size / cells, o = -size / 2;
    if (cells < 1) cells = 1;
    m = d3_mesh((cells + 1) * (cells + 1), cells * cells * 2);
    if (!m) return 0;
    for (i = 0; i <= cells; i++)
        for (j = 0; j <= cells; j++) d3__v(m, o + j * s, 0, o + i * s);
    for (i = 0; i < cells; i++)
        for (j = 0; j < cells; j++) {
            int a = i * (cells + 1) + j, b = a + 1, c = a + cells + 1, d = c + 1, h = (i + j) & 1 ? hue2 : hue1;
            d3__f(m, a, c, d, h);   // (c-a) x (d-a) points up
            d3__f(m, a, d, b, h);
        }
    return m;
}

// Wavefront .obj: "v x y z" and "f a b c ..." lines (a/b/c forms are fine)
Mesh *d3_load_obj(char *path, int hue)
{
    FILE *fp = fopen(path, "r");
    char ln[160];
    int nv = 0, nf = 0;
    Mesh *m;
    if (!fp) return 0;
    while (fgets(ln, sizeof ln, fp)) {
        if (ln[0] == 'v' && ln[1] == ' ') nv++;
        else if (ln[0] == 'f' && ln[1] == ' ') {
            char *p = ln + 1;
            int k = 0;
            while (*p) { while (*p == ' ') p++; if (*p && *p != '\n' && *p != '\r') { k++; while (*p && *p != ' ') p++; } else break; }
            if (k >= 3) nf += k - 2;
        }
    }
    m = d3_mesh(nv, nf);
    if (!m) { fclose(fp); return 0; }
    rewind(fp);
    while (fgets(ln, sizeof ln, fp)) {
        if (ln[0] == 'v' && ln[1] == ' ') {
            float x = 0, y = 0, z = 0;
            sscanf(ln + 2, "%f %f %f", &x, &y, &z);
            if (m->nv < nv) d3__v(m, x, y, z);
        } else if (ln[0] == 'f' && ln[1] == ' ') {
            char *p = ln + 1;
            int idx[32], k = 0, i;
            while (*p && k < 32) {
                while (*p == ' ') p++;
                if (!*p || *p == '\n' || *p == '\r') break;
                idx[k] = atoi(p);
                idx[k] = idx[k] < 0 ? m->nv + idx[k] : idx[k] - 1;
                k++;
                while (*p && *p != ' ') p++;
            }
            for (i = 1; i + 1 < k && m->nf < nf; i++)
                if (idx[0] >= 0 && idx[i] >= 0 && idx[i + 1] >= 0 && idx[0] < m->nv && idx[i] < m->nv && idx[i + 1] < m->nv)
                    d3__f(m, idx[0], idx[i], idx[i + 1], hue);
        }
    }
    fclose(fp);
    return m;
}

#endif

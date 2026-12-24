/* Drawn faces for tests: nobody's face. A "person" is a row of random numbers (shape of the head, eyes, brows, nose,
 * mouth, hair, beard, glasses, skin); a "view" is light, turn, tilt, distance, blur, noise and expression.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef FACE_DRAW_H
#define FACE_DRAW_H
#include <math.h>
#include <stdint.h>
#include <string.h>

static uint64_t draw_seed = 88172645463325252ull;
static double uni(void) { draw_seed ^= draw_seed << 13; draw_seed ^= draw_seed >> 7; draw_seed ^= draw_seed << 17; return (double)(draw_seed >> 11) / 9007199254740992.0; }
static double gauss(void) { double s = 0; for (int i = 0; i < 12; ++i) s += uni(); return s - 6; }

typedef struct { double head_w, head_h, jaw, eye_w, eye_h, lid, brow_y, brow_t, brow_d, brow_a, nose_l, nose_w, nose_h, mouth_y, mouth_w, mouth_h, lip,
                 skin, hair, hair_y, hair_side, beard, glasses, glass_r, cheek, socket, mole_x, mole_y, mole; } Person_drawn;
typedef struct { double yaw, pitch, roll, light_x, light_y, ambient, gain, offset, gamma, blur, noise, smile, open, shut, back, spread; } View;

/* similar: 0 the same average face for all .. 1 as different as drawn people get */
static Person_drawn new_person(double similar)
{
    #define V(mean, dev) ((mean) + (dev) * similar * gauss() / 1.6)
    Person_drawn p = {.head_w = V(1.28, .11), .head_h = V(1.75, .12), .jaw = V(.62, .11), .eye_w = V(.25, .03), .eye_h = V(.10, .022), .lid = V(.35, .15),
        .brow_y = V(.30, .05), .brow_t = V(.055, .02), .brow_d = V(.5, .18), .brow_a = V(.06, .08), .nose_l = V(.72, .09), .nose_w = V(.17, .04), .nose_h = V(.30, .1),
        .mouth_y = V(1.18, .09), .mouth_w = V(.42, .07), .mouth_h = V(.10, .03), .lip = V(.22, .12), .skin = V(.62, .16), .hair = V(.18, .15),
        .hair_y = V(-.72, .14), .hair_side = V(.9, .12), .cheek = V(.05, .06), .socket = V(.12, .07), .mole_x = V(0, .9), .mole_y = V(.8, .6)};
    #undef V
    p.beard = uni() < .3 * similar ? .2 + .5 * uni() : 0; p.glasses = uni() < .3 * similar ? .5 + .4 * uni() : 0; p.glass_r = .30 + .08 * uni();
    p.mole = uni() < .2 * similar ? .5 : 0;
    if (p.skin > .9) p.skin = .9;
    if (p.skin < .2) p.skin = .2;
    if (p.hair < .03) p.hair = .03;
    return p;
}
/* hard: 0 straight and evenly lit .. 1 everyday pictures .. 2 difficult ones */
static View new_view(double hard)
{
    View v = {.yaw = .20 * hard * gauss(), .pitch = .10 * hard * gauss(), .roll = .12 * hard * gauss(), .light_x = .45 * hard * gauss(), .light_y = -.3 + .3 * hard * gauss(),
        .ambient = .55, .gain = 1 + .2 * hard * gauss(), .offset = .03 * hard * gauss(), .gamma = 1 + .15 * hard * gauss(), .blur = .25 + .2 * hard * uni(),
        .noise = .008 + .014 * hard * uni(), .smile = .5 * hard * uni(), .open = uni() < .25 * hard ? uni() * .12 : 0, .shut = uni() < .08 * hard ? 1 : 0,
        .back = uni(), .spread = uni()};
    if (v.gain < .4) v.gain = .4;
    if (v.gamma < .6) v.gamma = .6;
    return v;
}

static double soft(double d) { return d > 1 ? 0 : d < -1 ? 1 : .5 - .5 * d; }           /* 1 inside, 0 outside, one unit of edge */
static double oval(double x, double y, double rx, double ry, double edge) { return soft((sqrt(x * x / (rx * rx) + y * y / (ry * ry)) - 1) * (rx < ry ? rx : ry) / edge); }

/* brightness at (x, y): the middle between the eyes is 0, 0, their distance 1, y goes down */
static double colour(const Person_drawn *p, const View *v, double x, double y)
{
    const double e = .02;
    double back = .25 + .5 * v->back + .15 * v->spread * sin(5 * x + 9 * v->back) * cos(4 * y);
    /* the head as a rounded body: turning moves what is nearer more */
    const double cy = .55, hx = x / p->head_w, hy = (y - cy) / p->head_h;
    const double r2 = hx * hx + hy * hy, z = r2 < 1 ? sqrt(1 - r2) : 0;
    const double fx = x - v->yaw * (z - .75) * .9, fy = y - v->pitch * (z - .75) * .9;      /* the place on the face seen there */
    const double low = fy > .6 ? (fy - .6) / (p->head_h - .05) : 0, wide = p->head_w * (1 - (1 - p->jaw) * low * low);
    const double in = oval(x, y - cy, wide, p->head_h, e * 2);
    /* light on the body, with the nose and the eye sockets */
    double nx = hx * .9, ny = hy * .8;
    const double nose = fabs(fx) < p->nose_w && fy > -.05 && fy < p->nose_l ? 1 - fabs(fx) / p->nose_w : 0;
    nx += nose > 0 ? (fx > 0 ? 1 : -1) * p->nose_h * 1.6 * (fy + .15) : 0;
    const double nz = sqrt(fmax(.05, 1 - nx * nx - ny * ny)), ln = sqrt(1 + v->light_x * v->light_x + v->light_y * v->light_y);
    double shade = v->ambient + (1 - v->ambient) * 1.25 * fmax(0, (nx * v->light_x + ny * v->light_y + nz) / ln);
    double c = p->skin;
    c *= 1 - p->cheek * oval(fabs(fx) - .62, fy - .72, .22, .22, .12);
    c *= 1 - p->beard * (fy > .85 ? soft((.95 - fy) / .1) : 0) * (1 - oval(fx, fy - p->mouth_y, p->mouth_w * .9, .12, .05));
    for (int s = -1; s <= 1; s += 2) {
        const double ex = fx - s * .5, ey = fy;
        c *= 1 - p->socket * oval(ex, ey, .33, .22, .12);
        const double lid = v->shut ? .02 : p->eye_h * (1 - .35 * v->smile);
        const double w = oval(ex, ey, p->eye_w, lid, e), iris = oval(ex, ey, .095, .095, e) * w;
        c = c * (1 - w) + w * (.35 + .55 * p->skin + .1); c = c * (1 - iris) + iris * .10;
        c *= 1 - (.25 + .5 * p->lid) * oval(ex, ey + lid, p->eye_w * 1.05, .025, e);
        const double by = fy + p->brow_y + p->brow_a * (s * ex) - .25 * (ex * ex);
        c *= 1 - p->brow_d * oval(ex, by, p->eye_w * 1.2, p->brow_t, e * 1.5);
        if (p->glasses > 0) c *= 1 - p->glasses * (oval(ex, ey - .04, p->glass_r + .025, p->glass_r * .85 + .025, e) - oval(ex, ey - .04, p->glass_r - .02, p->glass_r * .85 - .02, e));
    }
    if (p->glasses > 0) c *= 1 - p->glasses * oval(fx, fy, .2, .02, e);
    c *= 1 - .45 * (oval(fx - p->nose_w * .55, fy - p->nose_l, .05, .035, e) + oval(fx + p->nose_w * .55, fy - p->nose_l, .05, .035, e));
    c *= 1 - .18 * oval(fx, fy - p->nose_l - .04, p->nose_w * 1.1, .03, .03);
    const double mw = p->mouth_w * (1 + .3 * v->smile), my = fy - p->mouth_y + v->smile * .25 * fx * fx, mh = p->mouth_h + v->open;
    c *= 1 - p->lip * oval(fx, my, mw, mh, e * 1.5);
    c *= 1 - .55 * oval(fx, my, mw * .95, .018 + v->open * .8, e);
    c *= 1 - p->mole * oval(fx - p->mole_x, fy - p->mole_y, .035, .035, e);
    const double hair = fmax(soft((fy - p->hair_y - .12 * cos(2.2 * fx)) / .05), fy < .5 ? soft((p->hair_side + .1 - fabs(fx)) / .05) : 0);
    c = c * (1 - hair) + hair * p->hair * (1 + .3 * sin(24 * fx + 3 * fy));
    c *= shade;
    if (y > 1.9) back = .25 + .4 * v->spread;                                    /* clothes */
    return back * (1 - in) + c * in;
}

/* A picture of w * h pixels with `eyes` pixels between the eyes, their middle at (cx, cy). Where the eyes are goes to
 * place[4], in pixels. */
static void draw(const Person_drawn *p, const View *v, uint8_t *out, int w, int h, double cx, double cy, double eyes, double *place)
{
    const double c = cos(v->roll), s = sin(v->roll), narrow = cos(v->yaw);
    static double f[512 * 512], g[512 * 512];
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        double sum = 0;
        const int n = eyes < 24 ? 4 : 2;
        for (int k = 0; k < n * n; ++k) {
            const double dx = (x - cx + (k % n + .5) / n - .5) / eyes, dy = (y - cy + (k / n + .5) / n - .5) / eyes;
            sum += colour(p, v, (dx * c + dy * s) / narrow, -dx * s + dy * c);
        }
        f[y * w + x] = sum / (n * n);
    }
    /* out of focus and the camera's own scaling */
    const double b = v->blur + .02 * eyes * v->blur, a = exp(-1 / (2 * b * b)), t = 1 + 2 * a;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) g[y * w + x] = (f[y * w + x] + a * (f[y * w + (x ? x - 1 : x)] + f[y * w + (x + 1 < w ? x + 1 : x)])) / t;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        double q = (g[y * w + x] + a * (g[(y ? y - 1 : y) * w + x] + g[(y + 1 < h ? y + 1 : y) * w + x])) / t;
        q = pow(fmax(0, q * v->gain + v->offset), v->gamma) + v->noise * gauss();
        out[y * w + x] = (uint8_t)(q < 0 ? 0 : q > 1 ? 255 : q * 255 + .5);
    }
    /* where the turned eyes appear: the inverse of the shift above, solved by repeating */
    for (int k = 0; k < 2; ++k) {
        double ex = k ? .5 : -.5, ey = 0;
        for (int i = 0; i < 8; ++i) {
            const double hx = ex / p->head_w, hy = (ey - .55) / p->head_h, r2 = hx * hx + hy * hy, z = r2 < 1 ? sqrt(1 - r2) : 0;
            ex = (k ? .5 : -.5) + v->yaw * (z - .75) * .9; ey = v->pitch * (z - .75) * .9;
        }
        place[2 * k] = cx + (ex * narrow * c - ey * s) * eyes; place[2 * k + 1] = cy + (ex * narrow * s + ey * c) * eyes;
    }
}
#endif

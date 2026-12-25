// Original Pointerkin art. All poses use a 100-unit square, independent of DPI.
#include "kin.h"

#define PI 3.14159265f
#define TAU (2 * PI)
#define MILK 0xfff6df
#define PINK 0xff9991

typedef struct {
    float x, y;
} Point;
typedef struct {
    float x, y, a, b, c, d;
} Matrix;
typedef struct {
    unsigned *pixels;
    int size, count, pet;
    Matrix m;
    Point path[128];
    unsigned fur, shade, mark, ink;
} Canvas;

static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }
static float clamp(float x) { return minf(1, maxf(0, x)); }
static float smooth(float x) {
    x = clamp(x);
    return x * x * (3 - 2 * x);
}

// Parabolic sine approximation keeps the freestanding player independent of libm.
static float wave(float x) {
    x = x / TAU;
    x -= (int)x;
    if (x > .5f)
        x -= 1;
    if (x < -.5f)
        x += 1;
    float y = 8 * x * (1 - 2 * __builtin_fabsf(x));
    return y * (.775f + .225f * __builtin_fabsf(y));
}

static Point map(Matrix m, float x, float y) {
    return (Point){m.x + m.a * x + m.c * y, m.y + m.b * x + m.d * y};
}

static Matrix place(Matrix m, float x, float y, float angle, float sx, float sy) {
    Point p = map(m, x, y);
    float u = wave(angle + PI / 2), v = wave(angle);
    return (Matrix){p.x,
                    p.y,
                    sx * (m.a * u + m.c * v),
                    sx * (m.b * u + m.d * v),
                    sy * (m.c * u - m.a * v),
                    sy * (m.d * u - m.b * v)};
}

static void begin(Canvas *c, float x, float y) {
    c->count = 1;
    c->path[0] = map(c->m, x, y);
}

static void line(Canvas *c, float x, float y) {
    if (c->count < 128)
        c->path[c->count++] = map(c->m, x, y);
}

static void curve(Canvas *c, float x, float y, float ex, float ey) {
    Point a = c->path[c->count - 1], b = map(c->m, x, y), d = map(c->m, ex, ey);
    int steps = c->size <= 128 ? 5 : 9;
    for (int i = 1; i <= steps && c->count < 128; i++) {
        float t = (float)i / steps, s = 1 - t;
        c->path[c->count++] = (Point){s * s * a.x + 2 * s * t * b.x + t * t * d.x,
                                      s * s * a.y + 2 * s * t * b.y + t * t * d.y};
    }
}

static unsigned blend(unsigned dst, unsigned src, float coverage) {
    unsigned top = (unsigned)(coverage * (src >> 24) + .5f);
    if (!top)
        return dst;
    if (!(dst >> 24) || top == 255)
        return (top << 24) | (src & 0xffffff);
    unsigned bottom = ((dst >> 24) * (255 - top) + 127) / 255;
    unsigned alpha = top + bottom, result = alpha << 24;
    for (int shift = 0; shift < 24; shift += 8) {
        unsigned v = ((src >> shift) & 255) * top + ((dst >> shift) & 255) * bottom;
        result |= (v / alpha) << shift;
    }
    return result;
}

// Scan-convert one path at a time. Two vertical samples, exact horizontal coverage.
static void paint(Canvas *c, unsigned rgb, unsigned opacity) {
    float coverage[512], xs[128];
    unsigned src = (opacity << 24) | ((rgb & 255) << 16) | (rgb & 0xff00) | (rgb >> 16);
    float lo = c->size, hi = 0;
    for (int i = 0; i < c->count; i++) {
        lo = minf(lo, c->path[i].y);
        hi = maxf(hi, c->path[i].y);
    }
    int start = (int)maxf(0, lo);
    for (int y = start; y < c->size && y < hi; y++) {
        int left = c->size, right = -1;
        for (int row = 0; row < 2; row++) {
            float sy = y + .25f + .5f * row;
            int n = 0;
            Point a = c->path[c->count - 1];
            for (int i = 0; i < c->count; i++) {
                Point b = c->path[i];
                if ((a.y > sy) != (b.y > sy)) {
                    float x = a.x + (sy - a.y) * (b.x - a.x) / (b.y - a.y);
                    int j = n++;
                    while (j > 0 && xs[j - 1] > x) {
                        xs[j] = xs[j - 1];
                        j--;
                    }
                    xs[j] = minf(c->size - .001f, maxf(0, x));
                }
                a = b;
            }
            if (!n)
                continue;
            int l = (int)xs[0], r = (int)xs[n - 1];
            if (left > right)
                left = l, right = l - 1;
            while (left > l)
                coverage[--left] = 0;
            while (right < r)
                coverage[++right] = 0;
            for (int i = 0; i + 1 < n; i += 2) {
                float x0 = xs[i], x1 = xs[i + 1];
                int x = (int)x0;
                coverage[x] -= x0 - x;
                for (; x < (int)x1; x++)
                    coverage[x] += 1;
                coverage[x] += x1 - x;
            }
        }
        unsigned *dest = c->pixels + y * c->size;
        for (int x = left; x <= right; x++)
            dest[x] = coverage[x] >= 2 && opacity == 255
                          ? src
                          : blend(dest[x], src, clamp(coverage[x] * .5f));
    }
}

static void fill(Canvas *c, unsigned color) { paint(c, color, 255); }

static void oval(Canvas *c, float x, float y, float rx, float ry, unsigned color) {
    begin(c, x + rx, y);
    for (int i = 1; i < (c->size < 145 ? 24 : 40); i++) {
        float t = i * TAU / (c->size < 145 ? 24 : 40);
        line(c, x + rx * wave(t + PI / 2), y + ry * wave(t));
    }
    fill(c, color);
}

#define EDGE 0xfffdf3
typedef struct {
    Point hip, chest, head, leg[4], paw[4], tail[13];
    float fx, fy, rest, raised[2], happy, mouth, twitch, tilt;
} Rig;

static Point project(Rig *r, float forward, float right, float height) {
    return (Point){50 + forward * r->fx + right * r->fy,
                   76 - height + .33f * (forward * r->fy - right * r->fx)};
}

static void capsule(Canvas *c, Point a, Point b, float ra, float rb, unsigned color) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float l = __builtin_sqrtf(dx * dx + dy * dy);
    if (l < __builtin_fabsf(ra - rb) + .01f) {
        Point p = ra > rb ? a : b;
        oval(c, p.x, p.y, maxf(ra, rb), maxf(ra, rb), color);
        return;
    }
    float x = dx / l, y = dy / l;
    begin(c, a.x - y * ra, a.y + x * ra);
    curve(c, a.x - (y + x) * ra, a.y + (x - y) * ra, a.x - x * ra, a.y - y * ra);
    curve(c, a.x + (y - x) * ra, a.y - (x + y) * ra, a.x + y * ra, a.y - x * ra);
    line(c, b.x + y * rb, b.y - x * rb);
    curve(c, b.x + (y + x) * rb, b.y + (y - x) * rb, b.x + x * rb, b.y + y * rb);
    curve(c, b.x + (x - y) * rb, b.y + (x + y) * rb, b.x - y * rb, b.y + x * rb);
    fill(c, color);
}

static void pose(Rig *r, int dog, int action, float p, float t, float f, float look) {
    float step = TAU * p, pulse = wave(PI * p), breathe = wave(3 * t);
    float rest = action == SLEEP      ? 1
                 : action == LIE_DOWN ? smooth(p)
                 : action == WAKE     ? 1 - smooth(p)
                 : action == SPIN     ? smooth((p - .65f) * 6)
                                      : 0;
    float sit = action == SIT || action == LOADING ? 1 : 0;
    float reach = action == STRETCH ? pulse : 0;
    float hop = action == RUN    ? maxf(0, wave(step)) * 7
                : action == WALK ? wave(step * 2) * 1.5f
                                 : 0;
    float stride = action == WALK ? 8 : action == RUN ? 12 : 0;
    float len = __builtin_sqrtf(f * f + look * look);
    if (len < .001f)
        f = 0, look = len = 1;
    f /= len;
    look /= len;
    if (action == MEOW || action == PAW_BOTH || action == PAW_LEFT || action == PAW_RIGHT) {
        f *= 1 - .45f * pulse;
        float target = __builtin_sqrtf(maxf(0, 1 - f * f));
        look = look * (1 - pulse) + target * pulse;
    }
    if (action == PURR || action == SPIN) {
        float angle = step * (action == SPIN ? 2 : 1);
        float u = wave(angle + PI / 2), v = wave(angle);
        float x = u * f + v * look;
        look = u * look - v * f;
        f = x;
    }
    r->fx = f;
    r->fy = look;
    r->rest = rest;
    r->happy = action == PURR ? pulse : 0;
    r->mouth = action == MEOW ? pulse : 0;
    r->tilt = .035f * wave(t * 2.2f) + .18f * r->happy;
    r->twitch = (.08f + stride * .015f) * wave(4 * t);
    float pelvis = 18 + hop - rest * 10 - sit * 10 + reach * 4;
    float chest = 19 + hop - rest * 11 + sit * 2 - reach * 11 + breathe * .6f;
    r->hip = project(r, -11 + sit * 5, 0, pelvis);
    r->chest = project(r, 11 - sit * 5, 0, chest);
    r->head =
        project(r, 21 - sit * 14, 0,
                35 + hop * .4f + breathe * .8f - rest * 23 + sit * 3 - reach * 19 + r->mouth * 3);
    for (int i = 0; i < 4; i++) {
        int fore = i >= 2;
        float side = i % 2 ? 1 : -1;
        float gait = step + (side > 0 ? PI : 0) + (fore ? PI : 0);
        if (action == RUN)
            gait = step + side * .54f + (fore ? PI : 0);
        float lift = maxf(0, wave(gait + PI / 2));
        float paw = (action == PAW_LEFT && side < 0) || (action == PAW_RIGHT && side > 0) ||
                            action == PAW_BOTH
                        ? pulse
                        : 0;
        if (fore)
            r->raised[i - 2] = paw;
        float x = fore ? 12 - 3 * sit : -12 + 8 * sit;
        float extension = fore ? reach * 12 + paw * 17 : reach * -8;
        r->leg[i] = project(r, x, side * 7, (fore ? chest : pelvis) - 3);
        r->paw[i] = project(r, x + extension + stride * wave(gait) + rest * 5,
                            side * (8 + (fore ? 8 * paw : 2 * sit)),
                            stride * .6f * lift + hop + (fore ? paw * 19 : 0));
    }
    for (int i = 0; i <= 12; i++) {
        float u = i / 12.f;
        float swish = wave(t * (dog ? 9 : 3.1f) - 2 * u);
        float peak = (dog ? 19 : 32) + 3 * wave(t * 2) - hop - 11 * maxf(0, look);
        float h = pelvis + 5 + (1 - rest) * peak * u - rest * 8 * u;
        float back = -16 - 18 * wave(u * 2.43f) + rest * u * 18;
        float lateral = u * (13 * swish + rest * 16);
        // The raised tail curls to one side when the spine points away from us.
        float away = smooth((-look - .58f) * 2.5f);
        lateral = (1 - away) * lateral + away * (32 + 5 * swish) * u;
        h -= away * 9 * u;
        if (dog)
            back = -16 - 18 * wave(u * 1.92f) + 4 * u * swish;
        h -= smooth((look - .7f) * 3.4f) * 9 * u;
        r->tail[i] = project(r, back, lateral, h);
    }
}

static void tail(Canvas *c, Rig *r, float rim) {
    for (int i = 0; i < 12; i++) {
        float radius = 4.9f - .23f * i + (c->pet == DOG ? 4.2f * wave(PI * i / 12.f) : 0);
        unsigned color = c->fur;
        if (c->pet == CALICO || c->pet == DOG)
            color = c->shade;
        if (i >= 10 && c->pet != MIDNIGHT)
            color = MILK;
        capsule(c, r->tail[i], r->tail[i + 1], radius + rim, radius - .23f + rim,
                rim ? EDGE : color);
    }
}

static void leg(Canvas *c, Rig *r, int i, float rim) {
    Point a = r->leg[i], b = r->paw[i];
    int far = __builtin_fabsf(r->fy) > .6f ? (i < 2) == (r->fy > 0) : (i % 2 ? 1 : -1) * r->fx > 0;
    unsigned color = rim ? EDGE : far ? c->shade : c->fur;
    capsule(c, a, b, 7.4f + rim, 5.9f + rim, color);
    if (!rim && c->pet != MIDNIGHT)
        oval(c, b.x, b.y + 1, 5.6f, 4.7f, far ? 0xffe1af : MILK);
    if (!rim && i >= 2 && r->raised[i - 2] > .6f) {
        oval(c, b.x, b.y + 1, 2.7f, 2.2f, PINK);
        for (int k = -1; k <= 1; k++)
            oval(c, b.x + k * 2.4f, b.y - 2 + k * k, 1, 1, PINK);
    }
}

static void ear(Canvas *c, Rig *r, int side, float rim) {
    float x = side * (4 + 7 * __builtin_fabsf(r->fy)) - 3 * r->fx;
    if (c->pet == DOG)
        x = side * (8 + 10 * __builtin_fabsf(r->fy)) - 3 * r->fx;
    float y = -11 - side * r->fx * 2;
    unsigned color = rim ? EDGE : c->pet == CALICO ? (side < 0 ? c->mark : c->shade) : c->fur;
    Matrix m = c->m;
    c->m = place(m, x, y, side * (.14f + r->twitch), side, 1);
    if (c->pet == DOG) {
        capsule(c, (Point){0, 4}, (Point){5, 17}, 6.7f + rim, 7.8f + rim, rim ? EDGE : c->mark);
    } else {
        begin(c, -9 - rim, 4);
        curve(c, -4 - rim, -9 - rim, 1 - rim, -15 - rim);
        curve(c, 4, -19 - rim, 6 + rim, -14 - rim);
        curve(c, 8 + rim, -8, 6 + rim, 8);
        fill(c, color);
        if (!rim && r->fy > -.06f) {
            begin(c, -4, -1);
            curve(c, 5, -22, 4, 2);
            fill(c, c->pet == MIDNIGHT ? c->mark : 0xf08467);
        }
    }
    c->m = m;
}

static void face(Canvas *c, Rig *r, float t) {
    int dark = c->pet == MIDNIGHT;
    float blink = maxf(r->rest, maxf(r->happy, smooth((wave(t * 1.8f + .7f) - .977f) * 50)));
    float f = r->fx, v = r->fy;
    for (int side = -1; side <= 1; side += 2) {
        float depth = .866f * v - .5f * side * f;
        if (depth < -.1f)
            continue;
        float x = 16.3f * (.866f * f + .5f * side * v);
        float y = 1 + 3 * depth;
        float w = smooth((depth + .1f) * 1.4f);
        unsigned iris = dark ? 0xffcf55 : 0xfff7d9;
        if (c->pet == CALICO && side == -1)
            oval(c, x * .81f, y - 1, 7 * w, 7 * w, c->mark);
        if (blink > .7f) {
            begin(c, x - 3.8f * w, y);
            curve(c, x, y + (r->happy > .5f ? -4 : 4), x + 3.8f * w, y);
            curve(c, x, y + (r->happy > .5f ? 0 : 8), x - 3.8f * w, y);
            fill(c, dark ? iris : c->ink);
        } else {
            float h = 5 * (1 - blink);
            oval(c, x, y, 4 * w, h, iris);
            oval(c, x + f * w * .6f, y, 2.8f * w, h * .79f, c->ink);
            oval(c, x - 1 * w, y - 1.55f, 1 * w, 1, 0xffffff);
        }
    }
    if (v > .15f || r->mouth > 0) {
        float x = 15 * f;
        if (r->mouth > .08f) {
            oval(c, x, 8, 3.3f, 5 * r->mouth, c->ink);
            oval(c, x, 8 + 2 * r->mouth, 2.1f, 2.7f * r->mouth, PINK);
        }
        oval(c, x, 5, c->pet == DOG ? 3 : 1.7f, c->pet == DOG ? 2.3f : 1.1f,
             dark ? 0xfda285 : c->ink);
    }
}

static void head(Canvas *c, Rig *r, float rim, float t) {
    Matrix world = c->m;
    c->m = place(world, r->head.x, r->head.y, r->tilt, 1, 1 - .1f * r->rest);
    for (int i = -1; i <= 1; i += 2)
        ear(c, r, i, rim);
    oval(c, 0, 0, 18.8f + rim, 17 + rim, rim ? EDGE : c->fur);
    if (!rim) {
        if (c->pet == GINGER || c->pet == CALICO) {
            for (int i = -1; i <= 1; i++) {
                float x = i * 5 + r->fx * 3;
                capsule(c, (Point){x, -14 + i * i}, (Point){x - i, -9 + i * i}, 1.8f, .7f, c->mark);
            }
        }
        if (c->pet == DOG)
            for (int i = -1; i <= 1; i += 2)
                if (i * r->fx < 0 || __builtin_fabsf(r->fy) > .8f)
                    ear(c, r, i, 0);
        face(c, r, t);
    }
    c->m = world;
}

static Point lerp(Point a, Point b, float t) {
    return (Point){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

// Blend joint positions before painting to keep the outline solid.
static void ease_pose(Rig *to, const Rig *from, float t) {
    to->hip = lerp(from->hip, to->hip, t);
    to->chest = lerp(from->chest, to->chest, t);
    to->head = lerp(from->head, to->head, t);
    for (int i = 0; i < 4; i++) {
        to->leg[i] = lerp(from->leg[i], to->leg[i], t);
        to->paw[i] = lerp(from->paw[i], to->paw[i], t);
    }
    for (int i = 0; i < 13; i++)
        to->tail[i] = lerp(from->tail[i], to->tail[i], t);
    to->rest = from->rest + (to->rest - from->rest) * t;
}

static void mammal(Canvas *c, int action, float phase, float t, float f, float look,
                   const Transition *transition) {
    Rig r;
    pose(&r, c->pet == DOG, action, phase, t, f, look);
    if (transition) {
        Rig previous;
        pose(&previous, c->pet == DOG, transition->from, transition->phase, t, f, look);
        ease_pose(&r, &previous, smooth(transition->progress));
    }
    for (int pass = 0; pass < 2; pass++) {
        float rim = pass ? 0 : 2.3f;
        tail(c, &r, rim);
        int far = r.fx > 0 ? 1 : 0;
        // In a rear view the nearer haunches occlude the front feet.
        if (r.fy < -.35f) {
            leg(c, &r, 2, rim);
            leg(c, &r, 3, rim);
        } else {
            leg(c, &r, far, rim);
            leg(c, &r, far + 2, rim);
        }
        if (r.fy < -.2f)
            head(c, &r, rim, t);
        capsule(c, r.chest, r.head, 13 + rim, 12 + rim, rim ? EDGE : c->fur);
        capsule(c, r.hip, r.chest, 14 + rim, 14 + rim, rim ? EDGE : c->fur);
        if (!rim && c->pet == CALICO) {
            oval(c, r.hip.x, r.hip.y - 5, 9, 8, 0xb66838);
            oval(c, r.hip.x - 4, r.hip.y + 3, 4.7f, 4, c->mark);
        }
        if (r.fy < -.35f) {
            leg(c, &r, 0, rim);
            leg(c, &r, 1, rim);
        } else {
            leg(c, &r, 1 - far, rim);
            leg(c, &r, 3 - far, rim);
        }
        if (r.fy >= -.2f)
            head(c, &r, rim, t);

        for (int i = 0; i < 2; i++)
            if (r.raised[i] > .4f)
                leg(c, &r, 2 + i, rim);
    }
}

static void bead(Canvas *c, float x, float y, float rx, float ry, unsigned color) {
    oval(c, x, y, rx + 1.85f, ry + 1.85f, EDGE);
    oval(c, x, y, rx, ry, color);
}
static void eye(Canvas *c, float x, float y, float closed, float gaze, float look) {
    oval(c, x, y, 4, 5 - 4 * closed, c->ink);
    oval(c, x + gaze, y + look - 1, 1, 1 - closed, 0xffffff);
}
static void dragonfly(Canvas *c, int action, float phase, float t, float f, float look) {
    Matrix world = c->m;
    float closed = action == SLEEP      ? 1
                   : action == LIE_DOWN ? smooth(phase)
                   : action == WAKE     ? 1 - smooth(phase)
                                        : 0;
    float pulse = wave(phase * PI), beat = wave(phase * TAU);
    if (action == SPIN || action == PURR)
        f = beat;
    if (action == SIT)
        closed = .5f;
    float dive = action == STRETCH ? pulse : 0;
    float flap = (1 - closed) * wave(t * (action == RUN ? 32 : 21));
    float y = 46 + closed * 7 + wave(4 * t) * 3 + dive * 6, x = 50 + 7 * f;
    for (int i = 7; i >= 0; --i) {
        float u = i / 7.f;
        bead(c, x - f * 42 * u + wave(4 * t + 3 * u) * u * 4,
             y + 8 + u * (27 - 8 * closed - 18 * dive), 6 - u * 2, 6 - u * 2,
             i % 2 ? c->shade : c->fur);
    }
    for (int i = -1; i <= 1; i += 2) {
        for (int k = 0; k <= 1; ++k) {
            float tilt = -.74f + .72f * k + flap * .29f + closed * .98f;
            if ((i < 0 && action == PAW_LEFT) || (i > 0 && action == PAW_RIGHT) ||
                action == PAW_BOTH)
                tilt -= .65f * pulse;
            c->m = place(world, 50, y + 2, i * tilt, i, 1);
            bead(c, 23, 0, 20 - 4 * k, 8 - k, 0x94dfef);
            oval(c, 21, -1, 16 - 4 * k, 6 - k, 0xdaf7f4);
            oval(c, 32 - 4 * k, -3, 4, 1.5f, 0xffffff);
            begin(c, 0, -1);
            curve(c, 20, -1, 36, 2);
            curve(c, 20, 1, 0, 2);
            fill(c, 0x70c2cf);
        }
        c->m = world;
    }
    bead(c, x, y + 6, 11, 15, c->shade);
    c->m = place(world, x, y - 8, .16f * f, 1, 1);
    bead(c, 0, 0, 19, 15.7f, c->fur);
    for (int i = -1; i <= 1; i += 2) {
        bead(c, i * 10, -4, 9.6f, 10.5f, 0xc7ffee);
        eye(c, i * 10, -4, closed, f, look);
        oval(c, i * 11, 7, 3.2f, 1.6f, PINK);
    }
    if (action == MEOW && pulse > .01f)
        oval(c, 0, 8, 4, 5 * pulse, c->ink);
    begin(c, -4, 6);
    curve(c, 0, 10, 4, 6);
    curve(c, 0, 15, -4, 6);
    fill(c, c->ink);
    c->m = world;
}

void draw_pet(unsigned *pixels, int size, int pet, int action, float phase, float time,
              float facing, float look, const Transition *transition) {
    if (!pixels || size < 1 || size > 512 || pet < 0 || pet >= PET_COUNT)
        return;
    static const unsigned colors[PET_COUNT][4] = {{0xff993f, 0xdd6b28, 0xbd5a2d, 0x442328},
                                                  {0x1a1923, 0x373340, 0x37343f, 0x14121c},
                                                  {0xffdfa5, 0xe9954b, 0x514450, 0x392735},
                                                  {0xffce6a, 0xea8e3b, 0xb85b30, 0x46242a},
                                                  {0x43dec6, 0x098699, 0x075d73, 0x13364a}};
    float scale = size * .01f;
    Canvas c;
    c.pixels = pixels;
    c.size = size;
    c.pet = pet;
    c.fur = colors[pet][0];
    c.shade = colors[pet][1];
    c.mark = colors[pet][2];
    c.ink = colors[pet][3];
    Matrix world = {scale * 1.5f, scale * 1.5f, scale * .97f, 0, 0, scale * .97f};
    if (action == ROLL || action == SPIN) {
        float a = TAU * phase;
        float s = 1 - (pet == DRAGONFLY ? .42f : .3f) * wave(a / 2);
        world = place(place(world, 50, 50, action == ROLL ? a : .35f * wave(a), s, s), -50, -50, 0,
                      1, 1);
    }
    c.m = world;
    if (pet == DRAGONFLY)
        dragonfly(&c, action, phase, time, facing, look);
    else
        mammal(&c, action, phase, time, facing, look, transition);
    if (action == PURR) {
        float x = 50 + 12 * wave(TAU * phase), y = 12 + wave(TAU * phase) * 2;
        begin(&c, x, y + 6);
        curve(&c, x - 14, y - 4, x - 5, y - 6);
        curve(&c, x - 2, y - 7, x, y - 3);
        curve(&c, x + 2, y - 7, x + 5, y - 6);
        curve(&c, x + 14, y - 4, x, y + 6);
        fill(&c, 0xff6079);
    }
    if (action == SLEEP) {
        for (int i = 0; i < 2; i++) {
            float x = (pet == DRAGONFLY ? 18 : 47) + 10 * i,
                  y = 28 - i * 12 + wave(TAU * phase + i) * 2;
            unsigned color = c.pet == MIDNIGHT ? c.mark : c.ink;
            capsule(&c, (Point){x - 3, y - 3}, (Point){x + 3, y - 3}, 1, 1, color);
            capsule(&c, (Point){x + 3, y - 3}, (Point){x - 3, y + 3}, 1, 1, color);
            capsule(&c, (Point){x - 3, y + 3}, (Point){x + 3, y + 3}, 1, 1, color);
        }
    }
    if (action == LOADING) {
        c.m = world;
        for (int i = 0; i < 8; i++) {
            float a = (phase + i / 8.f) * TAU;
            oval(&c, 84 + 7 * wave(a), 16 + 7 * wave(a + PI / 2), 1 + i * .23f, 1 + i * .23f,
                 c.ink);
        }
    }
}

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
    float period, bend;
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

// Live motion has independent clocks. Close each secondary motion over a
// whole number of cycles when rendering a repeatable sprite sheet.
static float rhythm(Canvas *c, float time, float rate) {
    if (!c->period)
        return time * rate;
    int cycles = (int)(c->period * rate / TAU + .5f);
    return TAU * (time / c->period) * (cycles > 0 ? cycles : 1);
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

static void ellipse(Canvas *c, float x, float y, float rx, float ry) {
    begin(c, x + rx, y);
    for (int i = 1; i < (c->size < 145 ? 24 : 40); i++) {
        float t = i * TAU / (c->size < 145 ? 24 : 40);
        line(c, x + rx * wave(t + PI / 2), y + ry * wave(t));
    }
}

static void oval(Canvas *c, float x, float y, float rx, float ry, unsigned color) {
    ellipse(c, x, y, rx, ry);
    fill(c, color);
}

static void shadow(Canvas *c, float width, float height) {
    for (int i = 0; i < 5; i++) {
        ellipse(c, 50, 82, width - 2 * i, height * (1 - .15f * i));
        paint(c, 0x292038, 6 + i);
    }
}

#define EDGE 0xfffdf3
typedef struct {
    Point hip, chest, head, leg[4], knee[4], paw[4], tail[13];
    float center, width;
    float fx, fy, rest, raised[2], happy, mouth, twitch, tilt, impact;
} Rig;

static Point project(Rig *r, float forward, float right, float height) {
    return (Point){r->center + r->width * (forward * r->fx + right * r->fy),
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

static int strikes(int action, int i) {
    return action == PAW_BOTH || action == (i == 3 ? PAW_LEFT : PAW_RIGHT);
}

static void pose(Canvas *c, Rig *r, int action, float p, float t, float f, float look) {
    int dog = c->pet == DOG;
    float step = TAU * p, pulse = wave(PI * p), breathe = wave(rhythm(c, t, 3));
    float rest = action == SLEEP      ? 1
                 : action == LIE_DOWN ? smooth(p)
                 : action == WAKE     ? 1 - smooth(p)
                 : action == SPIN     ? smooth((p - .65f) * 6)
                                      : 0;
    float sit = action == SIT || action == LOADING ? 1 : action == LIE_DOWN ? 1 - rest : 0;
    float reach = action == STRETCH ? pulse : 0;
    int tapping = action == PAW_LEFT || action == PAW_RIGHT || action == PAW_BOTH;
    // Reach up, strike, then transfer weight back from the front paws.
    float windup = tapping ? smooth(p / .23f) * (1 - smooth((p - .24f) / .17f)) : 0;
    float impact = tapping ? smooth((p - .29f) / .14f) * (1 - smooth((p - .45f) / .34f)) : 0;
    r->impact = impact;
    float run = action == RUN;
    float walk = action == WALK;
    float extension = run * wave(step - .69f);
    float hop = run * (3 + 3 * extension) + walk * wave(2 * step - .65f) * 1.45f;
    float stride = walk * 10.5f + run * 12;
    float len = __builtin_sqrtf(f * f + look * look);
    if (len < .001f)
        f = 0, look = len = 1;
    f /= len;
    look /= len;
    if (action == MEOW) {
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
    // Keep the longer running tail in frame without shortening the stride.
    r->center = 50 + (!dog ? 6.8f * f * run : 0);
    r->width = 1 - (!dog ? .16f * f * f * run : 0);
    r->fx = f;
    r->fy = look;
    r->rest = rest;
    r->happy = action == PURR ? pulse : 0;
    r->mouth = action == MEOW ? pulse : 0;
    r->tilt = .035f * wave(rhythm(c, t, 2.2f)) + .18f * r->happy;
    r->twitch = .075f * wave(rhythm(c, t, 4)) + stride * .014f * wave(step - .9f);
    // The cat's left paw projects to the viewer's right when facing forward.
    float sideShift = action == PAW_LEFT ? 1 : action == PAW_RIGHT ? -1 : 0;
    float sway = stride * .17f * wave(step) + sideShift * windup * 2.5f;
    float pitch = stride * .12f * wave(step + 1);

    float watch = (action == IDLE || action == SIT) ? wave(rhythm(c, t, 1.7f)) : 0;
    r->tilt += .055f * watch;
    r->twitch += .21f * smooth((watch - .85f) * 7);
    float lean = 3 * impact - 2 * windup;
    r->tilt += sideShift * .15f * windup + f * (.21f * impact - .09f * windup - .12f * run);
    r->twitch += .17f * impact - .10f * windup;
    float pelvis = 19 + hop - pitch + 2 * impact - rest * 10 - sit * 10 + reach * 4;
    float chest = 20 + hop + pitch + 3 * windup - 8 * impact - rest * 11 + sit * 2 - reach * 11 +
                  breathe * .6f;
    r->hip = project(r, -13 + sit * 5 - extension * 3, sway, pelvis);
    r->chest = project(r, 11 - sit * 5 + extension * 2 + lean, -sway, chest);
    r->head = project(r, 19 - sit * 10 + pitch + lean + extension * 2 + 4 * run - 6 * rest,
                      -.55f * sway - 8 * rest + 1.6f * watch,
                      36 + hop * .65f - 7 * run + 3 * windup - 10 * impact - 3 * maxf(0, -look) +
                          watch * .5f + .8f * wave(step * 2 - .5f) * stride * .1f + breathe * .8f -
                          rest * 25 + sit * 2 - reach * 25 + r->mouth * 3);
    for (int i = 0; i < 4; i++) {
        int fore = i >= 2;
        float side = i % 2 ? 1 : -1;
        // Four beats at a walk, paired landings at a gallop. Sweep the foot
        // backwards during contact, then fold the leg for the recovery arc.
        float gait = p + (side > 0 ? .5f : 0) + (fore ? .69f : 0);
        if (action == RUN)
            gait = p + (side > 0 ? .07f : 0) + (fore ? .54f : .94f);
        gait -= (int)gait;
        float contact = action == RUN ? .26f : .56f;
        float swing = clamp((gait - contact) / (1 - contact));
        float lift = wave(PI * swing);
        lift *= lift;
        float travel = 1 - 2 * gait / contact + 2 * smooth(swing) / contact;
        int strike = fore && strikes(action, i);
        float paw = strike ? windup : 0;
        if (fore)
            r->raised[i - 2] = paw;
        float x = fore ? 14 - 5 * sit + run : -14 + 7 * sit - run;
        float sweep = (fore ? reach * 18 : -reach * 8) + stride * travel;
        if (strike)
            sweep += 12 * windup + 14 * impact;
        float height = stride * (fore ? .80f : .85f) * lift + paw * 29 + rest * 6;
        if (run) {
            // Brief suspension between paired push-off and landing.
            float flight = maxf(0, wave(2 * step - 2.82f));
            height += 4.5f * flight * flight;
        }
        float outer = side * (8 + (fore ? 16 * paw : 2 * sit));
        r->leg[i] = project(r, x, side * 7, (fore ? chest : pelvis) - 3);
        float bend = fore ? -1 : 1;
        r->knee[i] =
            project(r, x + sweep * .48f + bend * (1.4f + stride * .36f * lift),
                    (side * 7 + outer) * .5f, (fore ? chest : pelvis) * .47f + height * .55f);
        r->paw[i] = project(r, x + sweep + rest * 5, outer, height);
    }
    // The head leads a glance while the shoulders keep their bearing.
    float glance =
        c->bend * .36f + watch * .18f - stride * .005f * wave(step - .6f) + rest * .54f * f;
    r->fx = f * wave(PI / 2 + glance) - look * wave(glance);
    r->fy = look * wave(PI / 2 + glance) + f * wave(glance);
    for (int i = 0; i <= 12; i++) {
        float u = i / 12.f;
        float swish = wave(rhythm(c, t, dog ? 9 : 3.1f) - 2 * u);
        float peak = (dog ? 19 : 32) + 3 * wave(rhythm(c, t, 2)) - hop +
                     .35f * stride * wave(step - 3 * u) - 11 * maxf(0, look);
        float h = pelvis + 5 + (1 - rest) * peak * u - rest * 8 * u;
        float back = -16 - 20 * wave(2.04f * u) + (4 * swish - 1) * u * u;
        float low = sit + rest;
        if (!dog) {
            if (run) {
                // The tail trails the spine through extension and flexion.
                back = -16 - 43 * u;
                h = pelvis + 5 + u * (7 + 9 * wave(step - 1.65f * u));
            } else {
                back += 3 * walk * u * wave(step - 2 * u);
                h += u * (3 + 2 * impact);
            }
            back += (-14 - 27 * u + rest * 40 * u - back) * low;
        }
        float lateral = sway * (1 - u) + u * (13 * swish + rest * 16 - 18 * c->bend * u);
        // The raised tail curls to one side when the spine points away from us.
        float away = smooth((-look - .58f) * 2.5f);
        lateral = (1 - away) * lateral + away * (7 * swish - 13 * c->bend) * u;
        h -= away * 6 * u;
        if (!dog) {
            lateral +=
                sit * (30 - 10 * __builtin_fabsf(f)) * u * maxf(0, look) + rest * 14 * wave(u * PI);
            h += (4 - h) * smooth(u * 2.5f) * low;
        }
        if (dog)
            back = -16 - 18 * wave(u * 1.92f) + 4 * u * swish;
        if (!dog)
            h += smooth((look - .55f) * 2.3f) * (10 + run * 7) * u * (1 - low);
        Point tail = {r->center + r->width * (back * f + lateral * look),
                      76 - h + .33f * (back * look - lateral * f)};
        if (!dog) {
            tail.y += (77 - tail.y + 2 * swish) * low * smooth(u * 2);
            // A sitting cat drapes the tail on the floor. Ease its tip
            // inward as the view rotates, keeping it clear of the crop.
            float drape = 50 + u * (-38 * f + 32 * look) + 2 * swish * u;
            tail.x += (drape - tail.x) * sit * smooth(u * 2.4f);
            float extent = __builtin_fabsf(tail.x - 50);
            if (extent > 40) {
                float bend = extent - 40;
                tail.x = 50 + (tail.x > 50 ? 1 : -1) * (40 + 5 * bend / (5 + bend));
            }
        }
        if (tail.y < 15) {
            float bend = 15 - tail.y;
            tail.y = 15 - 9 * bend / (9 + bend);
        }
        r->tail[i] = tail;
    }
}

static void face(Canvas *c, Rig *r, float t) {
    int dark = c->pet == MIDNIGHT;
    float blink =
        c->period && c->period < 2 ? 0 : smooth((wave(rhythm(c, t, 1.8f) + .7f) - .977f) * 50);
    blink = maxf(r->rest, maxf(r->happy, blink));
    float f = r->fx, v = r->fy;
    for (int side = -1; side <= 1; side += 2) {
        float depth = .866f * v - .5f * side * f;
        if (depth < -.1f)
            continue;
        float x = 14.7f * (.866f * f + .5f * side * v);
        float y = 1 + 2 * depth;
        float w = smooth((depth + .03f) * 1.18f);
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
            oval(c, x, y, 4.65f * w, h * .96f, iris);
            oval(c, x + f * w * .6f, y, 3.16f * w, h * .7f, c->ink);
            if (!dark)
                oval(c, x - 1 * w, y - 1.55f, 1 * w, 1, 0xffffff);
        }
    }
    if ((!dark && v > .15f) || r->mouth > 0) {
        float x = 13 * f;
        if (r->mouth > .08f) {
            oval(c, x, 8, 3.3f, 5 * r->mouth, c->ink);
            oval(c, x, 8 + 2 * r->mouth, 2.1f, 2.7f * r->mouth, PINK);
        }
        oval(c, x, 5, c->pet == DOG ? 3 : 1.7f, c->pet == DOG ? 2.3f : 1.1f,
             dark ? 0xfda285 : c->ink);
    }
}

// Project tapered strokes into a single signed distance field. Soft unions
// join the neck, shoulders and haunches without seams or overlapping rims.
// Only one scanline of distances is needed, even for a large export.
typedef struct {
    Point a;
    float dx, dy, inv, ra, dr, slant, soft;
    int x0, x1, y0, y1;
    unsigned color;
} Stroke;

typedef struct {
    Stroke parts[48];
    int count;
    float scale;
    Matrix m;
} Outline;

static void stroke(Outline *o, Point a, Point b, float ra, float rb, float soft, unsigned color) {
    a = map(o->m, a.x, a.y);
    b = map(o->m, b.x, b.y);
    ra *= o->scale;
    rb *= o->scale;
    float dx = b.x - a.x, dy = b.y - a.y, dr = rb - ra;
    float l2 = dx * dx + dy * dy;
    if (l2 <= dr * dr + .0001f) {
        if (rb > ra) {
            a = b;
            ra = rb;
        }
        b = a;
        dx = dy = dr = 0;
        l2 = 1;
    }
    float pad = 1 + (soft + 2.4f) * o->scale;
    o->parts[o->count++] = (Stroke){a,
                                    dx,
                                    dy,
                                    1 / l2,
                                    ra,
                                    dr,
                                    dr / __builtin_sqrtf(l2 - dr * dr),
                                    soft * o->scale,
                                    (int)maxf(0, minf(a.x - ra, b.x - rb) - pad),
                                    (int)(maxf(a.x + ra, b.x + rb) + pad),
                                    (int)maxf(0, minf(a.y - ra, b.y - rb) - pad),
                                    (int)(maxf(a.y + ra, b.y + rb) + pad),
                                    color};
}

static unsigned rgba(unsigned rgb) {
    return 0xff000000 | ((rgb & 255) << 16) | (rgb & 0xff00) | (rgb >> 16);
}

static void silhouette(Canvas *c, Outline *o) {
    float field[512];
    unsigned coat[512];
    float rim = 2.35f * o->scale;
    for (int y = 0; y < c->size; y++) {
        int left = c->size, right = -1;
        for (int i = 0; i < o->count; i++) {
            Stroke *s = &o->parts[i];
            if (y < s->y0 || y > s->y1 || s->x0 >= c->size || s->x1 < 0)
                continue;
            int end = s->x1 < c->size ? s->x1 : c->size - 1;
            if (left > right)
                left = s->x0, right = left - 1;
            while (left > s->x0)
                field[--left] = -1000;
            while (right < end)
                field[++right] = -1000;
            float v = y + .5f - s->a.y;
            for (int x = s->x0; x <= end; x++) {
                float u = x + .5f - s->a.x;
                float along = u * s->dx + v * s->dy;
                float across = __builtin_fabsf(u * s->dy - v * s->dx);
                float t = clamp((along + across * s->slant) * s->inv);
                float a = u - t * s->dx, b = v - t * s->dy;
                float d = s->ra + t * s->dr - __builtin_sqrtf(a * a + b * b);
                float h = maxf(0, s->soft - __builtin_fabsf(d - field[x]));
                if (d > field[x] || d > 0)
                    coat[x] = s->color;
                field[x] = maxf(field[x], d) + .25f * h * h / s->soft;
            }
        }
        unsigned *row = c->pixels + y * c->size;
        for (int x = left; x <= right; x++) {
            float d = field[x] + .5f;
            if (d + rim <= 0)
                continue;
            if (d >= 1)
                row[x] = rgba(coat[x]);
            else {
                row[x] = blend(row[x], rgba(EDGE), clamp(d + rim));
                if (d > 0)
                    row[x] = blend(row[x], rgba(coat[x]), d);
            }
        }
    }
}

static void limb(Canvas *c, Outline *o, Rig *r, int i, int far) {
    Point a = r->leg[i], knee = r->knee[i], paw = r->paw[i];
    unsigned color = far ? c->shade : c->fur;
    stroke(o, a, knee, i < 2 ? 8.6f : 7.2f, 5.9f, 4, color);
    stroke(o, knee, paw, 5.7f, 5.3f, 2.5f, color);
    Point toe = {paw.x + 2.8f * r->fx, paw.y + .6f};
    stroke(o, paw, toe, 5.45f, 4.8f, 1.6f, color);
}

static Point ear_tip(Rig *r, int side, float *base) {
    *base = side * (1.2f + 8 * __builtin_fabsf(r->fy)) - 2 * r->fx;
    return (Point){*base + side * (1 + 4 * r->twitch) + 1.5f * r->fx,
                   -27 + side * r->fx * 2 + 2 * r->rest + 3 * r->twitch * side};
}

static void outline(Canvas *c, Rig *r, float t, int action) {
    int dog = c->pet == DOG;
    Outline o;
    o.count = 0;
    o.m = c->m;
    o.scale = __builtin_sqrtf(o.m.a * o.m.a + o.m.b * o.m.b);
    for (int i = 0; i < 12; i++) {
        float u = i / 12.f, v = (i + 1) / 12.f;
        unsigned color = c->pet == CALICO || dog ? c->shade : c->fur;
        if (i >= 10 && c->pet != MIDNIGHT)
            color = MILK;
        float ra = dog ? 5 - 2 * u + 4 * wave(PI * u) : 4.2f - 2.46f * u;
        float rb = dog ? 5 - 2 * v + 4 * wave(PI * v) : 4.2f - 2.46f * v;
        stroke(&o, r->tail[i], r->tail[i + 1], ra, rb, .48f, color);
    }
    int far[4];
    for (int i = 0; i < 4; i++) {
        far[i] =
            __builtin_fabsf(r->fy) > .72f ? (i < 2) == (r->fy > 0) : (i % 2 ? 1 : -1) * r->fx > 0;
        if (far[i])
            limb(c, &o, r, i, 1);
    }
    stroke(&o, r->hip, r->chest, 14.7f, 13.5f, 5, c->fur);
    stroke(&o, r->chest, r->head, 12.8f, 11, 5, c->fur);
    for (int i = 0; i < 4; i++)
        if (!far[i])
            limb(c, &o, r, i, 0);

    Matrix world = c->m;
    Matrix skull = place((Matrix){0, 0, 1, 0, 0, 1}, r->head.x, r->head.y, r->tilt, 1, 1);
    float radius = dog ? 18.5f : 16.2f;
    stroke(&o, r->head, map(skull, 0, 1.4f), radius, radius - .4f, 4, c->fur);
    for (int side = -1; side <= 1; side += 2) {
        if (dog) {
            float x = side * (8 + 10 * __builtin_fabsf(r->fy)) - 3 * r->fx;
            if (side * r->fx > .48f)
                continue;
            stroke(&o, map(skull, x, -7), map(skull, x + side * (4 - 12 * r->twitch), 7), 6.7f,
                   7.8f, 2, c->mark);
        } else {
            float x;
            Point tip = ear_tip(r, side, &x);
            unsigned color = c->pet == CALICO ? (side < 0 ? c->mark : c->shade) : c->fur;
            stroke(&o, map(skull, x, -7.5f), map(skull, tip.x, tip.y), 8.4f, 1.7f, 4, color);
        }
    }
    silhouette(c, &o);
    // Reveal the tail against the dark coat as it crosses the back.
    if (c->pet == MIDNIGHT && r->fy < -.6f) {
        float lineWidth = .52f * smooth((-r->fy - .6f) * 3);
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < 12; i++) {
                float radius = 4.2f - .205f * i + (pass ? 0 : lineWidth);
                capsule(c, r->tail[i], r->tail[i + 1], radius, radius - .205f,
                        pass ? c->fur : c->mark);
            }
        }
    }
    if (c->pet == CALICO && r->fy < .55f) {
        oval(c, r->hip.x, r->hip.y - 4, 8.4f, 7.5f, 0xb66838);
        oval(c, r->hip.x - 4, r->hip.y + 2, 4.7f, 4, c->mark);
    }
    if (c->pet != MIDNIGHT)
        for (int i = 0; i < 4; i++)
            if (!far[i] && !r->raised[i % 2] && r->rest < .5f)
                oval(c, r->paw[i].x + r->fx, r->paw[i].y + 1, 5.1f, 4.1f, MILK);
    c->m = place(world, r->head.x, r->head.y, r->tilt, 1, 1);
    if (!dog) {
        for (int side = -1; side <= 1; side += 2) {
            if (side * r->fx > .65f || r->fy < -.12f)
                continue;
            float x;
            Point tip = ear_tip(r, side, &x);
            begin(c, x - 4, -12);
            curve(c, tip.x, tip.y + 1, x + 4, -12);
            curve(c, tip.x, tip.y + 5, x - 4, -12);
            fill(c, c->pet == MIDNIGHT ? 0x47414a : 0xc3613d);
        }
        if (c->pet == GINGER)
            for (int i = -1; i <= 1; i++) {
                float x = i * 5 + r->fx * 2;
                capsule(c, (Point){x, -12 + i * i}, (Point){x - i, -7 + i * i}, 1.6f, .55f,
                        c->mark);
            }
    }
    face(c, r, t);
    c->m = world;
    for (int i = 2; i < 4; i++) {
        if (r->impact > .01f && strikes(action, i)) {
            Point p = r->paw[i];
            float strength = r->impact * r->impact;
            for (int k = -1; k <= 1; k++) {
                Point start = {p.x + 7 * k, p.y + 8 - 2 * k * k};
                Point end = {start.x + 3 * k * strength, start.y + 3 * strength};
                capsule(c, start, end, .95f * strength, .45f * strength, c->ink);
            }
        }
        if (r->raised[i - 2] < .2f || r->fy < -.35f)
            continue;
        Point b = r->paw[i];
        float scale = smooth((r->raised[i - 2] - .2f) * 1.6f);
        oval(c, b.x, b.y, 5, 5, c->fur);
        oval(c, b.x, b.y + 1, 2.7f * scale, 2.2f * scale, PINK);
        for (int k = -1; k <= 1; k++)
            oval(c, b.x + k * 2.4f, b.y - 2 + k * k, scale, scale, PINK);
    }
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
        to->knee[i] = lerp(from->knee[i], to->knee[i], t);
        to->paw[i] = lerp(from->paw[i], to->paw[i], t);
    }
    for (int i = 0; i < 13; i++)
        to->tail[i] = lerp(from->tail[i], to->tail[i], t);
    for (int i = 0; i < 2; i++)
        to->raised[i] += (from->raised[i] - to->raised[i]) * (1 - t);
    to->impact += (from->impact - to->impact) * (1 - t);
    to->tilt += (from->tilt - to->tilt) * (1 - t);
    to->twitch += (from->twitch - to->twitch) * (1 - t);
    to->fx = from->fx + (to->fx - from->fx) * t;
    to->fy = from->fy + (to->fy - from->fy) * t;
    to->rest = from->rest + (to->rest - from->rest) * t;
}

static void mammal(Canvas *c, int action, float phase, float t, float f, float look,
                   const Transition *transition) {
    Rig r;
    pose(c, &r, action, phase, t, f, look);
    if (transition) {
        Rig previous;
        pose(c, &previous, transition->from, transition->phase, t, f, look);
        ease_pose(&r, &previous, smooth(transition->progress));
    }
    outline(c, &r, t, action);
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
    float flap = (1 - closed) * wave(rhythm(c, t, action == RUN ? 32 : 21));
    float y = 46 + closed * 7 + wave(rhythm(c, t, 4)) * 3 + dive * 6, x = 50 + 7 * f;
    for (int i = 7; i >= 0; --i) {
        float u = i / 7.f;
        bead(c, x - f * 42 * u + wave(rhythm(c, t, 4) + 3 * u) * u * 4,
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
              float facing, float look, float period, float bend, const Transition *transition) {
    if (!pixels || size < 1 || size > 512 || pet < 0 || pet >= PET_COUNT)
        return;
    static const unsigned colors[PET_COUNT][4] = {{0xff993f, 0xdd6b28, 0xbd5a2d, 0x442328},
                                                  {0x0c0b13, 0x171620, 0x37343f, 0x100f19},
                                                  {0xffdfa5, 0xe9954b, 0x514450, 0x392735},
                                                  {0xffce6a, 0xea8e3b, 0xb85b30, 0x46242a},
                                                  {0x43dec6, 0x098699, 0x075d73, 0x13364a}};
    float scale = size * .01f;
    Canvas c;
    c.pixels = pixels;
    c.size = size;
    c.pet = pet;
    c.period = period;
    c.bend = bend;
    c.fur = colors[pet][0];
    c.shade = colors[pet][1];
    c.mark = colors[pet][2];
    c.ink = colors[pet][3];
    Matrix world = {scale * 1.5f, scale * 1.5f, scale * .97f, 0, 0, scale * .97f};
    c.m = world;
    if (pet == DRAGONFLY)
        shadow(&c, 18, 3);
    else
        shadow(&c, 22 + 10 * __builtin_fabsf(facing), 5 + 2 * __builtin_fabsf(look));
    if (action == ROLL || action == SPIN) {
        float a = TAU * phase;
        float s = 1 - (pet == DRAGONFLY ? .42f : .34f) * __builtin_sqrtf(maxf(0, wave(a / 2)));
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
            float x = (pet == DRAGONFLY ? 18 : 45) + 10 * i,
                  y = 24 - i * 12 + wave(TAU * phase + i) * 2;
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

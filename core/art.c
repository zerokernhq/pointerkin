// Original Pointerkin art. All poses use a 100-unit square, independent of DPI.
#include "kin.h"

#define PI 3.14159265f
#define TAU (2 * PI)
#define PINK 0xff9991
#define CREAM 0xfff1d6

typedef struct {
    float x, y;
} Point;
typedef struct {
    float x, y, a, b, c, d;
} Matrix;
typedef struct {
    unsigned *pixels;
    int size, count, pet, roll_sign;
    float period, bend;
    Matrix m;
    Point path[128];
    unsigned fur, shade, mark, ink, eye;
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

#define EDGE 0xfaf9f6
typedef struct {
    Point hip, chest, head, leg[4], knee[4], paw[4], tail[13];
    float center, width, fold, dizzy, closed, lift;
    float fx, fy, sit, rest, happy, mouth, twitch, tilt, impact;
} Rig;

// Project the footprint onto a fixed ground plane, even during a tumble.
// The core softens and spreads as the paws leave the ground.
static void shadow(Canvas *c, const Rig *r) {
    float left = minf(r->head.x, r->hip.x), right = maxf(r->head.x, r->hip.x);
    for (int i = 0; i < 4; i++) {
        float grounded = smooth((r->paw[i].y - 57) / 16);
        float foot = 50 + grounded * (r->paw[i].x - 50);
        left = minf(left, foot);
        right = maxf(right, foot);
    }
    float x = 50 + .32f * (left + right - 100);
    float y = 82 + .8f * r->rest - r->sit;
    float w = minf(48 - __builtin_fabsf(x - 50),
                   18 + .44f * (right - left) + 7 * r->lift - 2 * r->impact);
    float h = 6.4f + 1.6f * __builtin_fabsf(r->fy) + 2 * r->lift;
    float density = 1 + .30f * r->impact + .24f * r->dizzy - .64f * r->lift;
    for (int i = 0; i < 12; i++) {
        float u = i / 12.f;
        ellipse(c, x, y, w * (1 - .65f * u), h * (1 - .83f * u));
        paint(c, 0x272633, (unsigned)(density * (2 + 7 * u)));
    }
}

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

static Point lerp(Point a, Point b, float t) {
    return (Point){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

// Curl the spine around the shoulders. The hips push off after the chin tucks,
// then the feet reach for the floor while the tail is still coming around.
static void tumble(Rig *r, float p, float tuck, int dir) {
    float spin = smooth((p - .12f) / .71f);
    float a = dir * TAU * spin;
    float up = wave(PI * spin);
    Matrix roll = place((Matrix){0, 0, 1, 0, 0, 1}, 50, 60 - up, a, dir, 1);
    r->hip = lerp(r->hip, map(roll, -6, 3 + 4 * wave(a) * dir), tuck);
    r->chest = lerp(r->chest, map(roll, 4, 7), tuck);
    r->head = lerp(r->head, map(roll, 6, -5 + 6 * up), tuck);
    r->fx += (dir * .53f - r->fx) * .4f * tuck;
    r->fy += (-1 - r->fy) * up * tuck;
    r->tilt += a + dir * .61f * tuck;
    r->fold = tuck;
    for (int i = 0; i < 4; i++) {
        float side = i % 2 ? 1 : -1;
        int fore = i >= 2;
        float fold = smooth(p / (fore ? .19f : .28f)) * smooth((1 - p) / (fore ? .27f : .19f));
        r->leg[i] = lerp(r->leg[i], fore ? r->chest : r->hip, tuck);
        r->knee[i] = lerp(r->knee[i], map(roll, fore ? 6 : -10, 10 + 3 * side), fold);
        r->paw[i] = lerp(r->paw[i], map(roll, fore ? 2 : -3, 13 + 3 * side), fold);
    }
    for (int i = 0; i <= 12; i++) {
        float u = i / 12.f;
        float arc = u * 2.95f;
        Point tail = map(roll, -12 * wave(arc + PI / 2), 2 - 14 * wave(arc));
        r->tail[i] = lerp(r->tail[i], tail,
                          smooth((p - .025f * u) / .15f) * smooth((1 - p) / (.18f + .07f * u)));
    }
}

// Bring the forepaws under the chin. The tail wraps the paws after
// the hindquarters have settled, and unwinds first on waking.
static void curl_up(Rig *r, float rest, float breathe, float f, float side) {
    float x = 50 + 14 * f - 7 * side;
    r->hip = lerp(r->hip, (Point){100 - x, 65 - breathe}, rest);
    r->chest = lerp(r->chest, (Point){50, 66}, rest);
    r->head = lerp(r->head, (Point){x, 63 + 2 * side - .5f * breathe}, rest);
    r->tilt += rest * (.39f * side - .26f * r->fx);
    for (int i = 0; i < 4; i++) {
        Point root = i < 2 ? r->hip : r->chest;
        r->leg[i] = lerp(r->leg[i], root, rest);
        r->knee[i] = lerp(r->knee[i], (Point){root.x, 71}, rest);
        r->paw[i] = lerp(r->paw[i], (Point){50 + 3 * i, 74}, rest);
    }
    for (int i = 0; i <= 12; i++) {
        float u = i / 12.f;
        Point wrap = {r->hip.x + (50 - x) * .72f * wave(PI * u) - 1.7f * (50 - x) * u * u,
                      77 + 3 * wave(u * 1.94f) + breathe * u};
        r->tail[i] = lerp(r->tail[i], wrap, smooth((rest - .25f * u) * 1.34f));
    }
}

static void flop(Rig *r, float fall, float p) {
    float wobble = wave(p * TAU * 7);
    // Roll onto the back, projecting the paws and tail in the last
    // heading so the character does not flip when the spin finishes.
    float axis = .88f * r->fx - .44f * r->fy;
    // Even in a front view the cat lands on a shoulder, exposing the belly.
    axis /= __builtin_sqrtf(.075f + axis * axis);
    r->hip = lerp(r->hip, (Point){50 - 16 * axis, 65}, fall);
    r->chest = lerp(r->chest, (Point){50 + 8 * axis, 64}, fall);
    r->head = lerp(r->head, (Point){50 + 18 * axis, 57 + 2 * r->fy + wobble}, fall);
    r->tilt -= (PI + .95f * axis + .08f * wobble) * fall;
    r->fx *= 1 - 1.75f * fall;
    for (int i = 0; i < 4; i++) {
        float side = i % 2 ? 1 : -1;
        float x = 50 + (i >= 2 ? 6 : -13) * axis + side * 8 * r->fy;
        float kick = wave(p * TAU * 6 + i * 1.9f);
        r->leg[i] = lerp(r->leg[i], (Point){x, 60}, fall);
        r->knee[i] = lerp(r->knee[i], (Point){x + side * 2, 50 + kick}, fall);
        r->paw[i] = lerp(r->paw[i], (Point){x + side * 3 + 3 * kick, 42 + 7 * kick}, fall);
    }
    for (int i = 0; i <= 12; i++) {
        float u = i / 12.f;
        Point tail = {50 - axis * (13 + 28 * u), 68 + 7 * wave(PI * u) - 5 * wobble * u};
        r->tail[i] = lerp(r->tail[i], tail, fall);
    }
    r->dizzy = fall;
}

// The brush trails low from the rump. The tip follows the hips with a delay
// and fans out to the side as the fox turns toward or away from the viewer.
static void fox_brush(Canvas *c, Rig *r, float f, float look, float phase, int running) {
    float low = r->sit + r->rest;
    float spread = -43 * f + 38 * look * look * look * look * look;
    for (int i = 0; i <= 12; i++) {
        float u = i / 12.f;
        float swish = wave(phase - 2.4f * u);
        float end = spread + (5 * swish - 10 * c->bend) * look;
        end = maxf(-43, minf(43, end));
        float tip = 53 + 13 * low - 10 * running + (5 + 3 * running) * swish - 2 * look;
        float drop = (7 - 4 * running - 2 * low) * wave(PI * u) * u;
        r->tail[i] = lerp(r->hip, (Point){50 + end, tip}, u);
        r->tail[i].y += drop + 2 * swish * wave(PI * u);
    }
}

static void fox_gait(Canvas *c, Rig *r, float p, int running) {
    float f = r->fx, look = r->fy, step = TAU * p;
    float stretch = running ? wave(step + 2.1f) : 0;
    float pitch = running ? 3.5f * wave(step - 2.6f) : 1.2f * wave(step * 2);
    float bounce = running ? 3 + 2.8f * wave(2 * step - 3.2f) : .9f * wave(2 * step - 1);
    float sway = (running ? .65f : 1.6f) * wave(step);
    float hip = 26 + bounce - pitch, chest = 27 + bounce + pitch;
    float back = -18 - 3 * stretch, front = 15 + 2 * stretch;
    r->lift = running ? smooth((bounce - 3.2f) * .42f) : 0;
    r->tilt = f * (.045f - .032f * pitch);
    r->twitch = .12f * wave(step * 2 - .4f) + .78f * running;
    r->hip = project(r, back, sway, hip);
    r->chest = project(r, front, -sway, chest);
    r->head = project(r, 25 + 2 * stretch, -.5f * sway,
                      37 - 6 * running + .63f * bounce + .62f * pitch - 3 * maxf(0, -look));
    for (int i = 0; i < 4; i++) {
        int fore = i >= 2;
        float side = i % 2 ? 1 : -1;
        // A four-beat walk changes to a gallop with staggered front and hind pairs.
        // Keep the foot speed constant on the ground and fold the hock on return.
        float beat =
            running ? (fore ? 0 : .45f) + (i % 2) * .09f : (fore ? .25f : 0) + (i % 2) * .5f;
        float u = 1 + p - beat;
        u -= (int)u;
        float stance = running ? .24f : .60f;
        float swing = clamp((u - stance) / (1 - stance));
        float lift = wave(PI * swing);
        float sweep = (running ? 14 : 8.4f) * (1 - 2 * clamp(u / stance) + 2 * smooth(swing));
        // Follow through on toe-off, then reach ahead before the next landing.
        sweep += (running ? 12 : 3) * (2 * swing - 1) * lift;
        if (running)
            sweep += (fore ? 14 : -14) * maxf(0, stretch) * lift;
        float height = running ? 15 * lift : 7 * lift * lift;
        float root = fore ? front : back, z = fore ? chest : hip;
        float x = (fore ? 17 : -19) + sweep;
        float bend = (fore ? -1 : 1) * (2 + 5 * lift);
        r->leg[i] = project(r, root, side * 6, z - 2);
        r->knee[i] = project(r, .52f * root + .48f * x + bend, side * 5, .48f * z + .57f * height);
        r->paw[i] = project(r, x, side * 4.8f, height);
    }
    fox_brush(c, r, f, look, step, running);
}

static void pose(Canvas *c, Rig *r, int action, float p, float t, float f, float look) {
    float step = TAU * p, pulse = wave(PI * p), breathe = wave(rhythm(c, t, 3));
    float rest = action == SLEEP      ? 1
                 : action == LIE_DOWN ? smooth(p)
                 : action == WAKE     ? 1 - smooth((p - .17f) / .25f)
                                      : 0;
    float sit = action == SIT || action == LOADING ? 1 : action == LIE_DOWN ? 1 - rest : 0;
    // Wake in stages. Open the eyes before uncoiling, extend both forelegs,
    // then bring the feet under the shoulders before raising the head.
    r->closed = action == WAKE ? 1 - smooth((p - .055f) / .12f) : rest;
    float reach = action == WAKE      ? smooth((p - .27f) / .24f) * smooth((.94f - p) / .31f)
                  : action == STRETCH ? smooth(p / .38f) * smooth((1 - p) / .38f)
                                      : 0;
    if (action == WAKE)
        r->closed = maxf(r->closed, reach);
    // Alternate forepaws during the stretch.
    float bat = action == STRETCH ? reach * wave((p - .5f) * TAU / .24f) : 0;
    float call = action == MEOW ? smooth(p / .2f) * smooth((1 - p) / .22f) : 0;
    float lower = action == LOADING ? 3 : call * 11 + (action == PURR ? 6 * pulse : 0);
    float fall = action == SPIN ? smooth((p - .59f) / .1f) * smooth((1 - p) / .14f) : 0;
    float tuck = action == ROLL ? smooth(p / .16f) * smooth((1 - p) / .16f) : 0;
    int tapping = action == PAW_LEFT || action == PAW_RIGHT || action == PAW_BOTH;
    // Reach up, strike, then transfer weight back from the front paws.
    int both = action == PAW_BOTH;
    float windup = tapping ? smooth(p / .22f) * (1 - smooth((p - (both ? .35f : .27f)) / .18f)) : 0;
    float impact =
        tapping ? smooth((p - (both ? .38f : .30f)) / .17f) * smooth((.91f - p) / .34f) : 0;
    float jump = both ? 8 * windup : 0;
    r->impact = impact;
    float run = action == RUN;
    float walk = action == WALK;
    float extension = run * wave(step - .69f);
    float hop = run * (3 + 3 * extension) + walk * wave(2 * step - .65f) * 1.45f;
    float stride = walk * 10.5f + run * 12;
    float flight = run * maxf(0, wave(2 * step - 2.82f));
    r->lift = flight * flight + .125f * jump + .28f * tuck * wave(PI * p);
    float len = __builtin_sqrtf(f * f + look * look);
    if (len < .001f)
        f = 0, look = len = 1;
    f /= len;
    look /= len;
    float turns = action == SPIN ? 3 * smooth(p / .59f) : action == PURR ? p : 0;
    float pivot = action == SPIN ? wave(PI * clamp(p / .59f)) : action == PURR ? .52f * pulse : 0;
    if (turns > 0) {
        float angle = TAU * turns;
        float u = wave(angle + PI / 2), v = wave(angle);
        float x = u * f + v * look;
        look = u * look - v * f;
        f = x;
    }
    // Keep the longer running tail in frame without shortening the stride.
    r->center = 50 + (c->pet == FOX ? 2.5f : 6.8f * run) * f;
    r->width = 1 - (c->pet == FOX ? .14f : .16f * run) * f * f;
    r->fx = f;
    r->fy = look;
    r->sit = sit;
    r->rest = rest;
    r->happy = action == PURR || action == MEOW ? smooth(pulse * 1.7f) : 0;
    r->mouth = action == MEOW ? pulse : 0;
    r->tilt = .035f * wave(rhythm(c, t, 2.2f)) + .18f * r->happy;
    r->twitch = .075f * wave(rhythm(c, t, 4)) + stride * .014f * wave(step - .9f);
    r->fold = 0;
    r->dizzy = 0;
    if (c->pet == FOX && (walk || run)) {
        fox_gait(c, r, p, action == RUN);
        return;
    }
    // The cat's left paw projects to the viewer's right when facing forward.
    float sideShift = action == PAW_LEFT ? 1 : action == PAW_RIGHT ? -1 : 0;
    float sway = stride * .17f * wave(step) + sideShift * windup * 2.5f + bat * 1.5f;
    float pitch = stride * .12f * wave(step + 1);

    float watch = (action == IDLE || action == SIT) ? wave(rhythm(c, t, 1.7f)) : 0;
    r->tilt += .055f * watch - .17f * f * reach - sit * (.075f + .065f * watch);
    r->twitch += .21f * smooth((watch - .85f) * 7);
    float lean = 4 * impact - 2 * windup;
    r->tilt += sideShift * .15f * windup + f * (.21f * impact - .09f * windup - .12f * run);
    r->twitch += .17f * impact - .10f * windup;
    float pelvis = 18 + hop + jump - pitch + 2 * impact - rest * 8 - sit * 7 + reach * 6;
    float chest = 20 + hop + jump + pitch + 3 * windup - 7 * impact - rest * 9 + sit * 4 -
                  reach * 9 + breathe * .6f - lower * .4f;
    // Keep Fern's shoulders high and the back long until the legs fold under the body.
    float stand = c->pet == FOX ? (1 - sit - rest) * (1 - reach) : 0;
    pelvis += 8 * stand;
    chest += (7 - 4 * impact) * stand;
    r->hip = project(r, -13 + sit * 6 - extension * 3 - 5 * stand, sway, pelvis);
    r->chest = project(r, 11 - sit * 6 + extension * 2 + lean + 4 * stand, -sway, chest);
    r->head = project(
        r,
        19 + 2 * reach - sit * 8 + pitch + lean + extension * 2 + 4 * run - 6 * rest +
            (6 - 4 * impact) * stand,
        -.55f * sway - 8 * rest + 1.3f * watch - 1.2f * sit,
        34.5f + hop * .65f - 5 * run + 2 * windup + .19f * jump - 11 * impact - 3 * maxf(0, -look) +
            watch * .5f + .8f * wave(step * 2 - .5f) * stride * .1f + breathe * .8f - rest * 22 +
            sit * 4.5f - reach * 13 - lower + r->mouth * 1.5f + (2 + 2 * f * f) * stand);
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
        float x = fore ? 14 - 3 * sit + run : -14 + 8 * sit - run;
        x += (fore ? 3 : -5) * stand;
        float sweep = (fore ? reach * 23 : -reach * 10) + stride * travel;
        sweep += (side * 3.2f * f - (fore ? 0 : 1.5f)) * stand;
        if (strike)
            sweep += (13 + 11 * f * f * f * f) * windup + 17 * impact;
        float height = stride * (fore ? .80f : .85f) * lift +
                       paw * (35 - (19 + 5 * side * f) * f * f) + rest * 6 + jump;
        height += 4.5f * flight * flight;
        if (fore && reach > 0) {
            float tap = maxf(0, side * bat);
            sweep -= 2 * reach + 5 * tap;
            height += 6 * tap;
        }
        float outer = side * (7.3f + (fore ? 23 * paw - 1.7f * sit : 1.4f * sit));
        if (strike)
            outer -= 4 * side * impact;
        // Step around the pivot, lifting opposite pairs in turn.
        if (pivot > 0) {
            float beat = 2 * TAU * turns + (fore ? PI : 0) + (side > 0 ? PI : 0);
            outer += pivot * 6 * wave(beat);
            height += pivot * 7 * maxf(0, wave(beat + PI / 2));
        }
        r->leg[i] = project(r, x, side * 7, (fore ? chest : pelvis) - 3);
        // Keep the arc of a high swat in frame in a three-quarter view.
        if (paw > 0) {
            float span = __builtin_fabsf((x + sweep) * f + outer * look);
            if (span > 37) {
                sweep += (x + sweep) * (37 / span - 1);
                outer *= 37 / span;
            }
        }
        float bend = fore ? -1 : 1;
        r->knee[i] =
            project(r, x + sweep * .48f + bend * (1.4f + stride * .36f * lift),
                    (side * 7 + outer) * .5f, (fore ? chest : pelvis) * .47f + height * .55f);
        r->paw[i] = project(r, x + sweep + rest * 5, outer, height + 1.4f * sit * fore);
    }
    // The head leads a glance while the shoulders keep their bearing.
    float glance =
        c->bend * .36f + watch * .105f - stride * .005f * wave(step - .6f) + rest * .54f * f;
    glance -= pivot * .38f;
    r->fx = f * wave(PI / 2 + glance) - look * wave(glance);
    r->fy = look * wave(PI / 2 + glance) + f * wave(glance);
    if (c->pet == FOX) {
        fox_brush(c, r, f, look, rhythm(c, t, 3.1f), 0);
    } else {
        float low = sit + rest;
        float away = smooth((-look - .58f) * 2.5f);
        float front = smooth((look - .72f) * 3.6f) * (1 - low) * (1 - run);
        for (int i = 0; i <= 12; i++) {
            float u = i / 12.f;
            float swish = wave(rhythm(c, t, 3.1f) - 2 * u);
            float peak = 32 + 3 * wave(rhythm(c, t, 2)) - hop + .35f * stride * wave(step - 3 * u) -
                         11 * maxf(0, look);
            float h = pelvis + 5 + (1 - rest) * peak * u - rest * 8 * u;
            float back = -16 - 20 * wave(2.04f * u) + (4 * swish - 1) * u * u;
            if (run) {
                // The tail trails the spine through extension and flexion.
                back = -16 - 43 * u;
                h = pelvis + 5 + u * (7 + 9 * wave(step - 1.65f * u));
            } else {
                back += 3 * walk * u * wave(step - 2 * u);
                h += u * (3 + 2 * impact);
            }
            back += (-14 - 27 * u + rest * 40 * u - back) * low;
            float lateral = sway * (1 - u) + u * (13 * swish + rest * 16 - 18 * c->bend * u);
            // The raised tail curls to one side when the spine points away from us.
            lateral =
                (1 - away) * lateral + away * ((8 * swish - 11 * c->bend) * u + 3 * wave(PI * u));
            h -= away * 2 * u;
            lateral += maxf(0, -look) * 12 * f * u + pivot * 24 * u * u;
            h -= (pivot * 18 + 17 * call) * u;
            lateral +=
                sit * (30 - 10 * __builtin_fabsf(f)) * u * maxf(0, look) + rest * 14 * wave(u * PI);
            h += (4 - h) * smooth(u * 2.5f) * low;
            Point tail = {r->center + r->width * (back * f + lateral * look),
                          76 - h + .33f * (back * look - lateral * f)};
            // In a front view the tail rises behind the head. Let the tip
            // lag behind each swing instead of flipping sides at a turn.
            if (front > 0) {
                Point arc = {r->hip.x + u * (3.8f * swish - 12 * f - 8 * c->bend),
                             r->hip.y + u * (13 + 8 * swish + 25 * call + 12 * pivot - r->hip.y)};
                tail = lerp(tail, arc, front);
            }
            tail.y += (77 - tail.y + 2 * swish - (4 + 3 * swish) * u * u * u) * low * smooth(u * 2);
            // A sitting cat drapes the tail on the floor. Ease its tip
            // inward as the view rotates, keeping it clear of the crop.
            float drape = 50 + u * (-37 * f + 32 * look) + 5 * swish * u;
            tail.x += (drape - tail.x) * sit * smooth(u * 2.4f);
            float extent = __builtin_fabsf(tail.x - 50);
            if (extent > 40) {
                float bend = extent - 40;
                tail.x = 50 + (tail.x > 50 ? 1 : -1) * (40 + 5 * bend / (5 + bend));
            }
            if (tail.y < 15) {
                float bend = 15 - tail.y;
                tail.y = 15 - 9 * bend / (9 + bend);
            }
            r->tail[i] = tail;
        }
    }
    if (rest > 0)
        curl_up(r, rest, breathe, f, look);
    if (tuck > 0)
        tumble(r, p, tuck, c->roll_sign);
    if (fall > 0)
        flop(r, fall, p);
}

// A pair of curves with common endpoints gives each contour a tapered finish.
static void accent(Canvas *c, Point a, Point control, Point b, float dx, float dy, float opacity) {
    if (opacity < .01f)
        return;
    begin(c, a.x, a.y);
    curve(c, control.x + dx, control.y + dy, b.x, b.y);
    curve(c, control.x - dx, control.y - dy, a.x, a.y);
    paint(c, c->mark, (unsigned)(255 * clamp(opacity)));
}

static void muzzle(Canvas *c, Rig *r) {
    float f = r->fx, v = r->fy;
    float visible = smooth((v + .26f) * 4) * (1 - r->fold);
    if (visible <= 0)
        return;
    unsigned line_color = c->pet == MIDNIGHT ? 0x90878a : c->pet == SEAL ? CREAM : c->ink;
    unsigned nose = c->pet == GINGER ? c->ink : 0xff948b;
    float profile = smooth((__builtin_fabsf(f) - .58f) * 2.4f);
    float x = (11.8f + 2.45f * profile) * f;
    float y = 9.25f - r->rest * 1.6f - r->mouth * 2.3f - 2.15f * f * f;
    float width = (.85f + .15f * maxf(v, 0)) * visible;
    // A whisker needs enough coverage to survive the small desktop raster.
    float weight = clamp(100.f / c->size - .5f);
    float call = r->mouth;
    if (call > .01f) {
        float jaw = x - 2.85f * profile * f;
        oval(c, jaw, y + 2 + 2.7f * call, 3.8f * width, 4.35f * call, 0x7f3440);
        oval(c, jaw, y + 2 + 4.4f * call, 2.5f * width, 2.1f * call, PINK);
    }
    for (int side = -1; side <= 1; side += 2) {
        // The far cheek disappears around the head before the near one.
        float cheek = visible * smooth((v - side * f + .35f) * 1.5f);
        if (cheek <= 0)
            continue;
        float w = side * cheek;
        float tip = y + 2 - r->happy - 1.05f * profile;
        begin(c, x, y + .45f);
        curve(c, x + (1.7f - 1.2f * profile) * w, y + 3.5f, x + 3.5f * w, tip - .2f);
        curve(c, x + 4.4f * w, tip - .6f, x + 4.1f * w, tip + .35f);
        curve(c, x + 2.5f * w, y + 5.4f - 1.7f * profile, x - .32f * f * profile, y + 2.1f);
        fill(c, line_color);

        float root = maxf(-14, minf(14, (11 + 3.5f * profile) * f + side * 10.1f));
        float span = side * (9.6f - 3 * r->rest - 2 * f * f) * cheek;
        for (int j = -1; j <= 1; j += 2) {
            float base = 9.35f - 1.8f * profile + 1.2f * j - r->rest * 2.1f;
            capsule(c, (Point){root, base}, (Point){root + span, base + j * 1.9f * cheek},
                    (.51f + .36f * weight) * cheek, (.15f + .2f * weight) * cheek,
                    c->pet == SEAL ? c->ink : line_color);
        }
    }
    begin(c, x - 1.6f * width, y + .1f);
    curve(c, x - 2.1f * width, y - 1.2f, x, y - 1.1f);
    curve(c, x + 2.1f * width, y - 1.2f, x + 1.6f * width, y + .1f);
    curve(c, x, y + 2.7f, x - 1.6f * width, y + .1f);
    fill(c, nose);
}

static Point fox_nose(Rig *r) {
    float forward = smooth((r->fy + .42f) * 2.6f) * (1 - r->fold);
    return (Point){22 * r->fx * forward, 12 - 5 * r->fx * r->fx - 3 * r->mouth};
}

static void fox_muzzle(Canvas *c, Rig *r) {
    float facing = smooth((r->fy + .38f) * 2.7f) * (1 - r->fold);
    if (facing <= 0)
        return;
    Point nose = fox_nose(r);
    float x = nose.x, y = nose.y;
    for (int side = -1; side <= 1; side += 2) {
        float cheek = smooth(.95f - .75f * side * r->fx);
        float span = (side * 19 - x) * facing;
        if (side * span <= 0)
            continue;
        // Sweep the cream cheek tufts down into the point of the muzzle.
        begin(c, x, y);
        curve(c, x + span * .42f, y - 1, x + span * .62f, 3);
        line(c, x + span * .59f, 5.4f);
        line(c, x + span, .9f);
        line(c, x + span * .81f, 6.1f);
        line(c, x + span * .94f, 5.4f);
        curve(c, x + span * .6f, 13 + 4 * cheek, x - .7f * side, y + 3.6f);
        fill(c, CREAM);
    }
    float open = r->mouth;
    if (open > .01f) {
        oval(c, x - 3 * r->fx, y + 2.6f, 3.6f * facing, 4 * open, c->ink);
        oval(c, x - 3 * r->fx, y + 4, 2.6f * facing, 2.5f * open, PINK);
    } else {
        float smile = 7 * r->fx * facing;
        begin(c, x, y + 1.5f);
        curve(c, x - smile * .65f, y + 2.8f, x - smile, y + .3f);
        curve(c, x - smile * .75f, y + 4, x, y + 3);
        fill(c, c->ink);
    }
    float w = 3.65f * facing;
    begin(c, x - w, y - 1);
    curve(c, x, y - 3.4f, x + w, y - 1);
    curve(c, x + w, y + 1, x, y + 3.1f);
    curve(c, x - w, y + 1, x - w, y - 1);
    fill(c, c->ink);
}

static void face(Canvas *c, Rig *r, float t) {
    int dark = c->pet == MIDNIGHT || c->pet == SEAL;
    float blink =
        c->period && c->period < 2 ? 0 : smooth((wave(rhythm(c, t, 1.8f) + .7f) - .977f) * 50);
    blink = maxf(r->closed, maxf(r->happy, blink));
    float f = r->fx, v = r->fy;
    for (int side = -1; side <= 1; side += 2) {
        float depth = .866f * v - .5f * side * f;
        if (depth < -.1f)
            continue;
        float x = (12.6f - 1.45f * f * f) * f + 7.35f * side * v;
        float y = 1.45f + 1.15f * depth - .85f * f * f;
        float w = smooth((depth + .09f) * 2.2f) * (.46f + .54f * smooth(depth));
        if (c->pet == FOX) {
            x = 8.2f * (f + side * v);
            y = .45f + 1.15f * depth;
            w = smooth((depth + .1f) * 2);
        }
        unsigned iris = dark ? c->eye : c->ink;
        if (r->dizzy > .65f) {
            Point prev = {x, y};
            for (int j = 1; j <= 18; j++) {
                float u = j / 18.f, angle = 1.6f * TAU * u;
                Point q = {x + 3.6f * w * u * wave(angle), y + 3.6f * u * wave(angle + PI / 2)};
                capsule(c, prev, q, .66f, .66f, iris);
                prev = q;
            }
        } else if (blink > .7f) {
            begin(c, x - 3.8f * w, y);
            curve(c, x, y + (r->happy > .5f ? -4 : 4), x + 3.8f * w, y);
            curve(c, x, y + (r->happy > .5f ? 0 : 8), x - 3.8f * w, y);
            fill(c, iris);
        } else if (c->pet == FOX) {
            float h = 3.4f * (1 - blink);
            oval(c, x, y, 2.9f * w, h, c->ink);
            oval(c, x - .75f * w, y - .38f * h, w, h * .28f, CREAM);
        } else {
            float h = 4.4f * (1 - blink);
            oval(c, x, y, 4.4f * w, h, c->eye);
            oval(c, x, y, 3.08f * w, h * .70f, c->ink);
        }
    }
    if (c->pet == FOX)
        fox_muzzle(c, r);
    else
        muzzle(c, r);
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
    int dark_rim = c->pet == SNOW || c->pet == SEAL;
    // Keep the white edge visible at the smallest cursor size.
    float rim = dark_rim ? 2.65f * o->scale : maxf(.85f, 1.4f * o->scale);
    unsigned edge = rgba(dark_rim ? c->ink : EDGE);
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
                row[x] = blend(row[x], edge, clamp(d + rim));
                if (d > 0)
                    row[x] = blend(row[x], rgba(coat[x]), d);
            }
        }
    }
}

static void limb(Canvas *c, Outline *o, Rig *r, int i, int far) {
    Point a = r->leg[i], knee = r->knee[i], paw = r->paw[i];
    // At a head-on or profile stop a tiny sliver of the opposite leg can
    // poke through the haunch. Fade its shading as the legs line up.
    unsigned color = c->fur;
    if (far) {
        float spread = __builtin_fabsf(paw.x - r->paw[i ^ 1].x);
        float depth = __builtin_fabsf(r->fx) * minf(spread * .32f, 1);
        if (i < 2)
            depth *= 1 - r->sit;
        color = blend(c->fur | 0xff000000, c->shade | 0xff000000, smooth(depth * 1.7f)) & 0xffffff;
    }
    if (c->pet == FOX) {
        // A fox plants the hind foot below a swept-back hock.
        Point ankle = knee;
        if (i < 2) {
            float bend = (1 - r->rest - r->sit) * (1 - r->fold) * r->fx;
            ankle = lerp(knee, paw, .4f);
            ankle.x -= 4 * bend;
            knee.x += 2 * bend;
            stroke(o, knee, ankle, 4.6f, 2.7f, 2, color);
        }
        stroke(o, a, knee, i < 2 ? 8 : 5, i < 2 ? 4.6f : 3.1f, 2, color);
        unsigned boot = far ? c->ink : c->mark;
        stroke(o, ankle, paw, 2.8f, 2.1f, 1, boot);
        stroke(o, paw, (Point){paw.x + 3.6f * r->fx, paw.y + 1}, 2.8f, 2.6f, 1, boot);
        return;
    }
    stroke(o, a, knee, i < 2 ? 8.4f : 6.9f, 5.35f, 4, color);
    stroke(o, knee, paw, 5.1f, 4.7f, 2.5f, color);
    if (c->pet == SEAL) {
        color = c->mark;
        stroke(o, lerp(knee, paw, .68f), paw, 4.9f, 4.7f, .25f, color);
    }
    Point toe = {paw.x + 2.8f * r->fx, paw.y + .6f};
    stroke(o, paw, toe, 5.15f, 4.7f, 1.6f, color);
}

static Point ear_tip(Rig *r, int side, float *base) {
    *base = side * (1.2f + 8.5f * __builtin_fabsf(r->fy)) - 2 * r->fx;
    return (Point){*base + side * (1.3f * __builtin_fabsf(r->fy) + 3 * r->twitch) + 1.5f * r->fx,
                   -28 + 13 * r->fold + side * r->fx * 2 + 2 * r->rest + 3 * r->twitch * side};
}

static unsigned tail_color(Canvas *c, int i) {
    if (c->pet == FOX)
        return i >= 8 ? CREAM : c->fur;
    if (c->pet == SEAL)
        return c->mark;
    return c->pet == GINGER && i >= 5 && i % 3 == 2 ? c->shade : c->fur;
}

static float tail_radius(Canvas *c, int joint) {
    float u = joint / 12.f;
    if (c->pet == FOX)
        return 4.2f - 3.2f * u + 6.3f * wave(PI * u);
    return 4.2f - 2.46f * u;
}

// Only the raised part crosses the back. Taper its contour into the rump
// so that the base and flank remain a single unbroken shape.
static void raised_tail(Canvas *c, Rig *r) {
    float depth = maxf(smooth((-r->fy - .38f) * 2.4f), r->rest);
    if (depth <= 0)
        return;
    for (int pass = 0; pass < 2; pass++) {
        float width = pass ? 0 : .76f * depth;
        for (int i = pass ? 0 : 2; i < 12; i++) {
            float a = width * smooth((i - 2) * .33f);
            float b = width * smooth((i - 1) * .33f);
            capsule(c, r->tail[i], r->tail[i + 1], tail_radius(c, i) + a, tail_radius(c, i + 1) + b,
                    pass ? tail_color(c, i) : c->mark);
        }
    }
    if (c->pet == FOX)
        capsule(c, r->tail[5], r->tail[9], 5, .8f, c->fur);
}

static void tabby_stripes(Canvas *c, Rig *r, float open) {
    float side = r->fx < 0 ? -1 : 1;
    float profile = smooth((__builtin_fabsf(r->fx) - .48f) * 2) * smooth((r->fy + .6f) * 2);
    for (int i = 0; i < 3 && profile > 0; i++) {
        Point root = lerp(r->hip, r->chest, .02f + i * .23f);
        accent(c, (Point){root.x, root.y - 12}, (Point){root.x - side * 2, root.y - 6},
               (Point){root.x + side, root.y + 2 - 3 * (i % 2)}, 2.8f, 0,
               open * profile * (1 - r->sit));
    }
    // Short marks wrap around each folded thigh, moving with the hip.
    for (int i = 0; i < 2 && r->sit > 0; i++) {
        float flank = i == 0 ? -1 : 1;
        float amount = open * r->sit * smooth(.85f - flank * r->fx);
        Point leg = lerp(r->leg[1 - i], r->leg[i], smooth(.5f + 2 * r->fy));
        float x = leg.x + flank * 8.3f;
        for (int k = 0; k < 2; k++) {
            float y = leg.y - 3 + 4.2f * k;
            accent(c, (Point){x, y}, (Point){x - flank * 3, y + 2},
                   (Point){x - flank * (6 - k), y + 2.4f}, 0, 1.75f, amount);
        }
    }
}

static void body_details(Canvas *c, Rig *r) {
    float open = (1 - r->fold) * (1 - r->dizzy) * (1 - r->rest);
    if (open <= 0)
        return;
    float front = smooth((r->fy + .1f) * 1.35f);
    float visible = smooth((r->fy + .46f) * 2.6f) * open;
    // Follow the near leg from elbow to paw, including when the paw lifts.
    for (int i = 2; i < 4; i++) {
        float side = i == 2 ? -1 : 1;
        float near = smooth(.5f - side * r->fx);
        float amount = visible * near * smooth((r->paw[i].y - r->leg[i].y) / 13);
        float edge = side * (4.3f - 8.6f * front);
        Point a = {r->leg[i].x + edge, r->leg[i].y + 2};
        Point b = {r->knee[i].x + edge, r->knee[i].y};
        Point d = {r->paw[i].x + edge, r->paw[i].y - 1};
        accent(c, a, b, d, .95f, 0, amount);
        if (r->sit > 0) {
            a.x = r->leg[i].x + side * 3.7f;
            b.x = r->knee[i].x + side * 5.7f;
            d.x = r->paw[i].x + side * 4;
            accent(c, a, b, d, .85f, 0, r->sit * front * open);
        }
    }
    if (c->pet == GINGER)
        tabby_stripes(c, r, open);
}

static void head_details(Canvas *c, Rig *r) {
    float profile = __builtin_fabsf(r->fx);
    float visible = (1 - r->rest) * (1 - r->fold) * (1 - r->dizzy);
    float facing = smooth((r->fy + .4f) * 2.4f) * (1 - r->fold);
    if (c->pet == SEAL && facing > 0) {
        // The two lobes follow the brow while the chin tapers toward the nose.
        float x = 9.5f * r->fx;
        float w = (14.6f - 7.9f * profile * profile) * facing;
        float chin = 15.3f - 3.1f * profile;
        for (int layer = 0; layer < 3; layer++) {
            float span = w * (1 - .046f * layer);
            float top = -12.6f + 1.3f * layer;
            begin(c, x, -7.5f + layer);
            curve(c, x + span * .86f, top, x + span, 1);
            curve(c, x + span, chin * .92f, x + 3 * r->fx, chin - layer * .38f);
            curve(c, x - span, chin * .92f, x - span, 1);
            curve(c, x - span * .86f, top, x, -7.5f + layer);
            paint(c, c->mark, (unsigned)((100 + layer * 75) * facing));
        }
    }
    float behind = smooth((r->fy - .7f) * 4) * smooth((r->head.y - r->tail[12].y - 16) * .2f);
    accent(c, (Point){-6.5f, -14.3f}, (Point){0, -16.7f}, (Point){6.5f, -14.3f}, 0, .76f,
           visible * behind);
    // Taper the jawline into the coat on the side that overlaps the shoulder.
    for (int side = -1; side <= 1; side += 2) {
        float near = smooth(.75f - side * r->fx);
        float x = side * (12 + profile * 2.5f);
        float turn = smooth((profile - .5f) * 2);
        accent(c, (Point){x, 13 - turn * 8}, (Point){x * .85f, 15 - turn * 2},
               (Point){x * .36f, 15.8f}, side * .58f, .62f, visible * near);
    }
    // A folded inner rim separates the nearer ear in profile.
    int side = r->fx > 0 ? -1 : 1;
    float base;
    Point ear = ear_tip(r, side, &base);
    float show = visible * smooth((profile - .48f) * 2);
    if (show > 0) {
        begin(c, base - 5, -12);
        curve(c, ear.x - 1, ear.y + 1.4f, ear.x, ear.y + 4);
        curve(c, ear.x + 1.5f, ear.y + 4, base + 5, -12);
        curve(c, ear.x + .65f, ear.y + 5.5f, ear.x, ear.y + 5.5f);
        curve(c, ear.x - 1, ear.y + 5, base - 5, -12);
        paint(c, c->pet == SEAL ? c->shade : c->mark, (unsigned)(show * 255));
    }
}

static Point fox_ear(Rig *r, int side) {
    float spread = 6 + 10 * __builtin_fabsf(r->fy);
    float lean = 5 + 9 * r->twitch;
    float fold = 13 * r->fold + 2 * r->rest + 4 * r->dizzy;
    return (Point){side * spread - lean * r->fx,
                   -27 + fold + side * r->fx * 2 + 7 * r->twitch * r->fx * r->fx};
}

static void fox_head(Canvas *c, Outline *o, Rig *r) {
    Point origin = {0, 0};
    for (int side = -1; side <= 1; side += 2) {
        Point tip = fox_ear(r, side);
        Point base = {9 * side - 2 * r->fx, -6};
        stroke(o, base, tip, 8.8f, 1.3f, 2, c->mark);
    }
    stroke(o, (Point){0, -3}, origin, 13.8f, 12.8f, 2, c->fur);
    for (int side = -1; side <= 1; side += 2) {
        Point root = {6 * side, -.5f};
        stroke(o, root, (Point){20 * side, 1}, 10, 1.3f, 1, c->fur);
        stroke(o, root, (Point){17 * side, 6}, 9.6f, 1.1f, 1, c->fur);
    }
    stroke(o, origin, fox_nose(r), 12, 3.6f, 2, c->fur);
}

static void fox_ears(Canvas *c, Rig *r) {
    for (int side = -1; side <= 1; side += 2) {
        float visible = smooth(r->fy - side * r->fx) * (1 - r->fold);
        if (visible <= 0)
            continue;
        Point tip = fox_ear(r, side);
        float x = 9 * side - 2 * r->fx;
        begin(c, x - 4, -10);
        line(c, .75f * tip.x + .25f * x, tip.y + 4);
        line(c, x + 4, -10);
        curve(c, x, -13, x - 4, -10);
        paint(c, 0xffb279, (unsigned)(255 * visible));
    }
}

static void cat_ears(Canvas *c, Outline *o, Rig *r, Matrix skull) {
    unsigned color = c->pet == SEAL ? c->mark : c->fur;
    for (int side = -1; side <= 1; side += 2) {
        float x;
        Point tip = ear_tip(r, side, &x);
        Point base = map(skull, x, -7);
        Point end = map(skull, tip.x, tip.y);
        Point mid = lerp(base, end, .55f);
        stroke(o, base, mid, 8.2f, 4.8f, 4.2f, color);
        stroke(o, mid, end, 4.8f, 1.4f, .45f, color);
    }
}

static void cat_head(Canvas *c, Outline *o, Rig *r, Matrix skull) {
    // Chai's cream crown overlaps the bases of the dark ears.
    if (c->pet == SEAL)
        cat_ears(c, o, r, skull);
    // A broad cheek line narrows into the crown as the head turns.
    float radius = 14.4f - 1.5f * r->fold - .8f * r->rest;
    float cheeks = 2.1f + 2.1f * __builtin_fabsf(r->fy);
    stroke(o, map(skull, -cheeks, 1.8f), map(skull, cheeks, 1.8f), radius, radius, 3, c->fur);
    stroke(o, r->head, map(skull, 0, -3.4f), radius, radius - 1.9f, 4, c->fur);
    if (c->pet != SEAL)
        cat_ears(c, o, r, skull);
}

static void outline(Canvas *c, Rig *r, float t, int action) {
    Outline o;
    o.count = 0;
    o.m = c->m;
    o.scale = __builtin_sqrtf(o.m.a * o.m.a + o.m.b * o.m.b);
    for (int i = 0; i < 12; i++) {
        stroke(&o, r->tail[i], r->tail[i + 1], tail_radius(c, i), tail_radius(c, i + 1), .08f,
               tail_color(c, i));
    }
    if (c->pet == FOX) {
        // Overlap the white tip with a tuft following the curve of the brush.
        stroke(&o, r->tail[5], r->tail[9], 5, .8f, .08f, c->fur);
    }
    int far[4];
    for (int i = 0; i < 4; i++) {
        far[i] =
            __builtin_fabsf(r->fy) > .72f ? (i < 2) == (r->fy > 0) : (i % 2 ? 1 : -1) * r->fx > 0;
        if (far[i])
            limb(c, &o, r, i, 1);
    }
    if (c->pet == FOX) {
        stroke(&o, r->hip, r->chest, 10.4f + 4.8f * r->sit, 10.8f, 3, c->fur);
        float profile =
            smooth((__builtin_fabsf(r->fx) - .4f) * 2) * (1 - r->sit - r->rest) * (1 - r->fold);
        if (profile > 0) {
            Point flank = lerp(r->hip, r->chest, .18f);
            Point breast = lerp(r->hip, r->chest, .85f);
            flank.y += 10.2f;
            breast.y += 8.4f;
            stroke(&o, flank, breast, .2f, 3.3f * profile, .2f, CREAM);
        }
    } else
        stroke(&o, r->hip, r->chest, 14.1f + r->sit, 13.2f - r->sit, 4, c->fur);
    if (r->sit > 0) {
        // Weight settles onto the folded hind legs, widening the seated base.
        for (int i = 0; i < 2; i++) {
            Point thigh = lerp(r->hip, r->leg[i], 1.25f);
            Point hock = lerp(thigh, r->paw[i], .56f);
            stroke(&o, thigh, hock, 10 * r->sit, 8 * r->sit, 3, c->fur);
        }
    }
    stroke(&o, r->chest, r->head, c->pet == FOX ? 10 : 11.8f, c->pet == FOX ? 8 : 10, 4, c->fur);
    for (int i = 0; i < 4; i++)
        if (!far[i])
            limb(c, &o, r, i, 0);
    if (c->pet == FOX && r->fy > -.25f) {
        float bib = smooth(3 * (r->fy + .25f)) * (1 - r->fold) * (1 - r->rest);
        Point collar = {r->head.x + 1.2f * r->fx, r->head.y + 6};
        Point tip = {r->chest.x + 9 * r->fx, r->chest.y + 10};
        stroke(&o, collar, tip, 8 * bib, 1.2f * bib, .5f, CREAM);
    }

    Matrix world = c->m;
    float scale = c->pet == FOX ? .82f : 1;
    Matrix head = place(world, r->head.x, r->head.y, r->tilt, scale, scale);
    if (c->pet == FOX) {
        float body_scale = o.scale;
        o.m = head;
        o.scale *= scale;
        fox_head(c, &o, r);
        o.scale = body_scale;
    } else {
        Matrix skull = place((Matrix){0, 0, 1, 0, 0, 1}, r->head.x, r->head.y, r->tilt, 1, 1);
        cat_head(c, &o, r, skull);
    }
    silhouette(c, &o);
    if (c->pet != FOX)
        body_details(c, r);
    raised_tail(c, r);
    c->m = head;
    if (c->pet == FOX)
        fox_ears(c, r);
    else
        head_details(c, r);
    if (c->pet == GINGER && r->fy > -.34f)
        for (int i = -1; i <= 1; i++) {
            float x = 5.3f * i + 3.3f * r->fx;
            Point top = {x - r->fx * 3, -14.5f + 2.2f * i * i};
            Point tip = {x - 1.5f * i + 2.3f * r->fx, -4.7f - 1.3f * i * i};
            float turn = smooth((r->fy + .34f) * 3);
            accent(c, top, (Point){x - .8f * i + 1.2f * r->fx, -10}, tip, 2.7f, 0, turn);
        }
    face(c, r, t);
    c->m = world;
    if (r->dizzy > 0) {
        for (int i = 0; i < 3; i++) {
            float a = rhythm(c, t, 8) + TAU * i / 3;
            float x = r->head.x + 16 * wave(a), y = maxf(7, r->head.y - 34 + 4 * wave(a + PI / 2));
            float radius = r->dizzy * (3.5f + wave(a));
            begin(c, x, y - radius);
            for (int j = 1; j < 10; j++) {
                float d = j % 2 ? .44f * radius : radius;
                line(c, x + d * wave(TAU * j / 10), y - d * wave(TAU * j / 10 + PI / 2));
            }
            fill(c, 0xffb721);
        }
    }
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
    }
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
    to->fold += (from->fold - to->fold) * (1 - t);
    to->dizzy += (from->dizzy - to->dizzy) * (1 - t);
    to->impact += (from->impact - to->impact) * (1 - t);
    float tilt = from->tilt - to->tilt;
    if (tilt > PI)
        tilt -= TAU;
    if (tilt < -PI)
        tilt += TAU;
    to->tilt += tilt * (1 - t);
    to->twitch += (from->twitch - to->twitch) * (1 - t);
    to->fx = from->fx + (to->fx - from->fx) * t;
    to->fy = from->fy + (to->fy - from->fy) * t;
    to->sit = from->sit + (to->sit - from->sit) * t;
    to->rest = from->rest + (to->rest - from->rest) * t;
    to->closed = from->closed + (to->closed - from->closed) * t;
    to->happy = from->happy + (to->happy - from->happy) * t;
    to->mouth = from->mouth + (to->mouth - from->mouth) * t;
    to->lift = from->lift + (to->lift - from->lift) * t;
}

// The glyphs scale with the cat without requiring system fonts.
static void meow(Canvas *c, Point head, float phase) {
    float size = smooth((phase - .05f) / .15f) * smooth((.94f - phase) / .16f);
    if (size < .01f)
        return;
    Matrix saved = c->m;
    c->m = place(saved, 50 + (head.x - 50) * .60f, 12 + .6f * wave(TAU * phase), 0, size, size);
    Point left = {-19, 0}, right = {19, 0};
    capsule(c, left, right, 10, 10, c->ink);
    begin(c, 3, 8);
    line(c, 6, 15);
    line(c, 11, 8);
    fill(c, c->ink);
    capsule(c, left, right, 8.7f, 8.7f, EDGE);
    begin(c, 4, 7);
    line(c, 6.5f, 12.5f);
    line(c, 10, 7);
    fill(c, EDGE);
    c->m = place(c->m, -.5f, 0, 0, 1, 1);
    static const Point yip[][2] = {{{-13, -4}, {-9, 0}}, {{-5, -4}, {-9, 0}}, {{-9, 0}, {-9, 4}},
                                   {{0, -4}, {0, 4}},    {{6, 4}, {6, -4}},   {{6, -4}, {12, -4}},
                                   {{12, -4}, {12, 0}},  {{12, 0}, {6, 0}}};
    if (c->pet == FOX) {
        for (unsigned i = 0; i < sizeof yip / sizeof yip[0]; i++)
            capsule(c, yip[i][0], yip[i][1], 1.15f, 1.15f, c->ink);
        c->m = saved;
        return;
    }
    static const Point lines[][2] = {
        {{-20, 4}, {-20, -4}}, {{-20, -4}, {-16, 1}}, {{-16, 1}, {-12, -4}}, {{-12, -4}, {-12, 4}},
        {{-8, 4}, {-8, -4}},   {{-8, -4}, {-2, -4}},  {{-8, 0}, {-3, 0}},    {{-8, 4}, {-2, 4}},
        {{11, -4}, {13, 4}},   {{13, 4}, {16, -1}},   {{16, -1}, {19, 4}},   {{19, 4}, {21, -4}}};
    for (unsigned i = 0; i < sizeof lines / sizeof lines[0]; i++)
        capsule(c, lines[i][0], lines[i][1], 1.15f, 1.15f, c->ink);
    oval(c, 4.5f, 0, 4.8f, 5.25f, c->ink);
    oval(c, 4.5f, 0, 2.6f, 3.1f, EDGE);
    c->m = saved;
}

static void hearts(Canvas *c, Point head, float phase) {
    for (int i = 0; i < 3; i++) {
        float u = clamp((phase - i * .19f) / .62f);
        float size = (i == 1 ? .48f : .70f) * smooth(u * 3.5f) * smooth((1 - u) * 3);
        if (size <= .01f)
            continue;
        float x = 50 + (head.x - 50) * .60f + (i - 1) * 20 + 4 * wave(TAU * u);
        float y = 19 - 14 * u;
        begin(c, x, y + 6 * size);
        curve(c, x - 14 * size, y - 4 * size, x - 5 * size, y - 6 * size);
        curve(c, x - 2 * size, y - 7 * size, x, y - 3 * size);
        curve(c, x + 2 * size, y - 7 * size, x + 5 * size, y - 6 * size);
        curve(c, x + 14 * size, y - 4 * size, x, y + 6 * size);
        fill(c, i == 1 ? 0xff8597 : 0xf8476d);
    }
}

static void sleep_marks(Canvas *c, Point head, float phase) {
    for (int i = 0; i < 3; i++) {
        float u = phase + i / 3.f;
        u -= (int)u;
        float scale = smooth(u * 5) * smooth((1 - u) * 5);
        float x = head.x + 9 + 18 * u + 2 * wave(TAU * u + PI / 2);
        float y = 38 - 32 * u;
        float d = scale * (2.35f + 2.5f * u), w = scale * (.88f + .61f * u);
        if (scale <= .01f)
            continue;
        capsule(c, (Point){x - d, y - d}, (Point){x + d, y - d}, w, w, c->mark);
        capsule(c, (Point){x + d, y - d}, (Point){x - d, y + d}, w, w, c->mark);
        capsule(c, (Point){x - d, y + d}, (Point){x + d, y + d}, w, w, c->mark);
    }
}

static void loading(Canvas *c, Point head, float phase) {
    for (int i = 0; i < 8; i++) {
        float a = (phase + i / 8.f) * TAU, r = .8f + i * .16f;
        float x = head.x + 4.6f * wave(a), y = 8.7f - 4.6f * wave(a + PI / 2);
        oval(c, x, y, r + .75f, r + .75f, EDGE);
        oval(c, x, y, r, r, c->ink);
    }
}

static void cat(Canvas *c, int action, float phase, float t, float f, float look,
                const Transition *transition) {
    Rig r;
    pose(c, &r, action, phase, t, f, look);
    if (transition) {
        Rig previous;
        pose(c, &previous, transition->from, transition->phase, t, f, look);
        ease_pose(&r, &previous, smooth(transition->progress));
    }
    shadow(c, &r);
    outline(c, &r, t, action);
    if (action == MEOW)
        meow(c, r.head, phase);
    if (action == PURR)
        hearts(c, r.head, phase);
    if (action == SLEEP)
        sleep_marks(c, r.head, phase);
    if (action == LOADING)
        loading(c, r.head, phase);
}

void draw_pet(unsigned *pixels, int size, int pet, int action, float phase, float time,
              float facing, float look, float period, float bend, const Transition *transition,
              int roll_sign) {
    if (!pixels || size < 1 || size > 512 || pet < 0 || pet >= PET_COUNT)
        return;
    // Base coat, shadow, markings, ink and iris.
    static const unsigned colors[PET_COUNT][5] = {
        [GINGER] = {0xff9e42, 0xdf6c29, 0xc95d26, 0x351d1b, 0xfff4d6},
        [MIDNIGHT] = {0x080809, 0x111113, 0x3b3a42, 0x0b0a0f, 0xf6c139},
        [SNOW] = {0xf8fbff, 0xcddceb, 0x8498b1, 0x263249, 0x4096d7},
        [BLUE] = {0x758aa6, 0x526987, 0x455777, 0x19243e, 0x94f5c3},
        [SEAL] = {0xf9ddb2, 0xc99e7d, 0x684336, 0x331f26, 0x84dafa},
        [FOX] = {0xe96128, 0xb74219, 0x512b29, 0x2c1c21, 0xffdf87},
    };
    float scale = size * .01f;
    Canvas c;
    c.pixels = pixels;
    c.size = size;
    c.pet = pet;
    c.period = period;
    c.bend = bend;
    c.roll_sign = roll_sign;
    c.fur = colors[pet][0];
    c.shade = colors[pet][1];
    c.mark = colors[pet][2];
    c.ink = colors[pet][3];
    c.eye = colors[pet][4];
    Matrix world = {scale * 1.5f, scale * 1.5f, scale * .97f, 0, 0, scale * .97f};
    c.m = world;
    cat(&c, action, phase, time, facing, look, transition);
}

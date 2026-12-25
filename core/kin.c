#include "kin.h"

static const float durations[ACTION_COUNT] = {
    [IDLE] = 3.8f,     [WALK] = .68f,      [RUN] = .42f,     [SIT] = 3.4f,
    [LOADING] = 1.5f,  [LIE_DOWN] = .9f,   [SLEEP] = 3.2f,   [WAKE] = .56f,
    [PAW_LEFT] = .36f, [PAW_RIGHT] = .36f, [PAW_BOTH] = .5f, [SPIN] = 1.25f,
    [PURR] = 1.4f,     [STRETCH] = 1.2f,   [MEOW] = .85f,    [ROLL] = .65f};
static struct {
    Transition transition;
    int started, pet, action, held, once, reversals;
    float x, y, px, py, facing, look, age, clock, rest, speed, press_x, press_y;
    float heading_x, heading_y;
    float shake_time, stroke_x, stroke_y, cooldown;
} state;
static unsigned canvas[512 * 512];

static float limit(float v, float lo, float hi) { return v >= lo ? (v > hi ? hi : v) : lo; }

static float length(float x, float y) { return __builtin_sqrtf(x * x + y * y); }

static void change(int action) {
    if (action != state.action) {
        state.transition = (Transition){state.action, state.age / durations[state.action], 0};
        int gait = action == WALK || action == RUN;
        int moving = state.action == WALK || state.action == RUN;
        state.age = gait && moving ? state.age * durations[action] / durations[state.action] : 0;
        state.action = action;
    }
}

float kin_duration(int action) { return (unsigned)action < ACTION_COUNT ? durations[action] : 0; }

void kin_play(int action) {
    if ((unsigned)action >= ACTION_COUNT)
        return;
    change(action);
    state.age = 0;
    state.rest = 0;
    state.once = 1;
}

void kin_pet(int pet) {
    if ((unsigned)pet >= PET_COUNT)
        return;
    state.pet = pet;
    state.once = 0;
    state.rest = 0;
    change(IDLE);
    state.transition.progress = 1;
}

// Count deliberate reversals, ignoring tiny corrections within a stroke.
static void shake(float dx, float dy, float size) {
    if (state.cooldown > 0 || state.held)
        return;
    if (state.shake_time <= 0) {
        state.reversals = 0;
        state.stroke_x = state.stroke_y = 0;
    }
    if (length(dx, dy) < 1)
        return;
    float travel = length(state.stroke_x, state.stroke_y);
    if (travel > size * .27f &&
        dx * state.stroke_x + dy * state.stroke_y < -travel * .6f * length(dx, dy)) {
        state.reversals++;
        if (state.reversals >= 4) {
            kin_play(travel > size * .95f ? SPIN : PURR);
            state.cooldown = 1.6f;
            state.shake_time = 0;
            return;
        }
        state.stroke_x = state.stroke_y = 0;
    }
    state.stroke_x += dx;
    state.stroke_y += dy;
    state.shake_time = .23f;
}

static void react(int buttons, float x, float y, float size) {
    int pressed = buttons & ~state.held;
    state.held = buttons & (LEFT | RIGHT | MIDDLE);
    if (pressed & (LEFT | RIGHT | MIDDLE)) {
        state.press_x = x;
        state.press_y = y;
    }
    if (buttons & WHEEL) {
        if (state.action != ROLL || state.age > .45f)
            kin_play(ROLL);
    } else if ((pressed & MIDDLE) || (pressed && (state.held & (LEFT | RIGHT)) == (LEFT | RIGHT))) {
        kin_play(PAW_BOTH);
    } else if (pressed & LEFT)
        kin_play(PAW_LEFT);
    else if (pressed & RIGHT)
        kin_play(PAW_RIGHT);
    else if ((buttons & LEFT) && length(x - state.press_x, y - state.press_y) > size * .2f) {
        change(STRETCH);
        state.once = 0;
    }
}

// Turn along the shorter arc, including a half turn on an exact reversal.
// Normalizing a straight blend alone would snap from left to right at zero.
static void turn(float dt) {
    float x = state.facing, y = state.look;
    float u = state.heading_x, v = state.heading_y;
    if (state.rest > .65f) {
        u = .4f;
        v = .916515f;
    }
    float dot = x * u + y * v;
    float cross = x * v - y * u;
    float angular = dt / (dt + .045f);
    if (dot < 0) {
        float side = cross < 0 ? -1.f : 1.f;
        u = -side * y;
        v = side * x;
    }
    x += (u - x) * angular;
    y += (v - y) * angular;
    float mag = length(x, y);
    state.facing = x / mag;
    state.look = y / mag;
}

static int behavior(float size) {
    if (state.rest >= 11 + durations[LIE_DOWN])
        return SLEEP;
    if (state.rest >= 11)
        return LIE_DOWN;
    if (state.rest >= 3)
        return SIT;
    if (state.speed > size * (state.action == RUN ? 3.8f : 5.2f))
        return RUN;
    if (state.speed > size * .15f)
        return WALK;
    return IDLE;
}

void kin_tick(float dt, float x, float y, int buttons, int size) {
    if (size < 1 || size > 8192 || !(x >= -1e6f && x <= 1e6f && y >= -1e6f && y <= 1e6f))
        return;
    dt = limit(dt, .001f, .16f);
    if (!state.started) {
        state.started = 1;
        state.px = x;
        state.py = y;
        state.facing = state.heading_x = 1;
        state.x = x - size * .65f;
        state.y = y + size * .34f;
    }
    state.transition.progress += dt / (state.action == SIT ? .32f : .12f);
    state.clock += dt;
    if (state.clock > 3600.f)
        state.clock -= 3600.f;
    state.age += dt;
    state.rest += dt;
    state.cooldown -= dt;
    state.shake_time -= dt;
    float dx = x - state.px, dy = y - state.py;
    float distance = length(dx, dy);
    int asleep = state.action == SLEEP || state.action == LIE_DOWN;
    if (distance > (asleep ? 3.f : 0.f) || buttons) {
        if (asleep)
            kin_play(WAKE);
        state.rest = 0;
        state.px = x;
        state.py = y;
        if (distance > 0) {
            state.heading_x = dx / distance;
            state.heading_y = dy / distance;
        }
        shake(dx, dy, (float)size);
    }
    turn(dt);
    state.speed += (distance / dt - state.speed) * dt / (dt + .06f);
    react(buttons, x, y, (float)size);
    if (state.age >= durations[state.action]) {
        state.once = 0;
        if (state.action == LIE_DOWN && state.rest >= 11.f)
            change(SLEEP);
        else
            state.age -= durations[state.action];
    }
    if (!state.once && !(state.action == STRETCH && (buttons & LEFT)))
        change(behavior((float)size));

    // Follow at a small offset to keep the pointer hotspot clear.
    float follow = dt / (dt + .055f);
    state.x += (state.px - size * .65f - state.x) * follow;
    state.y += (state.py + size * .34f - state.y) * follow;
}

float kin_x(void) { return state.x; }
float kin_y(void) { return state.y; }
int kin_action(void) { return state.action; }
int kin_delay(void) {
    if (state.once || state.transition.progress < 1 || state.rest < 1.f)
        return 16;
    if (state.action == SLEEP)
        return 100;
    if (state.action == SIT || state.action == IDLE)
        return 50;
    return 16;
}

static unsigned *render(int size, int pet, int action, float phase, float time, float facing,
                        float look, const Transition *transition) {
    if (size < 1 || size > 512 || (unsigned)pet >= PET_COUNT || (unsigned)action >= ACTION_COUNT)
        return 0;
    for (int i = 0; i < size * size; i++)
        canvas[i] = 0;
    draw_pet(canvas, size, pet, action, phase, time, facing, look, transition);
    return canvas;
}
unsigned *kin_preview(int size, int pet, int action, float phase, float facing, float look) {
    phase = limit(phase, 0, 1);
    return render(size, pet, action, phase, phase * kin_duration(action), limit(facing, -1, 1),
                  limit(look, -1, 1), 0);
}
unsigned *kin_render(int size) {
    return render(size, state.pet, state.action, state.age / durations[state.action], state.clock,
                  state.facing, state.look, state.transition.progress < 1 ? &state.transition : 0);
}

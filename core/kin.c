#include "kin.h"

static const float durations[ACTION_COUNT] = {
    [IDLE] = 3.8f,     [WALK] = .68f,      [RUN] = .42f,      [SIT] = 3.4f,
    [LOADING] = 1.5f,  [LIE_DOWN] = .9f,   [SLEEP] = 3.2f,    [WAKE] = .56f,
    [PAW_LEFT] = .42f, [PAW_RIGHT] = .42f, [PAW_BOTH] = .52f, [SPIN] = 1.25f,
    [PURR] = 1.4f,     [STRETCH] = 1.2f,   [MEOW] = .85f,     [ROLL] = .65f};
static struct {
    Transition transition;
    int started, pet, action, held, once, reversals;
    float x, y, px, py, facing, look, age, clock, rest, speed, press_x, press_y;
    float heading_x, heading_y, vx, vy, bend, scale, pace;
    float shake_time, stroke_x, stroke_y, cooldown;
} state = {.pet = MIDNIGHT};
static unsigned canvas[512 * 512];

static float limit(float v, float lo, float hi) { return v >= lo ? (v > hi ? hi : v) : lo; }

static float length(float x, float y) { return __builtin_sqrtf(x * x + y * y); }

static void change(int action) {
    if (action != state.action) {
        state.transition = (Transition){state.action, limit(kin_phase(), 0, 1), 0};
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
        if (state.action != ROLL)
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
    if (state.rest > 1.3f) {
        state.heading_x = state.heading_x < 0 ? -.4f : .4f;
        state.heading_y = .916515f;
    }
    float u = state.heading_x, v = state.heading_y;
    float dot = x * u + y * v;
    float cross = x * v - y * u;
    float angular = dt / (dt + (state.rest > 1.3f ? .18f : .052f));
    if (dot < 0) {
        float side = cross < 0 ? -1.f : 1.f;
        u = -side * y;
        v = side * x;
    }
    x += (u - x) * angular;
    y += (v - y) * angular;
    float mag = length(x, y);
    // Curvature follows the turn with a delay. The head looks into the
    // turn, and the tail retains its previous bearing for a few frames.
    float rotation = (state.facing * y - state.look * x) / mag;
    float bend = limit(rotation * .06f / dt, -1, 1);
    state.bend += (bend - state.bend) * dt / (dt + .075f);
    state.facing = x / mag;
    state.look = y / mag;
}

// Critically damped step response. Integrating both position and velocity
// lets a change of direction decelerate before reversing.
static float follow(float position, float *velocity, float target, float dt, float decay) {
    float offset = position - target;
    float impulse = (*velocity + 32 * offset) * dt;
    *velocity = (*velocity - 32 * impulse) * decay;
    return target + (offset + impulse) * decay;
}

static int behavior(float size) {
    if (state.rest >= 11 + durations[LIE_DOWN])
        return SLEEP;
    if (state.rest >= 11)
        return LIE_DOWN;
    if (state.rest >= 3)
        return SIT;
    if (state.pace > size * (state.action == RUN ? 2.0f : 2.85f))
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
        state.x = x;
        state.y = y;
    }
    state.scale = size;
    int tapping = state.action >= PAW_LEFT && state.action <= PAW_BOTH;
    float fade = state.action == SIT ? .32f : tapping ? .065f : .14f;
    state.transition.progress += dt / fade;
    if (state.transition.progress < 1 &&
        (state.transition.from == WALK || state.transition.from == RUN)) {
        state.transition.phase += dt / durations[state.transition.from];
        if (state.transition.phase >= 1)
            state.transition.phase -= 1;
    }
    state.clock += dt;
    if (state.clock > 3600.f)
        state.clock -= 3600.f;
    float rate = 1;
    if (!state.once && (state.action == WALK || state.action == RUN))
        rate = state.action == WALK ? limit(state.speed * .68f / (size * .36f), .58f, 1.42f)
                                    : limit(.78f + state.pace / (size * 16), .9f, 1.42f);
    state.age += dt * rate;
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
        shake(dx, dy, (float)size);
    }
    float h = 32 * dt;
    float decay = 1 / (1 + h + .48f * h * h + .235f * h * h * h);
    state.x = follow(state.x, &state.vx, state.px, dt, decay);
    state.y = follow(state.y, &state.vy, state.py, dt, decay);
    state.speed = length(state.vx, state.vy);
    // A reversal cancels the velocity vector briefly. Filter its magnitude
    // separately so a turn cannot restart the gait in mid-stride.
    state.pace += (state.speed - state.pace) * dt / (dt + .047f);
    if (state.speed > size * .15f) {
        state.heading_x = state.vx / state.speed;
        state.heading_y = state.vy / state.speed;
    }
    turn(dt);
    react(buttons, x, y, (float)size);
    if (state.age >= durations[state.action]) {
        state.once = 0;
        if (state.action == LIE_DOWN || state.action == WAKE || state.action == SPIN)
            state.age = durations[state.action];
        else
            state.age -= durations[state.action];
    }
    if (!state.once && !(state.action == STRETCH && (buttons & LEFT))) {
        int next = behavior((float)size);
        if (state.action == LIE_DOWN && state.age >= durations[LIE_DOWN] && state.rest >= 11)
            next = SLEEP;
        change(next);
    }
}

float kin_phase(void) { return state.age / durations[state.action]; }
float kin_time(void) { return state.clock; }
float kin_facing(void) { return state.facing; }
float kin_look(void) { return state.look; }
// Aim the front feet towards the hotspot from either side of the cursor.
float kin_x(void) { return state.x - state.scale * .32f * state.facing; }
float kin_y(void) { return state.y - state.scale * (.37f + .085f * state.look); }
int kin_action(void) { return state.action; }
int kin_delay(void) {
    if (state.once || state.transition.progress < 1 || state.rest < 2.1f)
        return 16;
    if (state.action == SLEEP)
        return 100;
    if (state.action == SIT || state.action == IDLE)
        return 50;
    return 16;
}

static unsigned *render(int size, int pet, int action, float phase, float time, float facing,
                        float look, float period, const Transition *transition) {
    if (size < 1 || size > 512 || (unsigned)pet >= PET_COUNT || (unsigned)action >= ACTION_COUNT)
        return 0;
    for (int i = 0; i < size * size; i++)
        canvas[i] = 0;
    draw_pet(canvas, size, pet, action, phase, time, facing, look, period, period ? 0 : state.bend,
             transition);
    return canvas;
}
unsigned *kin_preview(int size, int pet, int action, float phase, float facing, float look) {
    phase = limit(phase, 0, 1);
    return render(size, pet, action, phase, phase * kin_duration(action), limit(facing, -1, 1),
                  limit(look, -1, 1), kin_duration(action), 0);
}
unsigned *kin_render(int size) {
    return render(size, state.pet, state.action, kin_phase(), state.clock, state.facing, state.look,
                  0, state.transition.progress < 1 ? &state.transition : 0);
}

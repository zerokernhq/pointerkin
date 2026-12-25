#include "kin.h"

// Preview cadence. Live motion interpolates the same poses at the display rate.
static const struct {
    int frames;
    float seconds;
} clips[ACTION_COUNT] = {[IDLE] = {32, 4},         [WALK] = {16, .72f},     [RUN] = {12, .44f},
                         [SIT] = {32, 4},          [LOADING] = {32, 3.2f},  [LIE_DOWN] = {32, 2.1f},
                         [SLEEP] = {32, 3.6f},     [WAKE] = {42, 2.8f},     [PAW_LEFT] = {16, .42f},
                         [PAW_RIGHT] = {16, .42f}, [PAW_BOTH] = {20, .52f}, [SPIN] = {48, 3.6f},
                         [PURR] = {40, 2.6f},      [STRETCH] = {24, 2.8f},  [MEOW] = {28, 1.1f},
                         [ROLL] = {24, .64f}};
static struct {
    Transition transition;
    int started, pet, action, held, once, reversals, reverse, dragging, queued;
    enum { PENDING, READY, EXPIRED } cue;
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
        state.age =
            gait && moving ? state.age * clips[action].seconds / clips[state.action].seconds : 0;
        state.action = action;
        state.queued = 0;
        state.cue = PENDING;
    }
}

int kin_frames(int action) { return (unsigned)action < ACTION_COUNT ? clips[action].frames : 0; }
float kin_duration(int action) {
    return (unsigned)action < ACTION_COUNT ? clips[action].seconds : 0;
}

void kin_play(int action) {
    if ((unsigned)action >= ACTION_COUNT)
        return;
    if (action == state.action && action >= PAW_LEFT && action <= PAW_BOTH && kin_phase() < .58f) {
        state.queued = action;
        return;
    }
    state.queued = 0;
    change(action);
    state.age = 0;
    state.cue = PENDING;
    state.reverse = 0;
    state.rest = action == LIE_DOWN ? 8 : action == SLEEP ? 8 + clips[LIE_DOWN].seconds : 0;
    state.once = action != LIE_DOWN && action != SLEEP;
}

void kin_pet(int pet) {
    if ((unsigned)pet >= PET_COUNT)
        return;
    state.pet = pet;
    state.queued = state.reversals = state.dragging = 0;
    state.stroke_x = state.stroke_y = state.shake_time = 0;
    state.once = 0;
    state.rest = 0;
    change(IDLE);
    state.transition.progress = 1;
}

// Count deliberate reversals, ignoring tiny corrections within a stroke.
static void shake(float dx, float dy, float size) {
    if (state.cooldown > 0 || state.held || state.dragging || length(dx, dy) < 1)
        return;
    // Bound the time between turns, not just between motion samples.
    const float window = .23f;
    if (state.shake_time <= 0) {
        state.reversals = 0;
        state.stroke_x = state.stroke_y = 0;
        state.shake_time = window;
    }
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
        state.shake_time = window;
    }
    state.stroke_x += dx;
    state.stroke_y += dy;
}

static void react(int buttons, float x, float y, float size) {
    int held = buttons & (LEFT | RIGHT | MIDDLE);
    int pressed = held & ~state.held;
    state.held = held;
    state.dragging = (buttons & YARN) != 0;
    if (pressed) {
        state.press_x = x;
        state.press_y = y;
    }
    if (state.dragging) {
        state.once = state.queued = 0;
        if (state.speed > size * 2.5f) {
            change(RUN);
        } else {
            if (state.action != STRETCH) {
                change(STRETCH);
                state.age = clips[STRETCH].seconds * .24f;
            }
            if (kin_phase() > .62f)
                state.age -= clips[STRETCH].seconds * .24f;
        }
    } else if (buttons & WHEEL) {
        if (state.action != ROLL || state.age >= clips[ROLL].seconds) {
            kin_play(ROLL);
            state.reverse = buttons & REVERSE;
        }
    } else if ((pressed & MIDDLE) || (pressed && (held & (LEFT | RIGHT)) == (LEFT | RIGHT)))
        kin_play(PAW_BOTH);
    else if (pressed & LEFT)
        kin_play(PAW_LEFT);
    else if (pressed & RIGHT)
        kin_play(PAW_RIGHT);
    else if (held && state.action >= PAW_LEFT && state.action <= PAW_BOTH &&
             length(x - state.press_x, y - state.press_y) > size * .2f)
        state.once = 0;
}

// Turn along the shorter arc, including a half turn on an exact reversal.
// Normalizing a straight blend alone would snap from left to right at zero.
static void turn(float dt) {
    float x = state.facing, y = state.look;
    float u = state.heading_x, v = state.heading_y;
    float dot = x * u + y * v;
    float cross = x * v - y * u;
    float angular = dt / (dt + .052f);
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

// Hold the current octant an extra few degrees at its boundary.
static void steer(void) {
    float x = state.vx / state.speed, y = state.vy / state.speed;
    if (x * state.heading_x + y * state.heading_y > .89f)
        return;
    float ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    float u = ay > .92388f ? 0 : ax > .92388f ? 1 : .70710678f;
    float v = ax > .92388f ? 0 : ay > .92388f ? 1 : .70710678f;
    state.heading_x = x < 0 ? -u : u;
    state.heading_y = y < 0 ? -v : v;
}

static int behavior(float size) {
    if (state.rest >= 8 + clips[LIE_DOWN].seconds)
        return SLEEP;
    if (state.rest >= 8)
        return LIE_DOWN;
    if (state.rest >= 4)
        return SIT;
    if (state.pace > size * (state.action == RUN ? 2.0f : 2.85f))
        return RUN;
    if (state.speed > size * (state.action == WALK ? .08f : .13f))
        return WALK;
    return IDLE;
}

// A cue is available only on its contact frame, even when the host is muted.
static void update_cue(void) {
    if (state.cue == READY)
        state.cue = EXPIRED;
    if (state.cue != PENDING)
        return;
    float impact = state.action == PAW_BOTH                                  ? .27f
                   : (state.action == PAW_LEFT || state.action == PAW_RIGHT) ? .21f
                                                                             : 0;
    if (state.age >= impact)
        state.cue = READY;
}

void kin_tick(float dt, float x, float y, int buttons, int size) {
    if (size < 1 || size > 8192 || !(x >= -1e6f && x <= 1e6f && y >= -1e6f && y <= 1e6f))
        return;
    dt = limit(dt, .001f, .16f);
    if (!state.started) {
        state.started = 1;
        state.px = x;
        state.py = y;
        state.facing = state.heading_x = -.42f;
        state.look = state.heading_y = .907524f;
        state.x = x;
        state.y = y;
    }
    state.scale = size;
    int tapping = state.action >= PAW_LEFT && state.action <= PAW_BOTH;
    float fade = state.action == SIT ? .32f : tapping ? .065f : .14f;
    state.transition.progress += dt / fade;
    if (state.transition.progress < 1 &&
        (state.transition.from == WALK || state.transition.from == RUN)) {
        state.transition.phase += dt / clips[state.transition.from].seconds;
        if (state.transition.phase >= 1)
            state.transition.phase -= 1;
    }
    state.clock += dt;
    if (state.clock > 3600.f)
        state.clock -= 3600.f;
    float rate = 1;
    if (!state.once && (state.action == WALK || state.action == RUN))
        rate = state.action == WALK
                   ? limit(state.speed * clips[WALK].seconds / (size * .36f), .58f, 1.42f)
                   : limit(.78f + state.pace / (size * 16), .9f, 1.42f);
    if (state.action == WAKE && state.speed > size * .5f)
        rate = 7;
    state.age += dt * rate;
    state.rest += dt;
    state.cooldown -= dt;
    state.shake_time -= dt;
    float dx = x - state.px, dy = y - state.py;
    float distance = length(dx, dy);
    int asleep = state.action == SLEEP || state.action == LIE_DOWN;
    if (distance > (asleep ? 3.f : 1.5f) || buttons) {
        if (asleep)
            kin_play(WAKE);
        else if (state.action == SIT || state.action == LOADING ||
                 (distance > size * .04f &&
                  (state.action == MEOW ||
                   ((state.action == SPIN || state.action == PURR) && state.age > .32f))))
            state.once = 0;
        state.rest = 0;
        state.px = x;
        state.py = y;
        if (!(buttons & YARN))
            shake(dx, dy, (float)size);
    }
    float h = 32 * dt;
    float decay = 1 / (1 + h + .48f * h * h + .235f * h * h * h);
    // A tumble carries the body over the shoulder. Keep the original heading
    // through the landing, then walk back to the pointer.
    float target = state.px;
    if (state.action == ROLL) {
        float u = limit((kin_phase() - .08f) * 1.48f, 0, 1);
        target += kin_roll_sign() * size * .68f * u * u * (3 - 2 * u);
    }
    state.x = follow(state.x, &state.vx, target, dt, decay);
    state.y = follow(state.y, &state.vy, state.py, dt, decay);
    state.speed = length(state.vx, state.vy);
    // A reversal cancels the velocity vector briefly. Filter its magnitude
    // separately so a turn cannot restart the gait in mid-stride.
    state.pace += (state.speed - state.pace) * dt / (dt + .047f);
    if (state.speed > size * .10f && state.action != ROLL)
        steer();
    turn(dt);
    react(buttons, x, y, (float)size);
    if (state.queued && kin_phase() >= .70f)
        kin_play(state.queued);
    if (state.age >= clips[state.action].seconds) {
        state.once = 0;
        if (state.action == LIE_DOWN || state.action == WAKE || state.action == SPIN)
            state.age = clips[state.action].seconds;
        else
            state.age -= clips[state.action].seconds;
    }
    if (!state.once && !state.dragging) {
        int next = behavior((float)size);
        if (state.action == LIE_DOWN && state.age >= clips[LIE_DOWN].seconds && state.rest >= 8)
            next = SLEEP;
        change(next);
    }
    update_cue();
}

float kin_phase(void) { return state.age / clips[state.action].seconds; }
float kin_time(void) { return state.clock; }
float kin_facing(void) { return state.facing; }
float kin_look(void) { return state.look; }
// Aim the front feet towards the hotspot from either side of the cursor.
float kin_x(void) { return state.x - state.scale * .32f * state.facing; }
float kin_y(void) { return state.y - state.scale * (.37f + .085f * state.look); }
int kin_action(void) { return state.action; }
int kin_roll_sign(void) { return state.reverse ? -1 : 1; }

const unsigned char *kin_sound(void) {
    if (state.cue != READY)
        return 0;
    state.cue = EXPIRED;
    return synthesize(state.action, state.pet);
}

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
             transition, period ? 1 : kin_roll_sign());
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

#include "kin.h"
#include <assert.h>
#include <stdio.h>

static void idle(int seconds, float x) {
    for (int i = 0; i < seconds * 60; i++)
        kin_tick(1.f / 60, x, 100, 0, 80);
}

int main(void) {
    kin_tick(0, 200, 100, 0, 80);
    idle(2, 200);
    assert(kin_action() == IDLE);
    assert(kin_x() != 200);
    idle(3, 200);
    assert(kin_action() == SIT);
    idle(10, 200);
    assert(kin_action() == SLEEP && kin_delay() >= 80);
    kin_tick(.016f, 202, 100, 0, 80);
    assert(kin_action() == SLEEP);
    kin_tick(.016f, 280, 100, 0, 80);
    assert(kin_action() == WAKE && kin_delay() < 20);
    idle(2, 280);
    kin_tick(.016f, 280, 100, LEFT, 80);
    assert(kin_action() == PAW_LEFT);
    kin_tick(.016f, 320, 100, LEFT, 80);
    assert(kin_action() == STRETCH);
    kin_tick(.016f, 320, 100, 0, 80);
    kin_tick(.016f, 320, 100, RIGHT, 80);
    assert(kin_action() == PAW_RIGHT);
    kin_tick(.016f, 320, 100, MIDDLE, 80);
    assert(kin_action() == PAW_BOTH);
    kin_tick(.016f, 320, 100, WHEEL, 80);
    assert(kin_action() == ROLL);
    idle(2, 320);
    for (int i = 1; i <= 60; i++)
        kin_tick(1.f / 60, 320 + 2 * i, 100, 0, 80);
    assert(kin_action() == WALK);
    for (int i = 1; i <= 60; i++)
        kin_tick(1.f / 60, 440 + 14 * i, 100, 0, 80);
    assert(kin_action() == RUN);
    assert(kin_x() > 1050 && kin_x() < 1280);
    idle(2, 1280);
    for (int i = 0; i < 8; i++)
        kin_tick(.06f, i % 2 ? 1280 : 1150, 100, 0, 80);
    assert(kin_action() == SPIN);
    idle(3, 1280);
    for (int i = 0; i < 8; i++)
        kin_tick(.1f, i % 2 ? 1280 : 1240, 100, 0, 80);
    assert(kin_action() == PURR);
    kin_play(MEOW);
    kin_play(-1);
    assert(kin_action() == MEOW);
    assert(!kin_render(513) && !kin_render(0));
    assert(!kin_preview(96, PET_COUNT, RUN, 0, 0, 0));
    assert(!kin_preview(96, DOG, ACTION_COUNT, 0, 0, 0));
    puts("behavior checks passed");
}

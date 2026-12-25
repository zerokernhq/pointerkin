#include "kin.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void idle(int seconds, float x) {
    for (int i = 0; i < seconds * 60; i++)
        kin_tick(1.f / 60, x, 100, 0, 80);
}

static void check_sounds(void) {
    const int actions[] = {PAW_LEFT, PAW_RIGHT, PAW_BOTH, SPIN, PURR, STRETCH, MEOW, ROLL};
    assert(!synthesize(IDLE, MIDNIGHT));
    for (unsigned i = 0; i < sizeof actions / sizeof *actions; i++) {
        const unsigned char *wave = synthesize(actions[i], GINGER);
        assert(wave && !memcmp(wave, "RIFF", 4) && !memcmp(wave + 8, "WAVE", 4));
        assert(wave[22] == 1 && wave[34] == 16 && (wave[24] + 256 * wave[25]) == 22050);
        int bytes = wave[40] + (wave[41] << 8) + (wave[42] << 16);
        assert(bytes > 0 && bytes <= 22050 * 5 && !(bytes & 1));
        int peak = 0;
        for (int j = 44; j < 44 + bytes; j += 2) {
            int sample = wave[j] + (wave[j + 1] << 8);
            if (sample > 32767)
                sample = 65536 - sample;
            if (sample > peak)
                peak = sample;
        }
        assert(peak > 500 && peak < 30000);
    }
}

int main(void) {
    check_sounds();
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
    float resting = kin_facing();
    for (int i = 0; i < 6; i++)
        kin_tick(1.f / 60, 280, 100, LEFT, 80);
    assert(kin_facing() - resting < .02f && resting - kin_facing() < .02f);
    kin_tick(.016f, 320, 100, LEFT, 80);
    assert(kin_action() == WALK || kin_action() == RUN);
    kin_tick(.016f, 320, 100, YARN, 80);
    for (int i = 0; i < 100; i++)
        kin_tick(.016f, 320, 100, YARN, 80);
    assert(kin_phase() >= .48f && kin_phase() <= .52f);
    assert(kin_action() == STRETCH);
    kin_tick(.016f, 320, 100, 0, 80);
    kin_tick(.016f, 320, 100, RIGHT, 80);
    assert(kin_action() == PAW_RIGHT);
    kin_tick(.016f, 320, 100, MIDDLE, 80);
    assert(kin_action() == PAW_BOTH);
    kin_tick(.016f, 320, 100, WHEEL, 80);
    assert(kin_action() == ROLL);
    for (int i = 0; i < 32; i++)
        kin_tick(1.f / 60, 320, 100, WHEEL, 80);
    assert(kin_action() == ROLL && kin_phase() > .8f);
    idle(1, 320);
    assert(kin_action() == IDLE);
    kin_tick(.016f, 320, 100, WHEEL | REVERSE, 80);
    assert(kin_roll_sign() == -1);
    float start = kin_x();
    for (int i = 0; i < 30; i++)
        kin_tick(.016f, 320, 100, 0, 80);
    assert(kin_x() < start - 25);
    idle(1, 320);
    kin_tick(.016f, 320, 100, LEFT | RIGHT, 80);
    assert(kin_action() == PAW_BOTH && !kin_sound());
    int hits = 0;
    for (int i = 0; i < 36; i++) {
        kin_tick(1.f / 60, 320, 100, 0, 80);
        if (kin_sound()) {
            assert(i >= 12 && i <= 20);
            hits++;
        }
    }
    assert(hits == 1);
    idle(2, 320);
    for (int i = 1; i <= 60; i++)
        kin_tick(1.f / 60, 320 + 2 * i, 100, 0, 80);
    assert(kin_action() == WALK);
    for (int i = 1; i <= 60; i++)
        kin_tick(1.f / 60, 440 + 14 * i, 100, 0, 80);
    assert(kin_action() == RUN);
    assert(kin_x() > 1050 && kin_x() < 1280);
    float before = kin_x();
    kin_tick(1.f / 60, 1266, 100, 0, 80);
    assert(kin_x() > before && kin_facing() > .9f);
    // Reverse without slipping into a walk between the two running strides.
    for (int i = 2; i <= 24; i++) {
        kin_tick(1.f / 60, 1280 - 14 * i, 100, 0, 80);
        assert(kin_action() == RUN);
    }
    assert(kin_facing() < -.98f);
    idle(1, 944);
    assert(kin_x() > 944 && kin_y() < 100);
    for (int i = 1; i <= 30; i++)
        kin_tick(1.f / 60, 944, 100 - i * 3, 0, 80);
    assert(kin_x() > 938 && kin_x() < 950);
    assert(kin_look() < -.98f);
    kin_tick(.016f, 1280, 100, 0, 80);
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
    assert(!kin_preview(96, GINGER, ACTION_COUNT, 0, 0, 0));
    puts("behavior checks passed");
}

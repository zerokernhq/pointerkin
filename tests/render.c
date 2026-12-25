#include "kin.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { size = 72 };
static unsigned saved[size * size];
static const float directions[8][2] = {{1, 0},  {.707f, .707f},   {0, 1},  {-.707f, .707f},
                                       {-1, 0}, {-.707f, -.707f}, {0, -1}, {.707f, -.707f}};

// Keep both pupils visible at the smallest desktop size. A thin ring
// around a coat-colored center can disappear entirely when rasterized.
static void check_pupils(int pet) {
    enum { small = 48 };
    unsigned *p = kin_preview(small, pet, IDLE, 0, 0, 1);
    int dark[2] = {0};
    for (int y = 21; y < 27; y++) {
        for (int x = 17; x < 31; x++) {
            unsigned pixel = p[y * small + x];
            unsigned red = pixel & 255, green = (pixel >> 8) & 255, blue = (pixel >> 16) & 255;
            if ((pixel >> 24) > 180 && red < 100 && green < 100 && blue < 110)
                dark[x >= small / 2]++;
        }
    }
    assert(dark[0] >= 2 && dark[1] >= 2);
}

// At normal cursor size the mouth and whiskers must contrast with the fur.
static void check_muzzle(int pet) {
    unsigned *p = kin_preview(size, pet, IDLE, 0, 0, 1);
    int left = 0, middle = 0, right = 0;
    for (int y = 40; y < 44; y++) {
        for (int x = 25; x < 47; x++) {
            unsigned red = p[y * size + x] & 255;
            // The fox has cream cheek patches instead of whiskers.
            if (pet == FOX && (x <= 28 || x >= 43)) {
                unsigned green = (p[y * size + x] >> 8) & 255;
                left += x <= 28 && green > 185;
                right += x >= 43 && green > 185;
            } else if (pet == MIDNIGHT ? red > 100 : red < 130) {
                left += x <= 28;
                middle += x >= 33 && x <= 38;
                right += x >= 43;
            }
        }
    }
    assert(left && middle && right);
}

static void check_seal_points(void) {
    // The dark ear tips should leave a cream crown when Chai looks away.
    const unsigned *p = kin_preview(100, SEAL, IDLE, 0, 0, -1);
    int cream = 0;
    for (int x = 40; x < 60; x++)
        cream += p[28 * 100 + x] == 0xffb2ddf9;
    assert(cream >= 16);
}

static void check_profile(void) {
    // The pink nose belongs at the leading edge of the muzzle in both profiles.
    for (int side = -1; side <= 1; side += 2) {
        const unsigned *p = kin_preview(200, MIDNIGHT, IDLE, 0, side, 0);
        int pink = 0;
        for (int y = 91; y < 104; y++) {
            for (int x = 164; x < 172; x++) {
                unsigned pixel = p[200 * y + (side > 0 ? x : 199 - x)];
                pink += (pixel & 255) > 205 && ((pixel >> 8) & 255) < 180;
            }
        }
        assert(pink >= 3);
    }
}

// Measure the connected body at the centerline, excluding the translucent shadow.
static int width_at(const unsigned *row, int pet) {
    int l = 50, r = 50;
    while (l > 0 && row[l - 1] >> 31)
        l--;
    // The fox's brush fans out to the right. Measure its unobstructed flank.
    if (pet == FOX)
        return 2 * (50 - l);
    while (r < 100 && row[r] >> 31)
        r++;
    return r - l;
}

static void check_sitting_shape(int pet) {
    const unsigned *p = kin_preview(100, pet, SIT, 0, 0, 1);
    int shoulders = width_at(p + 58 * 100, pet);
    int haunches = width_at(p + 68 * 100, pet);
    assert(shoulders > 20 && haunches >= shoulders + 4);
}

// The fox's white brush must be visible beyond the rump in profile.
static void check_brush(void) {
    unsigned *p = kin_preview(100, FOX, SIT, .3f, 1, 0);
    int cream = 0;
    for (int y = 62; y < 85; y++)
        for (int x = 3; x < 25; x++) {
            unsigned pixel = p[y * 100 + x];
            cream += (pixel >> 24) == 255 && (pixel & 0xffffff) == 0xd6f1ff;
        }
    assert(cream >= 12);
}

// Standing in profile, the belly clears the ground between the two pairs of legs.
static void check_fox_stance(void) {
    for (int side = -1; side <= 1; side += 2) {
        const unsigned *p = kin_preview(100, FOX, IDLE, 0, side, 0);
        for (int y = 67; y < 76; y++) {
            int gap = 0;
            for (int x = 43; x < 59; x++)
                gap += !(p[100 * y + (side > 0 ? x : 99 - x)] >> 31);
            assert(gap >= 12);
        }
    }
}

static void check_fox_gaits(void) {
    int airborne = 0;
    for (int i = 0; i < 24; i++) {
        float phase = i / 24.f;
        // The walking brush trails low behind the hips, clear of the ears.
        unsigned *pixels = kin_preview(100, FOX, WALK, phase, 1, 0);
        int tip = 0;
        for (int y = 48; y < 82; y++)
            for (int x = 1; x < 20; x++)
                tip += pixels[y * 100 + x] == 0xffd6f1ff;
        assert(tip >= 8);
        // A walking fox keeps a paw on the ground. The gallop has a flight phase.
        for (int action = WALK; action <= RUN; action++) {
            pixels = kin_preview(100, FOX, action, phase, 1, 0);
            int contact = 0;
            for (int y = 77; y < 85; y++)
                for (int x = 20; x < 92; x++)
                    contact += pixels[y * 100 + x] == 0xff292b51;
            if (action == WALK)
                assert(contact);
            else
                airborne += !contact;
        }
    }
    assert(airborne >= 3 && airborne <= 14);
}

// Midway between compass directions the outer ear swings widest during the fall.
static void check_fox_fall(void) {
    for (int side = -1; side <= 1; side += 2) {
        const unsigned *p = kin_preview(48, FOX, SPIN, .75f, .195f * side, -.981f * side);
        for (int y = 0; y < 48; y++)
            assert(!((p[y * 48] | p[y * 48 + 47]) >> 31));
    }
}

int main(void) {
    check_profile();
    check_seal_points();
    check_fox_fall();
    check_fox_stance();
    check_fox_gaits();
    check_brush();
    for (int pet = 0; pet < PET_COUNT; pet++) {
        check_sitting_shape(pet);
        check_muzzle(pet);
    }
    for (int pet = 0; pet < PET_COUNT; pet++)
        check_pupils(pet);
    for (int pet = 0; pet < PET_COUNT; pet++) {
        for (int action = 0; action < ACTION_COUNT; action++) {
            int changed = 0;
            for (int dir = 0; dir < 8; dir++) {
                for (int step = 0; step < kin_frames(action); step++) {
                    unsigned *p = kin_preview(size, pet, action, (float)step / kin_frames(action),
                                              directions[dir][0], directions[dir][1]);
                    assert(p);
                    if (!step)
                        memcpy(saved, p, sizeof saved);
                    else if (memcmp(saved, p, sizeof saved))
                        changed++;
                    int body = 0;
                    for (int i = 0; i < size * size; i++)
                        body += (p[i] >> 24) > 128;
                    assert(body > 220 && body < size * size * 3 / 4);
                    for (int j = 0; j < size; j++) {
                        unsigned border =
                            p[j] | p[size * (size - 1) + j] | p[j * size] | p[(j + 1) * size - 1];
                        assert(!(border >> 31));
                    }
                }
            }
            if (!changed)
                fprintf(stderr, "Static pose for pet %d action %d\n", pet, action);
            assert(changed);
        }
    }
    // Count silhouette pixels crossing half opacity at the loop seam.
    const int loops[] = {IDLE, WALK, RUN, SIT, SLEEP, LOADING};
    for (int pet = 0; pet < PET_COUNT; pet++) {
        for (unsigned i = 0; i < sizeof loops / sizeof *loops; i++) {
            memcpy(saved, kin_preview(size, pet, loops[i], 0, .8f, .6f), sizeof saved);
            unsigned *end = kin_preview(size, pet, loops[i], .99999f, .8f, .6f);
            int changed = 0;
            for (int j = 0; j < size * size; j++)
                changed += ((saved[j] ^ end[j]) >> 31);
            assert(changed < 15);
        }
    }
    // A tap should stay facing the pointer, including in a rear view.
    for (int i = 0; i <= 24; i++) {
        unsigned *p = kin_preview(size, MIDNIGHT, PAW_LEFT, i / 24.f, 0, -1);
        for (int j = 0; j < size * size; j++) {
            // A flash of amber eyes means the head flipped to face the viewer.
            unsigned red = p[j] & 255, green = (p[j] >> 8) & 255, blue = (p[j] >> 16) & 255;
            assert(!(red > 220 && green > 160 && blue < 120));
        }
    }
    // A sitting transition should ease into the pose rather than jump at the timer boundary.
    kin_pet(MIDNIGHT);
    kin_tick(.016f, 150, 140, 0, size);
    for (int i = 0; i < 270; i++) {
        memcpy(saved, kin_render(size), sizeof saved);
        int before = kin_action();
        kin_tick(1.f / 60, 150, 140, 0, size);
        if (before == IDLE && kin_action() == SIT) {
            unsigned *p = kin_render(size);
            int changed = 0;
            for (int j = 0; j < size * size; j++)
                changed += ((p[j] ^ saved[j]) >> 31);
            assert(changed < 100);
            break;
        }
        assert(i < 269);
    }
    assert(kin_render(512));
    puts("render checks passed for all pets, actions and directions");
}

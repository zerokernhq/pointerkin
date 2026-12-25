#include "kin.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { size = 72 };
static unsigned saved[size * size];
static const float directions[8][2] = {{1, 0},  {.707f, .707f},   {0, 1},  {-.707f, .707f},
                                       {-1, 0}, {-.707f, -.707f}, {0, -1}, {.707f, -.707f}};

int main(void) {
    for (int pet = 0; pet < PET_COUNT; pet++) {
        for (int action = 0; action < ACTION_COUNT; action++) {
            int changed = 0;
            for (int dir = 0; dir < 8; dir++) {
                for (int step = 0; step < 6; step++) {
                    unsigned *p = kin_preview(size, pet, action, step / 6.f, directions[dir][0],
                                              directions[dir][1]);
                    assert(p);
                    if (!step)
                        memcpy(saved, p, sizeof saved);
                    else if (memcmp(saved, p, sizeof saved))
                        changed++;
                    int body = 0;
                    for (int i = 0; i < size * size; i++)
                        body += (p[i] >> 24) > 128;
                    assert(body > 220 && body < size * size * 3 / 4);
                    assert(!p[0] && !p[size * size - 1]);
                }
            }
            if (!changed)
                fprintf(stderr, "Static pose for pet %d action %d\n", pet, action);
            assert(changed);
        }
    }
    assert(kin_render(512));
    puts("render checks passed for all pets, actions and directions");
}

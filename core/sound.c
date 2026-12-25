// Short, on-demand effects. No samples, audio thread or libm needed by WebAssembly.
#include "kin.h"

enum { RATE = 22050, HEADER = 44 };
static const int ms[ACTION_COUNT] = {
    [PAW_LEFT] = 170, [PAW_RIGHT] = 170, [PAW_BOTH] = 235, [ROLL] = 640,
    [PURR] = 2150,    [MEOW] = 815,      [SPIN] = 1710,    [STRETCH] = 370};
_Alignas(4) static unsigned char wav[HEADER + RATE * 5];
// Mono PCM with a 16-byte format chunk and no metadata.
static const unsigned char header[HEADER] = "RIFF....WAVEfmt "
                                            "\x10\0\0\0"
                                            "\1\0\1\0"
                                            "........"
                                            "\2\0\x10\0"
                                            "data";

static void write32(int at, int n) {
    for (int i = 0; i < 4; i++)
        wav[at + i] = (n >> (i * 8)) & 255;
}

// Approximate a sine in cycles with a corrected parabola.
static float sine(float x) {
    x -= (int)x;
    if (x > .5f)
        x -= 1;
    float y = 8 * x * (1 - 2 * __builtin_fabsf(x));
    return y * (.775f + .225f * __builtin_fabsf(y));
}

static float fade(float u) {
    if (u < 0)
        return 0;
    if (u > 1)
        return 1;
    return u * u * (3 - 2 * u);
}

const unsigned char *synthesize(int action, int pet) {
    if ((unsigned)action >= ACTION_COUNT || !ms[action])
        return 0;
    int n = RATE * ms[action] / 1000;
    for (int j = 0; j < HEADER; j++)
        wav[j] = header[j];
    write32(4, 36 + 2 * n);
    write32(24, RATE);
    write32(28, 2 * RATE);
    write32(40, 2 * n);
    float low = 0, air = 0, phase = 0;
    unsigned seed = 127 + action;
    for (int i = 0; i < n; i++) {
        float t = (float)i / RATE, u = (float)i / n;
        seed = seed * 1664525u + 1013904223u;
        float noise = (int)(seed >> 16) / 32768.f - 1;
        low += .064f * (noise - low);
        air += .38f * (noise - air);
        float sample;
        if (action == MEOW && pet == FOX) {
            // Two short rising yips with a gap instead of the sustained vowel.
            float v = u < .49f ? u : u - .49f;
            phase += (535 + 430 * fade(v * 9) - 345 * fade((v - .14f) * 5) + 54 * low) / RATE;
            sample = (.42f * sine(phase) + .14f * sine(2 * phase) + .15f * air) * fade(v * 32) *
                     fade((.35f - v) * 5);
        } else if (action == MEOW) {
            // Voice opens from a nasal hum into a brighter vowel and slides down.
            float open = fade((u - .13f) * 5) * fade((.93f - u) * 2.6f);
            float hz = 410 + 275 * fade(4 * u) - 358 * fade(1.56f * (u - .29f)) + 9 * sine(t * 17) +
                       17 * low;
            phase += hz * (pet == GINGER ? 1.09f : .96f) / RATE;
            sample = (.32f * sine(phase) + (.06f + .22f * open) * sine(2 * phase) +
                      .14f * open * sine(3 * phase) + .055f * sine(4 * phase) + air * .05f) *
                     fade(u * 9) * fade(3 * (1 - u)) * (.3f + .7f * open);
        } else if (action == PURR) {
            phase += (25 + 1.3f * sine(1.7f * t) + 2 * low) / RATE;
            float rumble = .5f + .5f * sine(phase);
            sample = (low + .1f * sine(4 * phase) + .04f * sine(6 * phase) + .05f * air) *
                     (.18f + .82f * rumble * rumble) * (.77f + .23f * sine(.92f * t)) *
                     fade(u * 13) * fade((1 - u) * 7);
        } else if (action == ROLL || action == SPIN) {
            float sweep = sine(.5f * u);
            float flutter = sine((action == ROLL ? 2 : 4) * u);
            sample = (.58f * low + .08f * air) * sweep * (.72f + .28f * flutter);
            if (action == SPIN)
                sample += .11f * sweep * sine(t * (560 - 176 * t) + .6f * flutter);
            float hit = u - .79f;
            if (hit > 0)
                sample += .28f * sine(95 * t) * fade(hit * 70) * fade(1 - 6 * hit);
        } else if (action == STRETCH) {
            sample = (.27f * low + .09f * air) * sine(.5f * u);
        } else {
            float pitch = action == PAW_BOTH ? 135 : action == PAW_LEFT ? 196 : 218;
            float decay = (1 - u) * (1 - u);
            sample = (.52f * sine(t * pitch * (1 - .29f * u)) + .37f * air + .16f * noise) * decay *
                     decay * fade(t * 650);
        }
        int pcm = (int)(sample * 15900);
        wav[HEADER + 2 * i] = pcm & 255;
        wav[HEADER + 2 * i + 1] = (pcm >> 8) & 255;
    }
    return wav;
}

#ifndef POINTERKIN_H
#define POINTERKIN_H

enum Pet { GINGER, MIDNIGHT, SNOW, BLUE, SEAL, FOX, PET_COUNT };
enum Action {
    IDLE,
    WALK,
    RUN,
    SIT,
    LOADING,
    LIE_DOWN,
    SLEEP,
    WAKE,
    PAW_LEFT,
    PAW_RIGHT,
    PAW_BOTH,
    SPIN,
    PURR,
    STRETCH,
    MEOW,
    ROLL,
    ACTION_COUNT
};
enum Input { LEFT = 1, RIGHT = 2, MIDDLE = 4, WHEEL = 8, REVERSE = 16 };

typedef struct {
    int from;
    float phase, progress;
} Transition;

void draw_pet(unsigned *pixels, int size, int pet, int action, float phase, float time,
              float facing, float look, float period, float bend, const Transition *transition,
              int roll_sign);

// One instance per process. Coordinates and size in the same units.
void kin_pet(int pet);
void kin_play(int action);
void kin_tick(float dt, float x, float y, int buttons, int size);
float kin_phase(void);
float kin_time(void);
float kin_facing(void);
float kin_look(void);
float kin_x(void);
float kin_y(void);
int kin_action(void);
int kin_roll_sign(void);
// Poll after each tick when unmuted. A new cue is a mono 22050 Hz PCM16 WAV.
const unsigned char *kin_sound(void);
const unsigned char *synthesize(int action, int pet);
int kin_delay(void);
float kin_duration(int action);
int kin_frames(int action);
unsigned *kin_render(int size);
unsigned *kin_preview(int size, int pet, int action, float phase, float facing, float look);

#endif

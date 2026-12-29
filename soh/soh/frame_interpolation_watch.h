#ifndef FRAME_INTERPOLATION_WATCH_H
#define FRAME_INTERPOLATION_WATCH_H

#include "libultraship/libultra.h"

// One matrix's tilt on every frame actually drawn, the in-between ones included (`boat sway`). A caller names the
// matrix again each tick, straight after MATRIX_NEWMTX; unnamed, nothing is recorded that tick.

#define FRAME_INTERPOLATION_WATCH_FRAMES 1024

typedef struct FrameInterpolationWatch {
    int32_t frames; // drawn frames held, at most FRAME_INTERPOLATION_WATCH_FRAMES
    int32_t still;  // of them, how many drew exactly the frame before's tilt
    int32_t levels; // how many different tilts were drawn
    float maxStep;  // the most the point rose or fell between two drawn frames, world units
    float range;    // from its lowest to its highest
} FrameInterpolationWatch;

#ifdef __cplusplus
extern "C" {
#endif

// `along` is the point's distance from the model's origin on its z axis. Its rise is what the tilt alone gives it.
void FrameInterpolation_WatchTilt(const Mtx* mtx, float along);

// The light on the watched matrix, frame by frame (`boat shade`, sturdy-bassoon#360): the lights a frame's draw read
// and the tilt it was drawn at. Named each tick beside WatchTilt; the group must live until the tick's frames are
// drawn. Nothing is recorded until the first WatchShadeReset.
#define FRAME_INTERPOLATION_SHADE_FRAMES 4096
#define FRAME_INTERPOLATION_SHADE_LIGHTS 7

typedef struct FrameInterpolationShadeLight {
    float color[3]; // 0..255
    float dir[3];
} FrameInterpolationShadeLight;

typedef struct FrameInterpolationShade {
    uint32_t tick;    // the game tick the frame was drawn for
    float axes[3][3]; // the model's x, y and z in the world
    float ambient[3];
    int32_t numLights; // the scene's two directional lights last, any point lights before them
    FrameInterpolationShadeLight lights[FRAME_INTERPOLATION_SHADE_LIGHTS];
} FrameInterpolationShade;

struct Lights;
void FrameInterpolation_WatchShade(const struct Lights* lights, uint32_t tick);
void FrameInterpolation_WatchShadeReset(void);
// The frames held, oldest first; returns how many were written.
int32_t FrameInterpolation_WatchShadeGet(FrameInterpolationShade* out, int32_t max);
void FrameInterpolation_WatchReset(void);
void FrameInterpolation_WatchGet(FrameInterpolationWatch* out);

#ifdef __cplusplus
}
#endif

#endif

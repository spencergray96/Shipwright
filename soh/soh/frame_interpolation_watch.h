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
void FrameInterpolation_WatchReset(void);
void FrameInterpolation_WatchGet(FrameInterpolationWatch* out);

#ifdef __cplusplus
}
#endif

#endif

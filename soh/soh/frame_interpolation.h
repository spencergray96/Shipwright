#pragma once

#include "include/z64math.h"

#ifdef __cplusplus

#include <unordered_map>

std::unordered_map<Mtx*, MtxF> FrameInterpolation_Interpolate(float step);

// SOH [sturdy-bassoon#330] Wall time spent inside FrameInterpolation_Interpolate since launch, and its calls.
// The perf marker's fi_ms: the interpreter's sub_ms starts after this work, and ms= stops at the fps cap.
void FrameInterpolation_PerfGet(double* totalMs, uint64_t* calls);

// SOH [sturdy-bassoon#331] The palettes of the frame FrameInterpolation_Interpolate last built, sorted by dest: one
// a run recorded with FrameInterpolation_RecordPalette in both ticks. Valid until the next call or the next tick.
namespace Fast {
struct MtxPalette;
}
const Fast::MtxPalette* FrameInterpolation_Palettes(size_t* count);

// SOH [sturdy-bassoon#335] The tick's own palettes, for its last rendered frame, which draws the tick's matrices: each
// at t = 1 under the matrix it was built under, sorted by dest. Ask only once the tick has stopped recording (a
// palette recorded after the first ask would move the floats under it); valid until the next tick records. A skinned NPC
// (libultraship StaticMeshCache.h) draws from them there, and any matrix nobody wrote (FrameInterpolation_PaletteRoom)
// is worked out from them.
const Fast::MtxPalette* FrameInterpolation_TickPalettes(size_t* count);
// Which set of poses a frame's palettes read, for the interpreter's mMtxPaletteSetId: one for the tick's interpolated
// frames, another for its last frame (tickFrame), new every tick.
uint64_t FrameInterpolation_PaletteSetId(bool tickFrame);
// Whether the tick's palettes are there for its last frame's skinned NPCs: not at 20 fps, where nothing is recorded
// and every NPC is interpreted.
bool FrameInterpolation_TickRecorded(void);

// SOH [sturdy-bassoon#342] The addresses FrameInterpolation_PaletteRoom hands out, for the interpreter's mMtxRuns.
void FrameInterpolation_PaletteRoomRange(uintptr_t* begin, uintptr_t* end);
struct FrameInterpolationPaletteStats {
    uint32_t runs;      // palettes recorded by the last tick
    uint32_t slots;     // their matrices
    uint32_t unwritten; // of the runs, those with room of PaletteRoom's: nothing was written for them
    uint32_t room;      // the matrices PaletteRoom can hand out in one tick
};
void FrameInterpolation_GetPaletteStats(FrameInterpolationPaletteStats* out);
// A smaller room, to test what happens past it; 0 its own size. Session only.
void FrameInterpolation_SetPaletteRoom(uint32_t slots);

// #region SOH [sturdy-bassoon#254] The shadow probe, for `lights shadowinterp`. Between two 20 Hz ticks
// the interpolated frames replace each matrix with a lerp of the two ticks' recordings; for each matrix
// recorded inside RecordProbeBegin/End (one actor's shadowDraw: Link's, or the first actor of the id set by
// FrameInterpolation_SetProbeActor), the probe compares every in-between frame's replacement with the
// matrix the tick itself drew. One entry a tick that recorded any; none at 20 fps, where nothing is
// interpolated.
struct FrameInterpolationProbeTick {
    u32 frame;      // state.frames of the tick
    s16 id;         // the probed actor's id
    s16 yaw;        // its shape.rot.y as it drew
    s32 matrices;   // matrices probed
    s32 worldSpace; // of them, recorded in world space (FrameInterpolation_RecordWorldSpaceBegin)
    s32 frames;     // interpolated frames drawn between the last tick and this one
    s32 measured;   // matrix-frames compared (an in-between frame with no replacement for one is skipped)
    f32 minSize;    // the smallest in-between size against the drawn one (1 = unchanged); see probe_measure
    f32 minCos;     // the smallest cosine between an in-between long axis and the drawn one (-1 = reversed)
    f32 maxSlide;   // the most an in-between shadow's floor offset from the actor differs from the tick's
    f32 maxJump;    // the furthest an in-between frame drew the actor from where the tick drew it
};

// Oldest first, at most `max`; returns the count.
int FrameInterpolation_GetProbeRecord(FrameInterpolationProbeTick* out, int max);
void FrameInterpolation_ClearProbeRecord(void);
// #endregion

// #region SOH [sturdy-bassoon#347] How a tick's recording is held (`agenttest firec`). Every launch holds it in flat
// arrays that are reused from tick to tick, and works out once a tick which old op each new one pairs with. The other
// two are for tests, and last for the session.
enum FrameInterpolationRecordMode {
    FRAME_INTERPOLATION_RECORD_TREE, // a tree of maps, built anew every tick: the control
    FRAME_INTERPOLATION_RECORD_FLAT, // the arrays, the default
    FRAME_INTERPOLATION_RECORD_BOTH, // draws from the arrays and compares every interpolated frame with the tree's
};
// From the next tick, whose own frames then draw as recorded, not blended. Also zeroes the counts below.
void FrameInterpolation_SetRecordMode(FrameInterpolationRecordMode mode);

struct FrameInterpolationRecordStats {
    FrameInterpolationRecordMode mode; // as asked for: in force from the tick after
    uint32_t ops;      // recorded by the last tick, opened children not counted
    uint32_t children; // opened by it
    size_t bytes;      // the arrays' memory: they keep the size of the largest tick so far
    // The rest count from the last SetRecordMode. The pairing ones are the arrays', once a tick that drew an in-between
    // frame and had a tick before it to pair with: 0 while the tree draws.
    uint64_t childrenNew;  // children the tick before did not have: drawn as recorded, not blended
    uint64_t childrenGone; // children only the tick before had
    uint64_t opsUnpaired;  // ops of a paired child with nothing to pair with there: skipped
    uint64_t verifyFrames; // interpolated frames compared
    uint64_t verifyBad;    // of them, those that differed in any bit; must stay 0
    uint64_t verifyMatrices;
    uint64_t verifyPalettes;
};
void FrameInterpolation_GetRecordStats(FrameInterpolationRecordStats* out);
// #endregion

extern "C" {

#endif

void FrameInterpolation_StartRecord(void);

void FrameInterpolation_StopRecord(void);

void FrameInterpolation_RecordOpenChild(const void* a, int b);

void FrameInterpolation_RecordCloseChild(void);

void FrameInterpolation_DontInterpolateCamera(void);

int FrameInterpolation_GetCameraEpoch(void);

void FrameInterpolation_RecordActorPosRotMatrix(void);

void FrameInterpolation_RecordMatrixPush(void);

void FrameInterpolation_RecordMatrixPop(void);

void FrameInterpolation_RecordMatrixPut(MtxF* src);

void FrameInterpolation_RecordMatrixMult(MtxF* mf, u8 mode);

void FrameInterpolation_RecordMatrixTranslate(f32 x, f32 y, f32 z, u8 mode);

void FrameInterpolation_RecordMatrixScale(f32 x, f32 y, f32 z, u8 mode);

void FrameInterpolation_RecordMatrixRotate1Coord(u32 coord, f32 value, u8 mode);

void FrameInterpolation_RecordMatrixRotateZYX(s16 x, s16 y, s16 z, u8 mode);

void FrameInterpolation_RecordMatrixTranslateRotateZYX(Vec3f* translation, Vec3s* rotation);

void FrameInterpolation_RecordMatrixSetTranslateRotateYXZ(f32 translateX, f32 translateY, f32 translateZ, Vec3s* rot);

void FrameInterpolation_RecordMatrixMtxFToMtx(MtxF* src, Mtx* dest);

void FrameInterpolation_RecordMatrixToMtx(Mtx* dest, char* file, s32 line);

void FrameInterpolation_RecordPalette(Mtx* dest, const f32* local, s32 slots); // sturdy-bassoon#331

// sturdy-bassoon#342: addresses for a palette's `slots` matrices, good for this tick, in place of room in the display
// list arena. Nothing has to be written there: record the palette with it as `dest`, and a matrix the display list
// loads from it is worked out from the recorded poses, at any frame rate. The caller MUST record it, or the load finds
// nothing. NULL when the tick has handed out all it has: allocate and write the matrices as usual.
Mtx* FrameInterpolation_PaletteRoom(s32 slots);

// sturdy-bassoon#335: THE POSE-BLEND TEST (`rsnpc blendtest`), so a pixel A/B can see the frames between two poses
// hold still. With a shift (seconds, > 0), every limb NPC draws its sequence that much later on odd ticks, so two
// ticks in a row hold two different poses; every palette's t is pinned to `t`; and the tick's last frame draws the
// interpolated palettes too. Pin the clock (`staticbake clock`) and every rendered frame is the same blend of the
// same two poses, on either route. A shift of 0 turns it off. Agent use only, not saved.
void FrameInterpolation_SetBlendTest(f32 shiftSeconds, f32 t);
bool FrameInterpolation_BlendTestOn(void);
f32 FrameInterpolation_BlendTestT(void);
f64 FrameInterpolation_BlendTestShift(void);

void FrameInterpolation_RecordMatrixReplaceRotation(MtxF* mf);

void FrameInterpolation_RecordMatrixRotateAxis(f32 angle, Vec3f* axis, u8 mode);

void FrameInterpolation_RecordSkinMatrixMtxFToMtx(MtxF* src, Mtx* dest);

// sturdy-bassoon#254: matrices recorded between these two are interpolated in world orientation instead of
// the open actor's model space, their translation still anchored to the actor: for a draw fixed in world
// direction (a feet or circle shadow), which a sharp turn would otherwise shrink and reverse in the frames
// between ticks. Nests; inert at 20 fps.
void FrameInterpolation_RecordWorldSpaceBegin(void);

// sturdy-bassoon#306: snaps the current matrix's translation to a grid (gx, gy; 0 leaves that axis alone), and has
// the NEXT Matrix_NewMtx/Matrix_ToMtx record the grid, so every interpolated frame snaps its own lerped translation
// too - not only the 20 Hz tick (an in-between frame's matrix is a lerp of the two ticks' recorded ones, which two
// snapped matrices do not keep snapped). Call it right before the Matrix_NewMtx it is for. The RS minimap's
// north-up scroll uses it to land on whole screen pixels.
void FrameInterpolation_MatrixSnapTranslation(f32 gx, f32 gy);

void FrameInterpolation_RecordWorldSpaceEnd(void);

// sturdy-bassoon#254: the shadow probe. Actor_Draw opens its scope round the probed actor's shadowDraw;
// `id` -1 probes Link (the default), otherwise the first actor of that id drawn each tick. Session only.
void FrameInterpolation_SetProbeActor(s16 id);

s16 FrameInterpolation_GetProbeActor(void);

void FrameInterpolation_RecordProbeBegin(const void* actor, s16 id, u32 frame, s16 yaw, f32 x, f32 y, f32 z);

void FrameInterpolation_RecordProbeEnd(void);

#ifdef __cplusplus
}
#endif

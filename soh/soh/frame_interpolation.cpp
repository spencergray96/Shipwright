#include <algorithm>
#include <vector>
#include <map>
#include <unordered_map>
#include <math.h>
#include <chrono>

#include "frame_interpolation.h"
#include "frame_interpolation_watch.h"
#include <fast/MtxPalette.h>
#include "soh/OTRGlobals.h"

/*
Frame interpolation.

The idea of this code is to interpolate all matrices.

The code contains two approaches. The first is to interpolate
all inputs in transformations, such as angles, scale and distances,
and then perform the same transformations with the interpolated values.
After evaluation for some reason some animations such rolling look strange.

The second approach is to simply interpolate the final matrices. This will
more or less simply interpolate the world coordinates for movements.
This will however make rotations ~180 degrees get the "paper effect".
The mitigation is to identify this case for actors and interpolate the
matrix but in model coordinates instead, by "removing" the rotation-
translation before interpolating, create a rotation matrix with the
interpolated angle which is then applied to the matrix.

Currently the code contains both methods but only the second one is currently
used.

Both approaches build a tree of instructions, containing matrices
at leaves. Every node is built from OPEN_DISPS/CLOSE_DISPS and manually
inserted FrameInterpolation_OpenChild/FrameInterpolation_Close child calls.
These nodes contain information that should suffice to identify the matrix,
so we can find it in an adjacent frame.

We can interpolate an arbitrary amount of frames between two original frames,
given a specific interpolation factor (0=old frame, 0.5=average of frames,
1.0=new frame).
*/

extern "C" {

void Matrix_Init(struct GameState* gameState);
void Matrix_Push(void);
void Matrix_Pop(void);
void Matrix_Get(MtxF* dest);
void Matrix_Put(MtxF* src);
void Matrix_Mult(MtxF* mf, u8 mode);
void Matrix_Translate(f32 x, f32 y, f32 z, u8 mode);
void Matrix_Scale(f32 x, f32 y, f32 z, u8 mode);
void Matrix_RotateX(f32 x, u8 mode);
void Matrix_RotateY(f32 y, u8 mode);
void Matrix_RotateZ(f32 z, u8 mode);
void Matrix_RotateZYX(s16 x, s16 y, s16 z, u8 mode);
void Matrix_TranslateRotateZYX(Vec3f* translation, Vec3s* rotation);
void Matrix_SetTranslateRotateYXZ(f32 translateX, f32 translateY, f32 translateZ, Vec3s* rot);
Mtx* Matrix_MtxFToMtx(MtxF* src, Mtx* dest);
Mtx* Matrix_ToMtx(Mtx* dest, char* file, s32 line);
Mtx* Matrix_NewMtx(struct GraphicsContext* gfxCtx, char* file, s32 line);
Mtx* Matrix_MtxFToNewMtx(MtxF* src, struct GraphicsContext* gfxCtx);
void Matrix_MultVec3f(Vec3f* src, Vec3f* dest);
void Matrix_MtxFCopy(MtxF* dest, MtxF* src);
void Matrix_MtxToMtxF(Mtx* src, MtxF* dest);
void Matrix_MultVec3fExt(Vec3f* src, Vec3f* dest, MtxF* mf);
void Matrix_Transpose(MtxF* mf);
void Matrix_ReplaceRotation(MtxF* mf);
void Matrix_MtxFToYXZRotS(MtxF* mf, Vec3s* rotDest, s32 flag);
void Matrix_MtxFToZYXRotS(MtxF* mf, Vec3s* rotDest, s32 flag);
void Matrix_RotateAxis(f32 angle, Vec3f* axis, u8 mode);
MtxF* Matrix_CheckFloats(MtxF* mf, char* file, s32 line);
void Matrix_SetTranslateScaleMtx2(Mtx* mtx, f32 scaleX, f32 scaleY, f32 scaleZ, f32 translateX, f32 translateY,
                                  f32 translateZ);

MtxF* Matrix_GetCurrent(void);

void SkinMatrix_MtxFMtxFMult(MtxF* mfA, MtxF* mfB, MtxF* dest);
}

static bool invert_matrix(const float m[16], float invOut[16]);

using namespace std;

namespace {

enum class Op {
    OpenChild,
    CloseChild,

    MatrixPush,
    MatrixPop,
    MatrixPut,
    MatrixMult,
    MatrixTranslate,
    MatrixScale,
    MatrixRotate1Coord,
    MatrixRotateZYX,
    MatrixTranslateRotateZYX,
    MatrixSetTranslateRotateYXZ,
    MatrixMtxFToMtx,
    MatrixToMtx,
    MatrixReplaceRotation,
    MatrixRotateAxis,
    SkinMatrixMtxFToMtx,
    Palette // sturdy-bassoon#331
};

typedef pair<const void*, int> label;

// sturdy-bassoon#306: a matrix's translation to the nearest multiple of (gx, gy). Used on the current matrix at
// the tick (written in place, so nothing records a MatrixPut) and on every interpolated frame's replacement for a
// MatrixToMtx recorded with a grid: a lerp of two snapped matrices is not itself snapped.
void snap_translation(MtxF* m, f32 gx, f32 gy) {
    if (gx > 0.0f) {
        m->xw = roundf(m->xw / gx) * gx;
    }
    if (gy > 0.0f) {
        m->yw = roundf(m->yw / gy) * gy;
    }
}

// sturdy-bassoon#306: the grid the next MatrixToMtx records, so its interpolated frames are snapped too.
f32 pending_snap_gx = 0.0f;
f32 pending_snap_gy = 0.0f;

union Data {
    Data() {
    }

    struct {
        MtxF src;
    } matrix_put;

    struct {
        MtxF mf;
        u8 mode;
    } matrix_mult;

    struct {
        f32 x, y, z;
        u8 mode;
    } matrix_translate, matrix_scale;

    struct {
        u32 coord;
        f32 value;
        u8 mode;
    } matrix_rotate_1_coord;

    struct {
        s16 x, y, z;
        u8 mode;
    } matrix_rotate_zyx;

    struct {
        Vec3f translation;
        Vec3s rotation;
    } matrix_translate_rotate_zyx;

    struct {
        f32 translateX, translateY, translateZ;
        Vec3s rot;
        // MtxF mtx;
        bool has_mtx;
    } matrix_set_translate_rotate_yxz;

    struct {
        MtxF src;
        Mtx* dest;
    } matrix_mtxf_to_mtx;

    struct {
        Mtx* dest;
        MtxF src;
        bool has_adjusted;
        bool has_anchored; // sturdy-bassoon#254: src is world-space, its translation relative to the actor's
        bool probe;        // sturdy-bassoon#254: recorded inside the shadow probe's scope
        f32 snap_gx, snap_gy; // sturdy-bassoon#306: snap the drawn translation to this grid (0: no)
    } matrix_to_mtx;

    struct {
        MtxF mf;
    } matrix_replace_rotation;

    struct {
        f32 angle;
        Vec3f axis;
        u8 mode;
    } matrix_rotate_axis;

    // sturdy-bassoon#331: a run of matrices recorded as one item (FrameInterpolation_RecordPalette).
    struct {
        Mtx* dest;
        u32 count;
        size_t offset; // of its count * 12 floats in its Path's floats
        MtxF base;     // the matrix the run was built under: relative to the actor's when has_adjusted
        bool has_adjusted;
    } palette;

    struct {
        label key;
        size_t idx;
    } open_child;
};

struct Path {
    map<label, vector<Path>> children;
    map<Op, vector<Data>> ops;
    vector<pair<Op, size_t>> items;
    vector<float> floats; // sturdy-bassoon#331: the palettes recorded in this path, 12 floats a slot
};

struct Recording {
    Path root_path;
};

bool is_recording;
vector<Path*> current_path;
uint32_t camera_epoch;
uint32_t previous_camera_epoch;
Recording current_recording;
Recording previous_recording;
// sturdy-bassoon#335: the pose-blend test (FrameInterpolation_SetBlendTest): every palette's t (-1 off) and the
// later pose's shift in seconds (0 off). The later pose is drawn on odd ticks (BlendTestLaterTick).
static f32 sBlendTestT = -1.0f;
static f32 sBlendTestShift;
static uint64_t sTickGeneration; // sturdy-bassoon#335: one a tick recorded; the palette set ids are built from it
// The pose-blend test's two poses swap every tick: this one draws the later (sturdy-bassoon#335).
static bool BlendTestLaterTick() {
    return (sTickGeneration & 1) != 0;
}

bool next_is_actor_pos_rot_matrix;
bool has_inv_actor_mtx;
MtxF inv_actor_mtx;
size_t inv_actor_mtx_path_index;

// #region SOH [sturdy-bassoon#254] Shadows interpolated in world space. Between RecordWorldSpaceBegin and
// RecordWorldSpaceEnd, matrices are recorded in world orientation rather than in the actor's model space, so
// the frames between two ticks lerp them unturned. For a shadow that is fixed in world direction: in model
// space it turns the other way whenever the actor turns, and a component-wise lerp across a sharp turn shrinks
// it (to cos(turn/2) at the midpoint) and, past 90 degrees, reverses it through zero.
// Inside an actor the translation stays anchored to it: it is recorded relative to the actor's position and
// the actor's interpolated position is added back. SoH interpolates an actor across any jump, a goto's
// included, and a shadow lerped in plain world space would part from its actor there (measured: 389 units on
// a 400-unit goto), or sit at the destination while the actor slides when the last tick drew no shadow.
bool world_space_saved; // has_inv_actor_mtx as the scope opened: inside an actor's draw
int world_space_depth;
Vec3f actor_translation; // the open actor's position, as its pos/rot matrix was recorded

// The shadow probe: the matrices recorded between RecordProbeBegin and RecordProbeEnd (one actor's
// shadowDraw a tick), each with its world matrix and the actor's position as this tick drew them, and how
// far the interpolated frames between the last tick and this one shrank, turned or moved them.
#define PROBE_RECORD_TICKS 120
struct ProbeMtx {
    Mtx* dest;
    MtxF drawn;
    Vec3f actor; // the actor's world.pos as it drew
};
bool probe_open;
bool probe_has_tick;
const void* probe_key;   // the actor probed this tick; the first to open the scope keeps it
s16 probe_actor_id = -1; // -1 is Link
Vec3f probe_actor;
vector<ProbeMtx> probe_mtx;
FrameInterpolationProbeTick probe_tick;
FrameInterpolationProbeTick probe_ring[PROBE_RECORD_TICKS];
size_t probe_ring_head;  // the next slot written
size_t probe_ring_count; // filled slots, at most PROBE_RECORD_TICKS

float det3(const MtxF* m) {
    return m->mf[0][0] * (m->mf[1][1] * m->mf[2][2] - m->mf[1][2] * m->mf[2][1]) -
           m->mf[0][1] * (m->mf[1][0] * m->mf[2][2] - m->mf[1][2] * m->mf[2][0]) +
           m->mf[0][2] * (m->mf[1][0] * m->mf[2][1] - m->mf[1][1] * m->mf[2][0]);
}

// One interpolated frame's replacement for a probed matrix against the matrix its tick drew: size is the
// square root of their volume ratio, which for a shadow (flat, and scaled 1 in y) is its footprint's linear
// scale (0.33 when x and z are a third); cos is the angle between their z axes (a shadow's long axis).
// `at` is where the frame drew the actor (its interpolated matrix): slide is how far, across the floor, the
// shadow's offset from the actor differs from the tick's own, and jump how far the actor itself is from
// where the tick drew it.
void probe_measure(const MtxF* interp, const ProbeMtx& p, const Vec3f* at) {
    const MtxF* drawn = &p.drawn;
    if (at != nullptr) {
        const float sx = (interp->mf[3][0] - at->x) - (drawn->mf[3][0] - p.actor.x);
        const float sz = (interp->mf[3][2] - at->z) - (drawn->mf[3][2] - p.actor.z);
        const float jx = at->x - p.actor.x;
        const float jz = at->z - p.actor.z;
        probe_tick.maxSlide = fmaxf(probe_tick.maxSlide, sqrtf(sx * sx + sz * sz));
        probe_tick.maxJump = fmaxf(probe_tick.maxJump, sqrtf(jx * jx + jz * jz));
    }
    const float d = det3(drawn);
    if (d == 0.0f) {
        return;
    }
    const float size = sqrtf(fabsf(det3(interp) / d));
    const float* a = interp->mf[2];
    const float* b = drawn->mf[2];
    const float la = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    const float lb = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    const float cosine = (la > 0.0f && lb > 0.0f) ? (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / (la * lb) : 1.0f;
    probe_tick.minSize = fminf(probe_tick.minSize, size);
    probe_tick.minCos = fminf(probe_tick.minCos, cosine);
    probe_tick.measured++;
}
// #endregion

// The watched matrix (frame_interpolation_watch.h): this tick's, and the rise its tilt gave the point on each frame.
const Mtx* watch_mtx;
float watch_along;
vector<float> watch_rise; // a ring once full
size_t watch_head;

Data& append(Op op) {
    auto& m = current_path.back()->ops[op];
    current_path.back()->items.emplace_back(op, m.size());
    return m.emplace_back();
}

struct InterpolateCtx {
    float step;
    float w;
    unordered_map<Mtx*, MtxF> mtx_replacements;
    MtxF tmp_mtxf, tmp_mtxf2;
    Vec3f tmp_vec3f;
    Vec3s tmp_vec3s;
    MtxF actor_mtx;
    unordered_map<Mtx*, Vec3f> probe_actor_at; // sturdy-bassoon#254: where each probed matrix's frame drew its actor
    vector<Fast::MtxPalette>* palettes; // sturdy-bassoon#331: this frame's, one a matched Palette op

    MtxF* new_replacement(Mtx* addr) {
        return &mtx_replacements[addr];
    }

    void interpolate_mtxf(MtxF* res, MtxF* o, MtxF* n) {
        for (size_t i = 0; i < 4; i++) {
            for (size_t j = 0; j < 4; j++) {
                res->mf[i][j] = w * o->mf[i][j] + step * n->mf[i][j];
            }
        }
    }

    float lerp(f32 o, f32 n) {
        return w * o + step * n;
    }

    void lerp_vec3f(Vec3f* res, Vec3f* o, Vec3f* n) {
        res->x = lerp(o->x, n->x);
        res->y = lerp(o->y, n->y);
        res->z = lerp(o->z, n->z);
    }

    float interpolate_angle(f32 o, f32 n) {
        if (o == n)
            return n;
        o = fmodf(o, static_cast<f32>(2.0f * M_PI));
        if (o < 0.0f) {
            o += static_cast<f32>(2.0f * M_PI);
        }
        n = fmodf(n, static_cast<f32>(2.0f * M_PI));
        if (n < 0.0f) {
            n += static_cast<f32>(2.0f * M_PI);
        }
        if (fabsf(o - n) > M_PI) {
            if (o < n) {
                o += static_cast<f32>(2.0f * M_PI);
            } else {
                n += static_cast<f32>(2.0f * M_PI);
            }
        }
        if (fabsf(o - n) > M_PI / 2) {
            // return n;
        }
        return lerp(o, n);
    }

    s16 interpolate_angle(s16 os, s16 ns) {
        if (os == ns)
            return ns;
        int o = (u16)os;
        int n = (u16)ns;
        u16 res;
        int diff = o - n;
        if (-0x8000 <= diff && diff <= 0x8000) {
            if (diff < -0x4000 || diff > 0x4000) {
                return ns;
            }
            res = (u16)(w * o + step * n);
        } else {
            if (o < n) {
                o += 0x10000;
            } else {
                n += 0x10000;
            }
            diff = o - n;
            if (diff < -0x4000 || diff > 0x4000) {
                return ns;
            }
            res = (u16)(w * o + step * n);
        }
        if (os / 327 == ns / 327 && (s16)res / 327 != os / 327) {
            int bp = 0;
        }
        return res;
    }

    void interpolate_angles(Vec3s* res, Vec3s* o, Vec3s* n) {
        res->x = interpolate_angle(o->x, n->x);
        res->y = interpolate_angle(o->y, n->y);
        res->z = interpolate_angle(o->z, n->z);
    }

    void interpolate_branch(Path* old_path, Path* new_path) {
        for (auto& item : new_path->items) {
            Data& new_op = new_path->ops[item.first][item.second];

            if (item.first == Op::OpenChild) {
                if (auto it = old_path->children.find(new_op.open_child.key);
                    it != old_path->children.end() && new_op.open_child.idx < it->second.size()) {
                    interpolate_branch(&it->second[new_op.open_child.idx],
                                       &new_path->children.find(new_op.open_child.key)->second[new_op.open_child.idx]);
                } else {
                    interpolate_branch(&new_path->children.find(new_op.open_child.key)->second[new_op.open_child.idx],
                                       &new_path->children.find(new_op.open_child.key)->second[new_op.open_child.idx]);
                }
                continue;
            }

            if (auto it = old_path->ops.find(item.first); it != old_path->ops.end()) {
                if (item.second < it->second.size()) {
                    Data& old_op = it->second[item.second];
                    switch (item.first) {
                        case Op::OpenChild:
                            break;
                        case Op::CloseChild:
                            break;

                        case Op::MatrixPush:
                            Matrix_Push();
                            break;

                        case Op::MatrixPop:
                            Matrix_Pop();
                            break;

                        case Op::MatrixPut:
                            interpolate_mtxf(&tmp_mtxf, &old_op.matrix_put.src, &new_op.matrix_put.src);
                            Matrix_Put(&tmp_mtxf);
                            break;

                        case Op::MatrixMult:
                            interpolate_mtxf(&tmp_mtxf, &old_op.matrix_mult.mf, &new_op.matrix_mult.mf);
                            Matrix_Mult(&tmp_mtxf, new_op.matrix_mult.mode);
                            break;

                        case Op::MatrixTranslate:
                            Matrix_Translate(lerp(old_op.matrix_translate.x, new_op.matrix_translate.x),
                                             lerp(old_op.matrix_translate.y, new_op.matrix_translate.y),
                                             lerp(old_op.matrix_translate.z, new_op.matrix_translate.z),
                                             new_op.matrix_translate.mode);
                            break;

                        case Op::MatrixScale:
                            Matrix_Scale(lerp(old_op.matrix_scale.x, new_op.matrix_scale.x),
                                         lerp(old_op.matrix_scale.y, new_op.matrix_scale.y),
                                         lerp(old_op.matrix_scale.z, new_op.matrix_scale.z), new_op.matrix_scale.mode);
                            break;

                        case Op::MatrixRotate1Coord: {
                            float v = interpolate_angle(old_op.matrix_rotate_1_coord.value,
                                                        new_op.matrix_rotate_1_coord.value);
                            u8 mode = new_op.matrix_rotate_1_coord.mode;
                            switch (new_op.matrix_rotate_1_coord.coord) {
                                case 0:
                                    Matrix_RotateX(v, mode);
                                    break;

                                case 1:
                                    Matrix_RotateY(v, mode);
                                    break;

                                case 2:
                                    Matrix_RotateZ(v, mode);
                                    break;
                            }
                            break;
                        }

                        case Op::MatrixRotateZYX:
                            Matrix_RotateZYX(interpolate_angle(old_op.matrix_rotate_zyx.x, new_op.matrix_rotate_zyx.x),
                                             interpolate_angle(old_op.matrix_rotate_zyx.y, new_op.matrix_rotate_zyx.y),
                                             interpolate_angle(old_op.matrix_rotate_zyx.z, new_op.matrix_rotate_zyx.z),
                                             new_op.matrix_rotate_zyx.mode);
                            break;

                        case Op::MatrixTranslateRotateZYX:
                            lerp_vec3f(&tmp_vec3f, &old_op.matrix_translate_rotate_zyx.translation,
                                       &new_op.matrix_translate_rotate_zyx.translation);
                            interpolate_angles(&tmp_vec3s, &old_op.matrix_translate_rotate_zyx.rotation,
                                               &new_op.matrix_translate_rotate_zyx.rotation);
                            Matrix_TranslateRotateZYX(&tmp_vec3f, &tmp_vec3s);
                            break;

                        case Op::MatrixSetTranslateRotateYXZ:
                            interpolate_angles(&tmp_vec3s, &old_op.matrix_set_translate_rotate_yxz.rot,
                                               &new_op.matrix_set_translate_rotate_yxz.rot);
                            Matrix_SetTranslateRotateYXZ(lerp(old_op.matrix_set_translate_rotate_yxz.translateX,
                                                              new_op.matrix_set_translate_rotate_yxz.translateX),
                                                         lerp(old_op.matrix_set_translate_rotate_yxz.translateY,
                                                              new_op.matrix_set_translate_rotate_yxz.translateY),
                                                         lerp(old_op.matrix_set_translate_rotate_yxz.translateZ,
                                                              new_op.matrix_set_translate_rotate_yxz.translateZ),
                                                         &tmp_vec3s);
                            if (new_op.matrix_set_translate_rotate_yxz.has_mtx &&
                                old_op.matrix_set_translate_rotate_yxz.has_mtx) {
                                actor_mtx = *Matrix_GetCurrent();
                            }
                            break;

                        case Op::MatrixMtxFToMtx:
                            interpolate_mtxf(new_replacement(new_op.matrix_mtxf_to_mtx.dest),
                                             &old_op.matrix_mtxf_to_mtx.src, &new_op.matrix_mtxf_to_mtx.src);
                            break;

                        case Op::MatrixToMtx: {
                            //*new_replacement(new_op.matrix_to_mtx.dest) = *Matrix_GetCurrent();
                            if (old_op.matrix_to_mtx.has_adjusted && new_op.matrix_to_mtx.has_adjusted) {
                                interpolate_mtxf(&tmp_mtxf, &old_op.matrix_to_mtx.src, &new_op.matrix_to_mtx.src);
                                SkinMatrix_MtxFMtxFMult(&actor_mtx, &tmp_mtxf,
                                                        new_replacement(new_op.matrix_to_mtx.dest));
                            } else if (old_op.matrix_to_mtx.has_anchored && new_op.matrix_to_mtx.has_anchored) {
                                // #region SOH [sturdy-bassoon#254] Lerped unturned, then put back on the actor.
                                MtxF* res = new_replacement(new_op.matrix_to_mtx.dest);
                                interpolate_mtxf(res, &old_op.matrix_to_mtx.src, &new_op.matrix_to_mtx.src);
                                res->mf[3][0] += actor_mtx.mf[3][0];
                                res->mf[3][1] += actor_mtx.mf[3][1];
                                res->mf[3][2] += actor_mtx.mf[3][2];
                                // #endregion
                            } else if (old_op.matrix_to_mtx.has_anchored != new_op.matrix_to_mtx.has_anchored) {
                                // #region SOH [sturdy-bassoon#254] One tick recorded each way (the switch flipped
                                // between them): the two cannot be lerped, so draw the new tick's, unlerped.
                                MtxF* res = new_replacement(new_op.matrix_to_mtx.dest);
                                if (new_op.matrix_to_mtx.has_anchored) {
                                    *res = new_op.matrix_to_mtx.src;
                                    res->mf[3][0] += actor_mtx.mf[3][0];
                                    res->mf[3][1] += actor_mtx.mf[3][1];
                                    res->mf[3][2] += actor_mtx.mf[3][2];
                                } else if (new_op.matrix_to_mtx.has_adjusted) {
                                    SkinMatrix_MtxFMtxFMult(&actor_mtx, &new_op.matrix_to_mtx.src, res);
                                } else {
                                    *res = new_op.matrix_to_mtx.src;
                                }
                                // #endregion
                            } else {
                                interpolate_mtxf(new_replacement(new_op.matrix_to_mtx.dest), &old_op.matrix_to_mtx.src,
                                                 &new_op.matrix_to_mtx.src);
                            }
                            // #region SOH [sturdy-bassoon#306] This frame's own translation, on the grid it asked for.
                            if (new_op.matrix_to_mtx.snap_gx > 0.0f || new_op.matrix_to_mtx.snap_gy > 0.0f) {
                                snap_translation(&mtx_replacements[new_op.matrix_to_mtx.dest],
                                                 new_op.matrix_to_mtx.snap_gx, new_op.matrix_to_mtx.snap_gy);
                            }
                            // #endregion
                            // #region SOH [sturdy-bassoon#254] Where this frame drew the probed actor.
                            if (new_op.matrix_to_mtx.probe) {
                                probe_actor_at[new_op.matrix_to_mtx.dest] = { actor_mtx.mf[3][0], actor_mtx.mf[3][1],
                                                                              actor_mtx.mf[3][2] };
                            }
                            // #endregion
                            break;
                        }

                        case Op::MatrixReplaceRotation:
                            interpolate_mtxf(&tmp_mtxf, &old_op.matrix_replace_rotation.mf,
                                             &new_op.matrix_replace_rotation.mf);
                            Matrix_ReplaceRotation(&tmp_mtxf);
                            break;

                        case Op::MatrixRotateAxis:
                            lerp_vec3f(&tmp_vec3f, &old_op.matrix_rotate_axis.axis, &new_op.matrix_rotate_axis.axis);
                            Matrix_RotateAxis(
                                interpolate_angle(old_op.matrix_rotate_axis.angle, new_op.matrix_rotate_axis.angle),
                                &tmp_vec3f, new_op.matrix_rotate_axis.mode);
                            break;

                        case Op::SkinMatrixMtxFToMtx:
                            break;

                        case Op::Palette: {
                            // #region SOH [sturdy-bassoon#331] One item a run: the two ticks' palettes, as recorded,
                            // and this frame's base. The interpreter blends a slot when the display list loads it.
                            const auto& o = old_op.palette;
                            const auto& n = new_op.palette;
                            if (o.has_adjusted != n.has_adjusted) {
                                break; // recorded each way: no palette, so the tick's own matrices draw
                            }
                            Fast::MtxPalette& p = palettes->emplace_back();
                            p.dest = n.dest;
                            p.count = n.count;
                            p.now = new_path->floats.data() + n.offset;
                            // A run of another length is another mesh: nothing to blend from.
                            p.prev = o.count == n.count ? old_path->floats.data() + o.offset : p.now;
                            // sturdy-bassoon#335, the pose-blend test: the two poses swap every tick (the later one is
                            // drawn on odd ticks), so an even tick blends from the later to the earlier and takes 1 - t:
                            // every frame then shows the same blend, from the earlier pose to the later.
                            p.t = sBlendTestT < 0.0f ? step : BlendTestLaterTick() ? sBlendTestT : 1.0f - sBlendTestT;
                            interpolate_mtxf(&tmp_mtxf, const_cast<MtxF*>(&o.base), const_cast<MtxF*>(&n.base));
                            if (n.has_adjusted) {
                                SkinMatrix_MtxFMtxFMult(&actor_mtx, &tmp_mtxf, &tmp_mtxf2);
                                memcpy(p.base, tmp_mtxf2.mf, sizeof(p.base));
                            } else {
                                memcpy(p.base, tmp_mtxf.mf, sizeof(p.base));
                            }
                            // #endregion
                            break;
                        }
                    }
                }
            }
        }
    }
};

} // anonymous namespace

// SOH [sturdy-bassoon#330] FrameInterpolation_PerfGet's totals.
static double sInterpolateMs;
static uint64_t sInterpolateCalls;
// How many matrices the last interpolated frame replaced: the next frame's map is sized for it up front, so it
// is built without a rehash (sturdy-bassoon#330). A tick's frames all replace the same matrices.
static size_t sReplacementCount;
// sturdy-bassoon#331: the last interpolated frame's palettes, sorted by dest (FrameInterpolation_Palettes).
static vector<Fast::MtxPalette> sPalettes;

// #region SOH [sturdy-bassoon#335] The tick's own palettes, for its last rendered frame. That frame draws the tick's
// matrices and needs no interpolation, but a skinned NPC draws from a palette, so each RecordPalette also keeps the
// run as drawn: its 12 floats a slot (copied, because a Path's floats move while the tick records) and the matrix it
// was built under, unadjusted. Built into MtxPalettes (prev = now, t = 1) once a tick, on the first ask.
struct TickRun {
    Mtx* dest;
    u32 count;
    size_t offset; // in sTickFloats
    float base[4][4];
};
static vector<TickRun> sTickRuns;
static vector<float> sTickFloats;
static vector<Fast::MtxPalette> sTickPalettes;
static uint64_t sTickPalettesBuilt;

const Fast::MtxPalette* FrameInterpolation_TickPalettes(size_t* count) {
    if (sTickPalettesBuilt != sTickGeneration) {
        sTickPalettesBuilt = sTickGeneration;
        sTickPalettes.clear();
        for (const TickRun& r : sTickRuns) {
            Fast::MtxPalette& p = sTickPalettes.emplace_back();
            p.dest = r.dest;
            p.count = r.count;
            memcpy(p.base, r.base, sizeof(p.base));
            p.now = sTickFloats.data() + r.offset;
            p.prev = p.now;
            p.t = 1.0f;
        }
        std::sort(sTickPalettes.begin(), sTickPalettes.end(),
                  [](const Fast::MtxPalette& a, const Fast::MtxPalette& b) { return a.dest < b.dest; });
    }
    *count = sTickPalettes.size();
    return sTickPalettes.data();
}

uint64_t FrameInterpolation_PaletteSetId(bool tickFrame) {
    return sTickGeneration * 2 + (tickFrame ? 1 : 0);
}

void FrameInterpolation_SetBlendTest(f32 shiftSeconds, f32 t) {
    sBlendTestShift = shiftSeconds > 0.0f ? shiftSeconds : 0.0f;
    sBlendTestT = sBlendTestShift > 0.0f ? t : -1.0f;
}

bool FrameInterpolation_BlendTestOn(void) {
    return sBlendTestShift > 0.0f;
}

f32 FrameInterpolation_BlendTestT(void) {
    return sBlendTestT;
}

f64 FrameInterpolation_BlendTestShift(void) {
    return BlendTestLaterTick() ? sBlendTestShift : 0.0;
}
// #endregion

const Fast::MtxPalette* FrameInterpolation_Palettes(size_t* count) {
    *count = sPalettes.size();
    return sPalettes.data();
}

void FrameInterpolation_PerfGet(double* totalMs, uint64_t* calls) {
    *totalMs = sInterpolateMs;
    *calls = sInterpolateCalls;
}

unordered_map<Mtx*, MtxF> FrameInterpolation_Interpolate(float step) {
    // sturdy-bassoon#330: a guard, so the time runs past the return value's construction and ctx's destruction.
    struct PerfScope {
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        ~PerfScope() {
            sInterpolateMs +=
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            sInterpolateCalls++;
        }
    } perfScope;
    InterpolateCtx ctx;
    ctx.mtx_replacements.reserve(sReplacementCount);
    sPalettes.clear();
    ctx.palettes = &sPalettes;
    ctx.step = step;
    ctx.w = 1.0f - step;
    ctx.interpolate_branch(&previous_recording.root_path, &current_recording.root_path);
    // #region SOH [sturdy-bassoon#254] The probe: this frame's replacements for the probed matrices.
    if (probe_has_tick) {
        probe_tick.frames++;
        for (auto& p : probe_mtx) {
            if (auto it = ctx.mtx_replacements.find(p.dest); it != ctx.mtx_replacements.end()) {
                auto at = ctx.probe_actor_at.find(p.dest);
                probe_measure(&it->second, p, at != ctx.probe_actor_at.end() ? &at->second : nullptr);
            }
        }
    }
    // #endregion
    if (watch_mtx != nullptr) {
        if (auto it = ctx.mtx_replacements.find(const_cast<Mtx*>(watch_mtx)); it != ctx.mtx_replacements.end()) {
            const float rise = it->second.mf[2][1] * watch_along;
            if (watch_rise.size() < FRAME_INTERPOLATION_WATCH_FRAMES) {
                watch_rise.push_back(rise);
            } else {
                watch_rise[watch_head] = rise;
                watch_head = (watch_head + 1) % FRAME_INTERPOLATION_WATCH_FRAMES;
            }
        }
    }
    sReplacementCount = ctx.mtx_replacements.size();
    std::sort(sPalettes.begin(), sPalettes.end(),
              [](const Fast::MtxPalette& a, const Fast::MtxPalette& b) { return a.dest < b.dest; });
    // Moved out: a member of a local is not moved implicitly, and `return ctx.mtx_replacements` copied the whole
    // map (every node allocated again) on every rendered frame (sturdy-bassoon#330).
    return std::move(ctx.mtx_replacements);
}

void FrameInterpolation_WatchTilt(const Mtx* mtx, float along) {
    watch_mtx = mtx;
    watch_along = along;
}

void FrameInterpolation_WatchReset(void) {
    watch_rise.clear();
    watch_head = 0;
}

void FrameInterpolation_WatchGet(FrameInterpolationWatch* out) {
    *out = {};
    const size_t n = watch_rise.size();
    out->frames = (int32_t)n;
    if (n == 0) {
        return;
    }
    for (size_t i = 1; i < n; i++) {
        const float step = fabsf(watch_rise[(watch_head + i) % n] - watch_rise[(watch_head + i - 1) % n]);
        out->still += step == 0.0f ? 1 : 0;
        out->maxStep = fmaxf(out->maxStep, step);
    }
    vector<float> sorted = watch_rise;
    std::sort(sorted.begin(), sorted.end());
    out->range = sorted.back() - sorted.front();
    out->levels = (int32_t)(std::unique(sorted.begin(), sorted.end()) - sorted.begin());
}

void FrameInterpolation_StartRecord(void) {
    // #region SOH [sturdy-bassoon#254] The last tick's probe is complete: its frames have all been drawn.
    if (probe_has_tick) {
        probe_ring[probe_ring_head] = probe_tick;
        probe_ring_head = (probe_ring_head + 1) % PROBE_RECORD_TICKS;
        probe_ring_count = std::min<size_t>(probe_ring_count + 1, PROBE_RECORD_TICKS);
    }
    probe_has_tick = false;
    probe_open = false;
    probe_key = nullptr;
    probe_mtx.clear();
    world_space_depth = 0;
    // #endregion
    watch_mtx = nullptr;
    pending_snap_gx = pending_snap_gy = 0.0f; // sturdy-bassoon#306: never carry a snap into the next tick
    sTickGeneration++;                        // sturdy-bassoon#335: a new tick, a new palette set
    sTickRuns.clear();
    sTickFloats.clear();
    previous_recording = std::move(current_recording);
    current_recording = {};
    current_path.clear();
    current_path.push_back(&current_recording.root_path);
    if (OTRGlobals::Instance->GetInterpolationFPS() != 20) {
        is_recording = true;
    }
}

void FrameInterpolation_StopRecord(void) {
    previous_camera_epoch = camera_epoch;
    is_recording = false;
}

void FrameInterpolation_RecordOpenChild(const void* a, int b) {
    if (!is_recording)
        return;
    label key = { a, b };
    auto& m = current_path.back()->children[key];
    append(Op::OpenChild).open_child = { key, m.size() };
    current_path.push_back(&m.emplace_back());
}

void FrameInterpolation_RecordCloseChild(void) {
    if (!is_recording)
        return;
    // append(Op::CloseChild);
    if (has_inv_actor_mtx && current_path.size() == inv_actor_mtx_path_index) {
        has_inv_actor_mtx = false;
    }
    current_path.pop_back();
}

void FrameInterpolation_DontInterpolateCamera(void) {
    camera_epoch = previous_camera_epoch + 1;
}

int FrameInterpolation_GetCameraEpoch(void) {
    return (int)camera_epoch;
}

void FrameInterpolation_RecordActorPosRotMatrix(void) {
    if (!is_recording)
        return;
    next_is_actor_pos_rot_matrix = true;
}

void FrameInterpolation_RecordMatrixPush(void) {
    if (!is_recording)
        return;
    append(Op::MatrixPush);
}

void FrameInterpolation_RecordMatrixPop(void) {
    if (!is_recording)
        return;
    append(Op::MatrixPop);
}

void FrameInterpolation_RecordMatrixPut(MtxF* src) {
    if (!is_recording)
        return;
    append(Op::MatrixPut).matrix_put = { *src };
}

void FrameInterpolation_RecordMatrixMult(MtxF* mf, u8 mode) {
    if (!is_recording)
        return;
    append(Op::MatrixMult).matrix_mult = { *mf, mode };
}

void FrameInterpolation_MatrixSnapTranslation(f32 gx, f32 gy) {
    snap_translation(Matrix_GetCurrent(), gx, gy);
    pending_snap_gx = gx;
    pending_snap_gy = gy;
}

void FrameInterpolation_RecordMatrixTranslate(f32 x, f32 y, f32 z, u8 mode) {
    if (!is_recording)
        return;
    append(Op::MatrixTranslate).matrix_translate = { x, y, z, mode };
}

void FrameInterpolation_RecordMatrixScale(f32 x, f32 y, f32 z, u8 mode) {
    if (!is_recording)
        return;
    append(Op::MatrixScale).matrix_scale = { x, y, z, mode };
}

void FrameInterpolation_RecordMatrixRotate1Coord(u32 coord, f32 value, u8 mode) {
    if (!is_recording)
        return;
    append(Op::MatrixRotate1Coord).matrix_rotate_1_coord = { coord, value, mode };
}

void FrameInterpolation_RecordMatrixRotateZYX(s16 x, s16 y, s16 z, u8 mode) {
    if (!is_recording)
        return;
    append(Op::MatrixRotateZYX).matrix_rotate_zyx = { x, y, z, mode };
}

void FrameInterpolation_RecordMatrixTranslateRotateZYX(Vec3f* translation, Vec3s* rotation) {
    if (!is_recording)
        return;
    append(Op::MatrixTranslateRotateZYX).matrix_translate_rotate_zyx = { *translation, *rotation };
}

void FrameInterpolation_RecordMatrixSetTranslateRotateYXZ(f32 translateX, f32 translateY, f32 translateZ, Vec3s* rot) {
    if (!is_recording)
        return;
    auto& d = append(Op::MatrixSetTranslateRotateYXZ).matrix_set_translate_rotate_yxz = { translateX, translateY,
                                                                                          translateZ, *rot };
    if (next_is_actor_pos_rot_matrix) {
        actor_translation = { translateX, translateY, translateZ }; // sturdy-bassoon#254
        d.has_mtx = true;
        // d.mtx = *Matrix_GetCurrent();
        invert_matrix((const float*)Matrix_GetCurrent()->mf, (float*)inv_actor_mtx.mf);
        next_is_actor_pos_rot_matrix = false;
        has_inv_actor_mtx = true;
        inv_actor_mtx_path_index = current_path.size();
    }
}

void FrameInterpolation_RecordMatrixMtxFToMtx(MtxF* src, Mtx* dest) {
    if (!is_recording)
        return;
    append(Op::MatrixMtxFToMtx).matrix_mtxf_to_mtx = { *src, dest };
}

// sturdy-bassoon#331: `slots` matrices at `dest`, each the current matrix times its own 3x4 in `local` (12 floats a
// slot, row-major, translation in each row's fourth), recorded as ONE item instead of four ops a slot. The caller
// writes the Mtxs itself, unrecorded; an in-between frame draws lerp(last tick's local, this tick's) under the
// frame's own current matrix.
void FrameInterpolation_RecordPalette(Mtx* dest, const f32* local, s32 slots) {
    if (!is_recording)
        return;
    Path* path = current_path.back();
    auto& d = append(Op::Palette).palette;
    d.dest = dest;
    d.count = (u32)slots;
    d.offset = path->floats.size();
    path->floats.insert(path->floats.end(), local, local + (size_t)slots * 12);
    d.has_adjusted = has_inv_actor_mtx;
    if (has_inv_actor_mtx) {
        SkinMatrix_MtxFMtxFMult(&inv_actor_mtx, Matrix_GetCurrent(), &d.base);
    } else {
        d.base = *Matrix_GetCurrent();
    }
    // sturdy-bassoon#335: the run as the tick draws it, for its last frame (FrameInterpolation_TickPalettes).
    TickRun& r = sTickRuns.emplace_back();
    r.dest = dest;
    r.count = (u32)slots;
    r.offset = sTickFloats.size();
    memcpy(r.base, Matrix_GetCurrent()->mf, sizeof(r.base));
    sTickFloats.insert(sTickFloats.end(), local, local + (size_t)slots * 12);
}

void FrameInterpolation_RecordMatrixToMtx(Mtx* dest, char* file, s32 line) {
    if (!is_recording)
        return;
    auto& d = append(Op::MatrixToMtx).matrix_to_mtx = { dest };
    // #region SOH [sturdy-bassoon#306] A snap asked for just before this matrix: keep it on every in-between frame.
    d.snap_gx = pending_snap_gx;
    d.snap_gy = pending_snap_gy;
    pending_snap_gx = pending_snap_gy = 0.0f;
    // #endregion
    if (has_inv_actor_mtx) {
        d.has_adjusted = true;
        SkinMatrix_MtxFMtxFMult(&inv_actor_mtx, Matrix_GetCurrent(), &d.src);
    } else if (world_space_depth > 0 && world_space_saved) {
        // #region SOH [sturdy-bassoon#254] World orientation, anchored to the actor.
        d.has_anchored = true;
        d.src = *Matrix_GetCurrent();
        d.src.mf[3][0] -= actor_translation.x;
        d.src.mf[3][1] -= actor_translation.y;
        d.src.mf[3][2] -= actor_translation.z;
        // #endregion
    } else {
        d.src = *Matrix_GetCurrent();
    }
    // #region SOH [sturdy-bassoon#254]
    if (probe_open) {
        d.probe = true;
        probe_mtx.push_back({ dest, *Matrix_GetCurrent(), probe_actor });
        probe_tick.worldSpace += d.has_adjusted ? 0 : 1;
    }
    // #endregion
}

// #region SOH [sturdy-bassoon#254] The world-space scope, and the shadow probe's scope and record.
void FrameInterpolation_RecordWorldSpaceBegin(void) {
    if (!is_recording)
        return;
    if (world_space_depth++ == 0) {
        world_space_saved = has_inv_actor_mtx;
        has_inv_actor_mtx = false;
    }
}

void FrameInterpolation_RecordWorldSpaceEnd(void) {
    if (!is_recording || world_space_depth == 0)
        return;
    if (--world_space_depth == 0) {
        has_inv_actor_mtx = world_space_saved;
    }
}

void FrameInterpolation_SetProbeActor(s16 id) {
    probe_actor_id = id;
}

s16 FrameInterpolation_GetProbeActor(void) {
    return probe_actor_id;
}

void FrameInterpolation_RecordProbeBegin(const void* actor, s16 id, u32 frame, s16 yaw, f32 x, f32 y, f32 z) {
    if (!is_recording || (probe_has_tick && actor != probe_key))
        return;
    probe_open = true;
    probe_actor = { x, y, z };
    if (!probe_has_tick) {
        probe_has_tick = true;
        probe_key = actor;
        probe_tick = {};
        probe_tick.frame = frame;
        probe_tick.id = id;
        probe_tick.yaw = yaw;
        probe_tick.minSize = 1.0f;
        probe_tick.minCos = 1.0f;
    }
}

void FrameInterpolation_RecordProbeEnd(void) {
    if (!is_recording || !probe_open)
        return;
    probe_open = false;
    probe_tick.matrices = (s32)probe_mtx.size();
}

int FrameInterpolation_GetProbeRecord(FrameInterpolationProbeTick* out, int max) {
    const size_t n = std::min<size_t>(probe_ring_count, (size_t)max);
    const size_t first = (probe_ring_head + PROBE_RECORD_TICKS - probe_ring_count) % PROBE_RECORD_TICKS;
    const size_t skip = probe_ring_count - n;
    for (size_t i = 0; i < n; i++) {
        out[i] = probe_ring[(first + skip + i) % PROBE_RECORD_TICKS];
    }
    return (int)n;
}

void FrameInterpolation_ClearProbeRecord(void) {
    probe_ring_head = 0;
    probe_ring_count = 0;
}
// #endregion

void FrameInterpolation_RecordMatrixReplaceRotation(MtxF* mf) {
    if (!is_recording)
        return;
    append(Op::MatrixReplaceRotation).matrix_replace_rotation = { *mf };
}

void FrameInterpolation_RecordMatrixRotateAxis(f32 angle, Vec3f* axis, u8 mode) {
    if (!is_recording)
        return;
    append(Op::MatrixRotateAxis).matrix_rotate_axis = { angle, *axis, mode };
}

void FrameInterpolation_RecordSkinMatrixMtxFToMtx(MtxF* src, Mtx* dest) {
    if (!is_recording)
        return;
    FrameInterpolation_RecordMatrixMtxFToMtx(src, dest);
}

// https://stackoverflow.com/questions/1148309/inverting-a-4x4-matrix
static bool invert_matrix(const float m[16], float invOut[16]) {
    float inv[16], det;
    int i;

    // clang-format off
    inv[0] = m[5]  * m[10] * m[15] -
             m[5]  * m[11] * m[14] -
             m[9]  * m[6]  * m[15] +
             m[9]  * m[7]  * m[14] +
             m[13] * m[6]  * m[11] -
             m[13] * m[7]  * m[10];

    inv[4] = -m[4]  * m[10] * m[15] +
              m[4]  * m[11] * m[14] +
              m[8]  * m[6]  * m[15] -
              m[8]  * m[7]  * m[14] -
              m[12] * m[6]  * m[11] +
              m[12] * m[7]  * m[10];

    inv[8] = m[4]  * m[9] * m[15] -
             m[4]  * m[11] * m[13] -
             m[8]  * m[5] * m[15] +
             m[8]  * m[7] * m[13] +
             m[12] * m[5] * m[11] -
             m[12] * m[7] * m[9];

    inv[12] = -m[4]  * m[9] * m[14] +
               m[4]  * m[10] * m[13] +
               m[8]  * m[5] * m[14] -
               m[8]  * m[6] * m[13] -
               m[12] * m[5] * m[10] +
               m[12] * m[6] * m[9];

    inv[1] = -m[1]  * m[10] * m[15] +
              m[1]  * m[11] * m[14] +
              m[9]  * m[2] * m[15] -
              m[9]  * m[3] * m[14] -
              m[13] * m[2] * m[11] +
              m[13] * m[3] * m[10];

    inv[5] = m[0]  * m[10] * m[15] -
             m[0]  * m[11] * m[14] -
             m[8]  * m[2] * m[15] +
             m[8]  * m[3] * m[14] +
             m[12] * m[2] * m[11] -
             m[12] * m[3] * m[10];

    inv[9] = -m[0]  * m[9] * m[15] +
              m[0]  * m[11] * m[13] +
              m[8]  * m[1] * m[15] -
              m[8]  * m[3] * m[13] -
              m[12] * m[1] * m[11] +
              m[12] * m[3] * m[9];

    inv[13] = m[0]  * m[9] * m[14] -
              m[0]  * m[10] * m[13] -
              m[8]  * m[1] * m[14] +
              m[8]  * m[2] * m[13] +
              m[12] * m[1] * m[10] -
              m[12] * m[2] * m[9];

    inv[2] = m[1]  * m[6] * m[15] -
             m[1]  * m[7] * m[14] -
             m[5]  * m[2] * m[15] +
             m[5]  * m[3] * m[14] +
             m[13] * m[2] * m[7] -
             m[13] * m[3] * m[6];

    inv[6] = -m[0]  * m[6] * m[15] +
              m[0]  * m[7] * m[14] +
              m[4]  * m[2] * m[15] -
              m[4]  * m[3] * m[14] -
              m[12] * m[2] * m[7] +
              m[12] * m[3] * m[6];

    inv[10] = m[0]  * m[5] * m[15] -
              m[0]  * m[7] * m[13] -
              m[4]  * m[1] * m[15] +
              m[4]  * m[3] * m[13] +
              m[12] * m[1] * m[7] -
              m[12] * m[3] * m[5];

    inv[14] = -m[0]  * m[5] * m[14] +
               m[0]  * m[6] * m[13] +
               m[4]  * m[1] * m[14] -
               m[4]  * m[2] * m[13] -
               m[12] * m[1] * m[6] +
               m[12] * m[2] * m[5];

    inv[3] = -m[1] * m[6] * m[11] +
              m[1] * m[7] * m[10] +
              m[5] * m[2] * m[11] -
              m[5] * m[3] * m[10] -
              m[9] * m[2] * m[7] +
              m[9] * m[3] * m[6];

    inv[7] = m[0] * m[6] * m[11] -
             m[0] * m[7] * m[10] -
             m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] -
             m[8] * m[3] * m[6];

    inv[11] = -m[0] * m[5] * m[11] +
               m[0] * m[7] * m[9] +
               m[4] * m[1] * m[11] -
               m[4] * m[3] * m[9] -
               m[8] * m[1] * m[7] +
               m[8] * m[3] * m[5];

    inv[15] = m[0] * m[5] * m[10] -
              m[0] * m[6] * m[9] -
              m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] -
              m[8] * m[2] * m[5];
    // clang-format on

    det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];

    if (det == 0) {
        return false;
    }

    det = 1.0f / det;

    for (i = 0; i < 16; i++) {
        invOut[i] = inv[i] * det;
    }

    return true;
}

#include <algorithm>
#include <vector>
#include <map>
#include <unordered_map>
#include <math.h>
#include <string.h>
#include <chrono>

#include "frame_interpolation.h"
#include "frame_interpolation_watch.h"
#include <fast/MtxPalette.h>
#include "z64light.h"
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

In memory that tree is a few flat arrays, cleared and refilled every tick
(FlatRecording below). It can also be held as nested maps (Recording), which
is slower and only the control for `agenttest firec`. The two have a walk each,
pair_flat and interpolate_branch: a change to what pairs with what goes in both.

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
    Palette // sturdy-bassoon#331. Keep it last: OP_COUNT is counted from it.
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
        size_t offset; // of its count * 12 floats in its FlatRecording's floats (in the tree, its Path's)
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

// #region SOH [sturdy-bassoon#347] The same recording in flat arrays. Whichever holds it, the walk pairs the same
// things: a child with the child that had its key, and its index among the children of that key, under its parent's
// pair; an op with the op that had its type, and its index among the ops of that type, in its node's pair. A child with
// no pair is walked against itself, so it draws as this tick recorded it.

constexpr size_t OP_COUNT = (size_t)Op::Palette + 1;
constexpr uint32_t NO_INDEX = 0xFFFFFFFFu;

// Finds a child node from (parent node, key, index among the parent's children of that key). An open-addressed hash
// table: the entries sit in one array, and one whose place is taken goes in the next free one after it. An entry
// belongs to the table only while its `gen` is the table's, so clearing the table is one increment.
struct ChildTable {
    struct Entry {
        uint32_t gen;
        uint32_t parent;
        uint32_t index; // NO_INDEX in the entry that counts the parent's children of this key
        int b;
        const void* a;
        uint32_t value;
    };
    vector<Entry> entries; // always a power of two long, and at most half full, so a search always ends
    uint32_t gen = 1;
    uint32_t used = 0;

    static size_t hash(uint32_t parent, const label& key, uint32_t index) {
        uint64_t h = (uint64_t)(uintptr_t)key.first;
        h ^= ((uint64_t)parent << 32) ^ ((uint64_t)(uint32_t)key.second * 0x9E3779B97F4A7C15ull) ^
             ((uint64_t)index << 17);
        // The mixing steps of MurmurHash3's 64-bit finalizer: every input bit reaches the low bits used as the place.
        h ^= h >> 33;
        h *= 0xFF51AFD7ED558CCDull;
        h ^= h >> 33;
        h *= 0xC4CEB9FE1A85EC53ull;
        h ^= h >> 33;
        return (size_t)h;
    }

    // The entry holding this key, or the free one it would go in. (`& mask` is the remainder by the size, which is
    // quicker than a division and right only because the size is a power of two.)
    Entry& place(uint32_t parent, const label& key, uint32_t index) {
        const size_t mask = entries.size() - 1;
        size_t i = hash(parent, key, index) & mask;
        while (entries[i].gen == gen && !(entries[i].parent == parent && entries[i].a == key.first &&
                                          entries[i].b == key.second && entries[i].index == index)) {
            i = (i + 1) & mask;
        }
        return entries[i];
    }

    void clear() {
        used = 0;
        if (++gen == 0) { // wrapped: an old entry could look current
            entries.assign(entries.size(), Entry{});
            gen = 1;
        }
    }

    void grow() {
        vector<Entry> old(entries.empty() ? 1024 : entries.size() * 2, Entry{});
        old.swap(entries);
        for (const Entry& e : old) {
            if (e.gen == gen) {
                place(e.parent, { e.a, e.b }, e.index) = e;
            }
        }
    }

    // The value at the key, 0 when it was not there. The reference is good until the next call.
    uint32_t& at(uint32_t parent, const label& key, uint32_t index) {
        if ((size_t)(used + 1) * 2 > entries.size()) {
            grow();
        }
        Entry& e = place(parent, key, index);
        if (e.gen != gen) {
            e = { gen, parent, index, key.second, key.first, 0 };
            used++;
        }
        return e.value;
    }

    uint32_t find(uint32_t parent, const label& key, uint32_t index) {
        if (used == 0) {
            return NO_INDEX;
        }
        const Entry& e = place(parent, key, index);
        return e.gen == gen ? e.value : NO_INDEX;
    }
};

struct FlatItem {
    Op op;
    uint32_t node;  // the node it was recorded in
    uint32_t index; // among its node's ops of this type; for an OpenChild, the node it opened
};

struct FlatNode {
    uint32_t count[OP_COUNT]; // its ops of each type (OpenChild is not counted: the child table finds those)
    uint32_t first[OP_COUNT]; // where they start in FlatRecording::by_type, once build_index has run
};

// One tick. The items are in recording order, which is the order the walk needs: a child's items come right after its
// OpenChild. begin() empties the arrays but keeps their memory, so they stay as large as the largest tick so far.
struct FlatRecording {
    vector<FlatNode> nodes; // 0 is the root
    vector<FlatItem> items;
    vector<Data> data;    // each item's, by the same index
    vector<float> floats; // every palette's, 12 a slot
    vector<uint32_t> by_type;
    ChildTable children;

    FlatRecording() {
        begin(); // a frame can be walked before anything was ever recorded, and the walk needs a root
    }

    void begin() {
        nodes.clear();
        items.clear();
        data.clear();
        floats.clear();
        by_type.clear();
        children.clear();
        nodes.push_back({});
    }

    Data& append(Op op, uint32_t node) {
        items.push_back({ op, node, nodes[node].count[(size_t)op]++ });
        return data.emplace_back();
    }

    uint32_t open_child(const label& key, uint32_t parent) {
        const uint32_t child = (uint32_t)nodes.size();
        // The entry under NO_INDEX is no child: it counts how many children of this key the parent has so far.
        const uint32_t index = children.at(parent, key, NO_INDEX)++;
        children.at(parent, key, index) = child;
        items.push_back({ Op::OpenChild, parent, child });
        data.emplace_back().open_child = { key, index };
        nodes.push_back({});
        return child;
    }

    // Once the tick is complete: lays the items out by (node, type, index), so the next tick finds an op without a
    // search.
    void build_index() {
        uint32_t total = 0;
        for (FlatNode& n : nodes) {
            for (size_t t = 0; t < OP_COUNT; t++) {
                n.first[t] = total;
                total += n.count[t];
            }
        }
        by_type.resize(total);
        for (size_t i = 0; i < items.size(); i++) {
            const FlatItem& it = items[i];
            if (it.op != Op::OpenChild) {
                by_type[nodes[it.node].first[(size_t)it.op] + it.index] = (uint32_t)i;
            }
        }
    }

    size_t bytes() const {
        return nodes.capacity() * sizeof(FlatNode) + items.capacity() * sizeof(FlatItem) +
               data.capacity() * sizeof(Data) + floats.capacity() * sizeof(float) +
               by_type.capacity() * sizeof(uint32_t) + children.entries.capacity() * sizeof(ChildTable::Entry);
    }
};

FlatRecording flat_recordings[2];
int flat_current;           // 0 or 1: the one this tick records into. The other (`^ 1`) holds the tick before
vector<uint32_t> flat_path; // the open nodes, the innermost last

// Which old item each of the tick's items pairs with. Neither recording changes between a tick's frames, so it is
// worked out on the first of them and read by the rest.
constexpr uint32_t PAIR_ITSELF = NO_INDEX;   // in a node with no pair
constexpr uint32_t PAIR_NONE = NO_INDEX - 1; // its node's pair has no such op, or it is an OpenChild: nothing to do
vector<uint32_t> flat_pairs;
vector<uint32_t> flat_old_nodes; // each new node's pair, or NO_INDEX; used only while pairing
bool flat_paired;                // flat_pairs is this tick's

// What records the tick: as asked for, and as in force since the last StartRecord.
FrameInterpolationRecordMode want_mode = FRAME_INTERPOLATION_RECORD_FLAT;
FrameInterpolationRecordMode used_mode = FRAME_INTERPOLATION_RECORD_FLAT;
bool use_flat = true;
bool use_tree = false;
bool mirror_pending; // the flat recording's last item is not in the tree yet (mirror_last)
size_t open_depth;   // nodes open, the root included, whatever records them
uint32_t tick_ops;   // recorded so far this tick
uint32_t tick_children;
FrameInterpolationRecordStats record_stats;
// #endregion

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
// The lights drawn with it (`boat shade`, sturdy-bassoon#360), and what each frame saw.
const Lights* watch_lights;
uint32_t watch_lights_tick;
bool watch_shade_on; // from the first reset
vector<FrameInterpolationShade> watch_shade; // a ring once full
size_t watch_shade_head;

void watch_shade_frame(const MtxF& m) {
    FrameInterpolationShade s = {};
    s.tick = watch_lights_tick;
    for (int a = 0; a < 3; a++) {
        for (int c = 0; c < 3; c++) {
            s.axes[a][c] = m.mf[a][c];
        }
    }
    s.numLights = std::min<int32_t>(watch_lights->numLights, FRAME_INTERPOLATION_SHADE_LIGHTS);
    for (int c = 0; c < 3; c++) {
        s.ambient[c] = watch_lights->l.a.l.col[c];
        for (int i = 0; i < s.numLights; i++) {
            s.lights[i].color[c] = watch_lights->l.l[i].l.col[c];
            s.lights[i].dir[c] = watch_lights->l.l[i].l.dir[c];
        }
    }
    if (watch_shade.size() < FRAME_INTERPOLATION_SHADE_FRAMES) {
        watch_shade.push_back(s);
    } else {
        watch_shade[watch_shade_head] = s;
        watch_shade_head = (watch_shade_head + 1) % FRAME_INTERPOLATION_SHADE_FRAMES;
    }
}

Data& tree_append(Op op) {
    auto& m = current_path.back()->ops[op];
    current_path.back()->items.emplace_back(op, m.size());
    return m.emplace_back();
}

// #region SOH [sturdy-bassoon#347]
// With both holders recording, copies the op recorded last into the tree. Run before the next thing is recorded, by
// when the FrameInterpolation_Record* call that appended it has filled it in.
void mirror_last() {
    if (!mirror_pending) {
        return;
    }
    mirror_pending = false;
    const FlatRecording& flat = flat_recordings[flat_current];
    const Op op = flat.items.back().op;
    Data& d = tree_append(op);
    memcpy((void*)&d, &flat.data.back(), sizeof(Data)); // a union holding a pair has no assignment of its own
    if (op == Op::Palette) {
        // Its floats too: the tree keeps them in the node.
        vector<float>& floats = current_path.back()->floats;
        const float* src = flat.floats.data() + d.palette.offset;
        d.palette.offset = floats.size();
        floats.insert(floats.end(), src, src + (size_t)d.palette.count * 12);
    }
}

// The op's data, for the caller to fill in before anything else is recorded.
Data& append(Op op) {
    tick_ops++;
    if (!use_flat) {
        return tree_append(op);
    }
    mirror_last();
    mirror_pending = use_tree;
    return flat_recordings[flat_current].append(op, flat_path.back());
}
// #endregion

struct InterpolateCtx {
    float step;
    float w;
    unordered_map<Mtx*, MtxF> mtx_replacements;
    MtxF tmp_mtxf, tmp_mtxf2;
    Vec3f tmp_vec3f;
    Vec3s tmp_vec3s;
    MtxF actor_mtx = {}; // set by the open actor's pos/rot matrix; zero, not garbage, if that had no pair to blend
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
                    apply(item.first, it->second[item.second], new_op, old_path->floats.data(),
                          new_path->floats.data());
                }
            }
        }
    }

    // #region SOH [sturdy-bassoon#347] The same walk over the flat recordings, in item order.
    static void pair_flat(FlatRecording& o, FlatRecording& n) {
        flat_pairs.resize(n.items.size());
        flat_old_nodes.resize(n.nodes.size());
        flat_old_nodes[0] = 0;
        size_t paired_nodes = 1;
        for (size_t i = 0; i < n.items.size(); i++) {
            const FlatItem& it = n.items[i];
            const uint32_t old_node = flat_old_nodes[it.node];
            flat_pairs[i] = PAIR_NONE;
            if (it.op == Op::OpenChild) {
                const auto& c = n.data[i].open_child;
                // Under a node with no pair, nothing has one.
                const uint32_t old_child =
                    old_node == NO_INDEX ? NO_INDEX : o.children.find(old_node, c.key, (uint32_t)c.idx);
                flat_old_nodes[it.index] = old_child;
                paired_nodes += old_child != NO_INDEX ? 1 : 0;
            } else if (old_node == NO_INDEX) {
                flat_pairs[i] = PAIR_ITSELF;
            } else if (it.index < o.nodes[old_node].count[(size_t)it.op]) {
                flat_pairs[i] = o.by_type[o.nodes[old_node].first[(size_t)it.op] + it.index];
            } else if (!o.items.empty()) {
                record_stats.opsUnpaired++;
            }
        }
        if (!o.items.empty()) { // else there was no tick before, and everything is new
            record_stats.childrenNew += n.nodes.size() - paired_nodes;
            record_stats.childrenGone += o.nodes.size() - paired_nodes;
        }
    }

    void interpolate_flat(FlatRecording& o, FlatRecording& n) {
        if (!flat_paired) {
            pair_flat(o, n);
            flat_paired = true;
        }
        for (size_t i = 0; i < n.items.size(); i++) {
            const uint32_t pair = flat_pairs[i];
            if (pair == PAIR_ITSELF) {
                apply(n.items[i].op, n.data[i], n.data[i], n.floats.data(), n.floats.data());
            } else if (pair != PAIR_NONE) {
                apply(n.items[i].op, o.data[pair], n.data[i], o.floats.data(), n.floats.data());
            }
        }
    }
    // #endregion

    // One recorded op and the op it pairs with in the older tick (itself, when its node is new): the same matrix call
    // on the blend of the two. The floats are the arrays the two ticks' palettes index.
    void apply(Op op, Data& old_op, Data& new_op, const float* old_floats, const float* new_floats) {
        switch (op) {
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
                float v = interpolate_angle(old_op.matrix_rotate_1_coord.value, new_op.matrix_rotate_1_coord.value);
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
                if (new_op.matrix_set_translate_rotate_yxz.has_mtx && old_op.matrix_set_translate_rotate_yxz.has_mtx) {
                    actor_mtx = *Matrix_GetCurrent();
                }
                break;

            case Op::MatrixMtxFToMtx:
                interpolate_mtxf(new_replacement(new_op.matrix_mtxf_to_mtx.dest), &old_op.matrix_mtxf_to_mtx.src,
                                 &new_op.matrix_mtxf_to_mtx.src);
                break;

            case Op::MatrixToMtx: {
                //*new_replacement(new_op.matrix_to_mtx.dest) = *Matrix_GetCurrent();
                if (old_op.matrix_to_mtx.has_adjusted && new_op.matrix_to_mtx.has_adjusted) {
                    interpolate_mtxf(&tmp_mtxf, &old_op.matrix_to_mtx.src, &new_op.matrix_to_mtx.src);
                    SkinMatrix_MtxFMtxFMult(&actor_mtx, &tmp_mtxf, new_replacement(new_op.matrix_to_mtx.dest));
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
                    snap_translation(&mtx_replacements[new_op.matrix_to_mtx.dest], new_op.matrix_to_mtx.snap_gx,
                                     new_op.matrix_to_mtx.snap_gy);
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
                interpolate_mtxf(&tmp_mtxf, &old_op.matrix_replace_rotation.mf, &new_op.matrix_replace_rotation.mf);
                Matrix_ReplaceRotation(&tmp_mtxf);
                break;

            case Op::MatrixRotateAxis:
                lerp_vec3f(&tmp_vec3f, &old_op.matrix_rotate_axis.axis, &new_op.matrix_rotate_axis.axis);
                Matrix_RotateAxis(interpolate_angle(old_op.matrix_rotate_axis.angle, new_op.matrix_rotate_axis.angle),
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
                p.now = new_floats + n.offset;
                // A run of another length is another mesh: nothing to blend from.
                p.prev = o.count == n.count ? old_floats + o.offset : p.now;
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
// run as drawn: its 12 floats a slot (copied, because a recording's floats move while the tick records) and the matrix
// it was built under, unadjusted. Built into MtxPalettes (prev = now, t = 1) once a tick, on the first ask.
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
static bool sTickRecorded; // the tick recorded for interpolation, so not at 20 fps

// #region SOH [sturdy-bassoon#342] Addresses that stand for matrices nobody writes. A display list names its matrices by
// address, and a limb NPC's are all in its palette already, so what it needs is an address of its own and not the 64
// bytes a slot behind it, which filled the opaque arena at about 120 NPCs in view. The array is only ever touched by
// `rsnpc mtx verify`; until then Windows gives its pages no memory. 131,072 slots are 300 NPCs of the largest kind
// but one (Vardorvis, 390). Past them PaletteRoom answers NULL and the caller goes back to the arena.
static constexpr uint32_t PALETTE_ROOM_SLOTS = 0x20000;
static Mtx sPaletteRoom[PALETTE_ROOM_SLOTS];
static uint32_t sPaletteRoomUsed; // this tick
static uint32_t sPaletteRoomSize = PALETTE_ROOM_SLOTS;

Mtx* FrameInterpolation_PaletteRoom(s32 slots) {
    if (slots <= 0 || (uint32_t)slots > sPaletteRoomSize || sPaletteRoomUsed > sPaletteRoomSize - (uint32_t)slots) {
        return nullptr;
    }
    Mtx* const at = &sPaletteRoom[sPaletteRoomUsed];
    sPaletteRoomUsed += (uint32_t)slots;
    return at;
}

void FrameInterpolation_PaletteRoomRange(uintptr_t* begin, uintptr_t* end) {
    *begin = (uintptr_t)sPaletteRoom;
    *end = (uintptr_t)(sPaletteRoom + PALETTE_ROOM_SLOTS);
}

void FrameInterpolation_SetPaletteRoom(uint32_t slots) {
    sPaletteRoomSize = slots == 0 ? PALETTE_ROOM_SLOTS : std::min(slots, PALETTE_ROOM_SLOTS);
}

void FrameInterpolation_GetPaletteStats(FrameInterpolationPaletteStats* out) {
    *out = {};
    out->room = sPaletteRoomSize;
    for (const TickRun& r : sTickRuns) {
        out->runs++;
        out->slots += r.count;
        out->unwritten += r.dest >= sPaletteRoom && r.dest < sPaletteRoom + PALETTE_ROOM_SLOTS ? 1 : 0;
    }
}

bool FrameInterpolation_TickRecorded(void) {
    return sTickRecorded;
}
// #endregion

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

// #region SOH [sturdy-bassoon#347] The recording's switch, its counts, and the check of the arrays against the tree.
static void zero_record_counts() {
    const uint32_t ops = record_stats.ops;
    const uint32_t children = record_stats.children;
    record_stats = {};
    record_stats.ops = ops;
    record_stats.children = children;
}

void FrameInterpolation_SetRecordMode(FrameInterpolationRecordMode mode) {
    want_mode = mode;
    zero_record_counts();
}

void FrameInterpolation_GetRecordStats(FrameInterpolationRecordStats* out) {
    *out = record_stats;
    out->mode = want_mode;
    out->bytes = flat_recordings[0].bytes() + flat_recordings[1].bytes() +
                 (flat_pairs.capacity() + flat_old_nodes.capacity()) * sizeof(uint32_t);
}

// Walks the tree over the frame the arrays have just drawn, from the same matrix, and counts the frame as bad unless
// every bit agrees: the replacement matrices, the palettes and the floats they point at, and the matrix the walk ends
// on. It checks how ops are held and paired, not what a Record call puts in one: both holders are given the same. The
// tree's results go nowhere.
static void verify_against_tree(const InterpolateCtx& flat, MtxF* start, const MtxF& start_mtx) {
    MtxF* const flat_end = Matrix_GetCurrent();
    const MtxF flat_end_mtx = *flat_end;
    vector<Fast::MtxPalette> palettes;
    InterpolateCtx tree;
    tree.palettes = &palettes;
    tree.step = flat.step;
    tree.w = flat.w;
    bool ok = flat_end == start;
    if (ok) { // else the walk was unbalanced, and there is no way back to where it started
        *start = start_mtx;
        tree.interpolate_branch(&previous_recording.root_path, &current_recording.root_path);
        ok = Matrix_GetCurrent() == flat_end && memcmp(flat_end, &flat_end_mtx, sizeof(MtxF)) == 0;
        *flat_end = flat_end_mtx;
    }
    ok = ok && tree.mtx_replacements.size() == flat.mtx_replacements.size() && palettes.size() == flat.palettes->size();
    if (ok) {
        for (const auto& [dest, mtx] : tree.mtx_replacements) {
            const auto it = flat.mtx_replacements.find(dest);
            ok = ok && it != flat.mtx_replacements.end() && memcmp(&it->second, &mtx, sizeof(MtxF)) == 0;
        }
        for (size_t i = 0; i < palettes.size(); i++) {
            const Fast::MtxPalette& a = palettes[i];
            const Fast::MtxPalette& b = (*flat.palettes)[i];
            const size_t size = (size_t)a.count * 12 * sizeof(float);
            ok = ok && a.dest == b.dest && a.count == b.count && a.t == b.t &&
                 memcmp(a.base, b.base, sizeof(a.base)) == 0 && memcmp(a.now, b.now, size) == 0 &&
                 memcmp(a.prev, b.prev, size) == 0;
        }
    }
    record_stats.verifyFrames++;
    record_stats.verifyMatrices += tree.mtx_replacements.size();
    record_stats.verifyPalettes += palettes.size();
    record_stats.verifyBad += ok ? 0 : 1;
}
// #endregion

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
    if (use_flat) {
        MtxF* const start = Matrix_GetCurrent();
        const MtxF start_mtx = use_tree ? *start : MtxF{};
        ctx.interpolate_flat(flat_recordings[flat_current ^ 1], flat_recordings[flat_current]);
        if (use_tree) {
            verify_against_tree(ctx, start, start_mtx);
        }
    } else {
        ctx.interpolate_branch(&previous_recording.root_path, &current_recording.root_path);
    }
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
            if (watch_lights != nullptr) {
                watch_shade_frame(it->second);
            }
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

void FrameInterpolation_WatchShade(const Lights* lights, uint32_t tick) {
    watch_lights = watch_shade_on ? lights : nullptr;
    watch_lights_tick = tick;
}

void FrameInterpolation_WatchShadeReset(void) {
    watch_shade_on = true;
    watch_shade.clear();
    watch_shade_head = 0;
}

int32_t FrameInterpolation_WatchShadeGet(FrameInterpolationShade* out, int32_t max) {
    const size_t n = std::min<size_t>(watch_shade.size(), max);
    for (size_t i = 0; i < n; i++) {
        out[i] = watch_shade[(watch_shade_head + i) % watch_shade.size()];
    }
    return (int32_t)n;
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
    watch_lights = nullptr;
    pending_snap_gx = pending_snap_gy = 0.0f; // sturdy-bassoon#306: never carry a snap into the next tick
    sTickGeneration++;                        // sturdy-bassoon#335: a new tick, a new palette set
    sTickRuns.clear();
    sTickFloats.clear();
    sPaletteRoomUsed = 0; // sturdy-bassoon#342: the last tick's frames are all drawn
    // #region SOH [sturdy-bassoon#347]
    if (used_mode != want_mode) {
        // Start both holders from nothing, so they agree from here on: this tick's frames draw what it records,
        // unlerped. The counts too: the frames since the switch was asked for were the old mode's.
        used_mode = want_mode;
        use_flat = used_mode != FRAME_INTERPOLATION_RECORD_TREE;
        use_tree = used_mode != FRAME_INTERPOLATION_RECORD_FLAT;
        zero_record_counts();
        current_recording = {};
        previous_recording = {};
        flat_recordings[flat_current].begin();
    }
    if (use_flat) {
        // The tick recorded last becomes the one before, and the arrays of the one before that are filled again.
        // Whatever still pointed into those (a palette's floats) belonged to a tick whose frames are all drawn.
        flat_recordings[flat_current].build_index();
        flat_current ^= 1;
        flat_recordings[flat_current].begin();
        flat_path.assign(1, 0);
        flat_paired = false;
    }
    if (use_tree) {
        previous_recording = std::move(current_recording);
        current_recording = {};
        current_path.clear();
        current_path.push_back(&current_recording.root_path);
    }
    mirror_pending = false;
    open_depth = 1;
    tick_ops = tick_children = 0;
    // #endregion
    if (OTRGlobals::Instance->GetInterpolationFPS() != 20) {
        is_recording = true;
    }
    sTickRecorded = is_recording;
}

void FrameInterpolation_StopRecord(void) {
    mirror_last();
    record_stats.ops = tick_ops;
    record_stats.children = tick_children;
    previous_camera_epoch = camera_epoch;
    is_recording = false;
}

void FrameInterpolation_RecordOpenChild(const void* a, int b) {
    if (!is_recording)
        return;
    label key = { a, b };
    mirror_last();
    if (use_flat) {
        flat_path.push_back(flat_recordings[flat_current].open_child(key, flat_path.back()));
    }
    if (use_tree) {
        auto& m = current_path.back()->children[key];
        tree_append(Op::OpenChild).open_child = { key, m.size() };
        current_path.push_back(&m.emplace_back());
    }
    open_depth++;
    tick_children++;
}

void FrameInterpolation_RecordCloseChild(void) {
    if (!is_recording)
        return;
    // append(Op::CloseChild);
    mirror_last();
    if (has_inv_actor_mtx && open_depth == inv_actor_mtx_path_index) {
        has_inv_actor_mtx = false;
    }
    if (use_flat) {
        flat_path.pop_back();
    }
    if (use_tree) {
        current_path.pop_back();
    }
    open_depth--;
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
        inv_actor_mtx_path_index = open_depth;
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
// frame's own current matrix. The run as the tick draws it is kept at 20 fps too: a run in PaletteRoom's addresses has
// no other matrices (sturdy-bassoon#342).
void FrameInterpolation_RecordPalette(Mtx* dest, const f32* local, s32 slots) {
    // sturdy-bassoon#335: the run as the tick draws it, for its last frame (FrameInterpolation_TickPalettes).
    TickRun& r = sTickRuns.emplace_back();
    r.dest = dest;
    r.count = (u32)slots;
    r.offset = sTickFloats.size();
    memcpy(r.base, Matrix_GetCurrent()->mf, sizeof(r.base));
    sTickFloats.insert(sTickFloats.end(), local, local + (size_t)slots * 12);
    if (!is_recording)
        return;
    auto& d = append(Op::Palette).palette;
    vector<float>& floats = use_flat ? flat_recordings[flat_current].floats : current_path.back()->floats;
    d.dest = dest;
    d.count = (u32)slots;
    d.offset = floats.size();
    floats.insert(floats.end(), local, local + (size_t)slots * 12);
    d.has_adjusted = has_inv_actor_mtx;
    if (has_inv_actor_mtx) {
        SkinMatrix_MtxFMtxFMult(&inv_actor_mtx, Matrix_GetCurrent(), &d.base);
    } else {
        d.base = *Matrix_GetCurrent();
    }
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

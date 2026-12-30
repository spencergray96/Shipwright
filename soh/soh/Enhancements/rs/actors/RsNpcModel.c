// Rs_NpcModel (sturdy-bassoon#314 spike): one RS NPC from its own archive, standing or walking. RsNpcModel.h says why.

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "RsNpcModel.h"
#include "RsAnimProp.h"
#include "global.h"
#include "soh/frame_interpolation.h"
#include "soh/ResourceManagerHelpers.h" // gLinkLookupVerify

Gfx* RsBoat_ModelList(const char* listPath); // RsBoatModel.cpp: any archive list by exact path, held once
Gfx* RsBoat_TranslucentList(const char* listPath); // and its `.xlu` beside it, the translucent faces (#216 T2)
const ArchivePropsAnimCopy* RsBoat_AnimCopy(const char* listPath, s32 copy); // and its flipbook copies (#291)
const RsNpcLimbs* RsBoat_Limbs(const char* listPath, const char* name);      // and its limb tables (THE LIMBS)
const char* RsBoat_AnimRestPath(const char* listPath, s32 copy);             // a flipbook copy's rest-pose list
RsNpcTables* RsBoat_NpcTables(const char* listPath); // THE HELD ANSWERS for a list, empty at first; never moved
f32 RsVehicleDeck_ArchiveReach(const char* listPath); // RsVehicleDeck.cpp: a list's farthest vertex, read once

void RsNpcModel_Init(Actor* thisx, PlayState* play);
void RsNpcModel_Destroy(Actor* thisx, PlayState* play);
void RsNpcModel_Update(Actor* thisx, PlayState* play);
void RsNpcModel_Draw(Actor* thisx, PlayState* play);

s32 gRsNpcLimbBlendOverride = -1;
f32 gRsNpcCrossFade = RS_NPC_MODEL_CROSS_FADE_DEFAULT;
s32 gRsNpcPalette = 1;
s32 gRsNpcMtx = RS_NPC_MTX_ON;
s32 gRsNpcHoldTables = 1;
s32 gRsNpcHoldModel = 1;
RsNpcHeldStats gRsNpcHeldStats;

// THE OTHER SEQUENCES: every name a copy may have, in the showcase's order. A monster's sequences whose role is not
// known are extra1..extra4 in its limb list, so the showcase still finds them.
static const char* const kSeqNames[RS_NPC_SEQ_COUNT] = { "stand",  "walk",   "attack", "defend", "death",
                                                         "emerge", "extra1", "extra2", "extra3", "extra4" };
#define RS_NPC_SEQ_STAND 0
#define RS_NPC_SEQ_WALK 1

// How a sequence plays: 0 loops (stand, walk), 1 once and back to the base, 2 once and holds its last frame (death).
static s32 RsNpcModel_SeqMode(const char* name) {
    if (strcmp(name, "stand") == 0 || strcmp(name, "walk") == 0) {
        return 0;
    }
    return strcmp(name, "death") == 0 ? 2 : 1;
}

// A flipbook copy's list for `name`: the stand's is the actor's own list, any other `rs_npc_<id>_<name>`.
static void RsNpcModel_FlipList(const RsNpcModel* this, const char* name, char* out, size_t size) {
    if (strcmp(name, "stand") == 0) {
        snprintf(out, size, "%s", this->list);
    } else {
        snprintf(out, size, "objects/rs_props/rs_npc_%u_%s/props", (u16)this->actor.params, name);
    }
}

static s16 RsNpcModel_SeqIndex(const char* name) {
    for (s16 i = 0; i < RS_NPC_SEQ_COUNT; i++) {
        if (strcmp(kSeqNames[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

// What the archives hold for one sequence, looked up by name. A missing one is logged once, then remembered as none.
static RsNpcSeqTables RsNpcModel_FindSeq(const RsNpcModel* this, const char* name) {
    RsNpcSeqTables found = { 1, NULL, NULL, NULL };
    if (this->limbs) {
        found.limbs = RsBoat_Limbs(this->list, name);
    } else {
        char path[96];
        RsNpcModel_FlipList(this, name, path, sizeof(path));
        found.flip = RsBoat_ModelList(path);
        found.poses = RsBoat_AnimCopy(path, 0);
    }
    return found;
}

// The same from THE HELD ANSWERS. index: the name's place in kSeqNames; -1, not there, is always looked up by name.
static RsNpcSeqTables RsNpcModel_Seq(const RsNpcModel* this, s32 index, const char* name) {
    RsNpcSeqTables* held;
    if (!gRsNpcHoldTables || index < 0) {
        return RsNpcModel_FindSeq(this, name);
    }
    held = &this->tables->seqs[index];
    if (!held->known) {
        *held = RsNpcModel_FindSeq(this, name);
        gRsNpcHeldStats.tableFills++;
        return *held;
    }
    gRsNpcHeldStats.tableHits++;
    if (gLinkLookupVerify) {
        const RsNpcSeqTables fresh = RsNpcModel_FindSeq(this, name);
        if (fresh.limbs != held->limbs || fresh.flip != held->flip || fresh.poses != held->poses) {
            gRsNpcHeldStats.tableStale++;
        }
        return fresh;
    }
    return *held;
}

static const RsNpcLimbs* RsNpcModel_StandLimbs(const RsNpcModel* this) {
    return RsNpcModel_Seq(this, RS_NPC_SEQ_STAND, "stand").limbs;
}

// The limb route's mesh, and its translucent faces in *xlu.
static Gfx* RsNpcModel_LimbMesh(const RsNpcModel* this, Gfx** xlu) {
    RsNpcTables* held = this->tables;
    if (gRsNpcHoldTables && held->known && !gLinkLookupVerify) {
        gRsNpcHeldStats.tableHits++;
        *xlu = held->xlu;
        return held->model;
    } else {
        Gfx* model = RsBoat_ModelList(this->list);
        *xlu = RsBoat_TranslucentList(this->list);
        if (gRsNpcHoldTables) {
            if (!held->known) {
                held->model = model;
                held->xlu = *xlu;
                held->known = 1;
                gRsNpcHeldStats.tableFills++;
            } else {
                gRsNpcHeldStats.tableHits++;
                gRsNpcHeldStats.tableStale += held->model != model || held->xlu != *xlu;
            }
        }
        return model;
    }
}

static s32 RsNpcModel_HasAt(const RsNpcModel* npc, s32 index, const char* name) {
    RsNpcSeqTables t;
    if (npc->trial) {
        return strcmp(name, "stand") == 0;
    }
    t = RsNpcModel_Seq(npc, index, name);
    return npc->limbs ? t.limbs != NULL : t.flip != NULL;
}

s32 RsNpcModel_Has(const RsNpcModel* npc, const char* name) {
    return RsNpcModel_HasAt(npc, RsNpcModel_SeqIndex(name), name);
}

void RsNpcModel_ListSeqs(const RsNpcModel* npc, char* out, size_t size) {
    size_t n = 0;
    out[0] = '\0';
    for (s32 i = 0; i < RS_NPC_SEQ_COUNT && n + 1 < size; i++) {
        if (RsNpcModel_HasAt(npc, i, kSeqNames[i])) {
            n += snprintf(out + n, size - n, "%s%s", n ? "," : "", kSeqNames[i]);
        }
    }
}

// WHETHER IT BLENDS (RsNpcModel.h): a rot.z 2 copy draws RS's steps whatever its list says.
s32 RsNpcModel_OwnBlends(const RsNpcModel* npc) {
    const RsNpcLimbs* rest = npc->limbs ? RsNpcModel_StandLimbs(npc) : NULL;
    if (rest == NULL) {
        return 0;
    }
    return npc->limbs == 1 && !(rest->flags & RS_NPC_LIMB_FLAG_STEPS);
}

s32 RsNpcModel_Blends(const RsNpcModel* npc) {
    if (!npc->limbs || RsNpcModel_StandLimbs(npc) == NULL) {
        return 0;
    }
    return gRsNpcLimbBlendOverride >= 0 ? gRsNpcLimbBlendOverride : RsNpcModel_OwnBlends(npc);
}

static void RsNpcModel_SetSeq(RsNpcModel* this, const char* name) {
    snprintf(this->seq, sizeof(this->seq), "%s", name);
    this->seqIndex = RsNpcModel_SeqIndex(name);
}

// Switch to `name` from now. The old one is kept to fade from (THE CROSS-FADE) unless it is the same sequence.
static void RsNpcModel_Start(RsNpcModel* this, const char* name) {
    const f64 now = RsAnimProp_ClockSeconds();
    if (strcmp(this->seq, name) == 0 && RsNpcModel_SeqMode(name) == 0) {
        return; // already looping it: a restart would jump its phase
    }
    if (strcmp(this->seq, name) != 0) {
        snprintf(this->prevSeq, sizeof(this->prevSeq), "%s", this->seq);
        this->prevSeqIndex = this->seqIndex;
        this->prevStart = this->seqStart;
    }
    RsNpcModel_SetSeq(this, name);
    this->seqStart = now;
}

s32 RsNpcModel_Play(RsNpcModel* npc, const char* name) {
    if (!RsNpcModel_Has(npc, name)) {
        return 0;
    }
    RsNpcModel_Start(npc, name);
    return 1;
}

static const char* RsNpcModel_Base(const RsNpcModel* this);

// THE CULL (RsNpcModel.h): a limb copy's rest mesh is its list's own triangles; a flipbook copy's are in each
// sequence's rest-pose list, so the farthest of those. No model found keeps vanilla's volume.
static void RsNpcModel_SizeCull(RsNpcModel* this) {
    f32 reach = 0.0f;

    if (this->limbs) {
        reach = RsVehicleDeck_ArchiveReach(this->list);
    } else {
        char path[96];
        for (s32 i = 0; i < RS_NPC_SEQ_COUNT; i++) {
            const char* rest;
            if (!RsNpcModel_HasAt(this, i, kSeqNames[i])) {
                continue;
            }
            RsNpcModel_FlipList(this, kSeqNames[i], path, sizeof(path));
            rest = RsBoat_AnimRestPath(path, 0);
            reach = MAX(reach, RsVehicleDeck_ArchiveReach(rest != NULL ? rest : path));
        }
    }
    if (reach > 0.0f) {
        this->actor.uncullZoneScale = reach / RS_NPC_MODEL_SCALE * RS_NPC_MODEL_CULL_MARGIN;
        this->actor.uncullZoneDownward = this->actor.uncullZoneScale;
    }
}

void RsNpcModel_Init(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    const s16 route = thisx->home.rot.z & 0xFF;

    // %u: params is s16, and an NPC id past 32767 would print negative.
    // A placement's z rotation, when not 0, picks the route (THE LIMBS: 1 blending, 2 stepped) or names a trial build
    // of the kind (#314 step 2, brightness: 7 draws rs_npc_<id>_b07, the still at palette brightness 0.7); its
    // RS_NPC_MODEL_SHOWCASE bit, the showcase. The rotation is then cleared, so it never tilts.
    this->limbs = (route == 1 || route == 2) ? route : 0;
    this->trial = (!this->limbs && route != 0) ? route : 0;
    this->showcase = (thisx->home.rot.z & RS_NPC_MODEL_SHOWCASE) != 0;
    this->showStep = -1;
    this->loopSeq = (s16)(((u16)thisx->home.rot.z >> RS_NPC_MODEL_LOOP_SHIFT) & 0xF);
    if (this->limbs) {
        snprintf(this->list, sizeof(this->list), "objects/rs_props/rs_npc_%u_limbs/props", (u16)thisx->params);
    } else if (this->trial) {
        snprintf(this->list, sizeof(this->list), "objects/rs_props/rs_npc_%u_b%02d/props", (u16)thisx->params,
                 this->trial);
    } else {
        snprintf(this->list, sizeof(this->list), "objects/rs_props/rs_npc_%u/props", (u16)thisx->params);
    }
    this->tables = RsBoat_NpcTables(this->list);
    thisx->world.rot.z = 0;
    // A patrol (THE WALK, RsNpcModel.h): rot.x tiles. Cleared too, for the same reason.
    this->tiles = thisx->home.rot.x;
    thisx->world.rot.x = 0;
    // Actor_Draw applies the actor's scale after its position and yaw: the kind is SCALE times the room's size.
    Actor_SetScale(thisx, 1.0f / RS_NPC_MODEL_SCALE);
    thisx->shape.rot = thisx->world.rot;
    this->pose = -1;
    this->walking = 0;
    this->leg = 1; // as if it had just walked back: its first stand ends in the walk out
    this->targetYaw = thisx->world.rot.y;
    this->travelled = 0.0f;
    RsNpcModel_SetSeq(this, "stand");
    this->prevSeq[0] = '\0';
    this->prevSeqIndex = -1;
    this->seqStart = RsAnimProp_ClockSeconds();
    this->prevStart = this->seqStart;
    RsNpcModel_SizeCull(this);
    if (strcmp(RsNpcModel_Base(this), "stand") != 0) {
        RsNpcModel_SetSeq(this, RsNpcModel_Base(this)); // THE LOOP, from the start
    }
}

void RsNpcModel_Destroy(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;

    if (this->heldBy != NULL) {
        *this->heldBy = NULL; // its memory is about to be freed: the Rs_Npc it stood in for must not keep the pointer
        this->heldBy = NULL;
    }
}

// The base it goes back to after a one-shot: THE LOOP's sequence when the placement names one; walking, the walk;
// else the stand.
static const char* RsNpcModel_Base(const RsNpcModel* this) {
    if (this->loopSeq > 0 && this->loopSeq < RS_NPC_SEQ_COUNT &&
        RsNpcModel_HasAt(this, this->loopSeq, kSeqNames[this->loopSeq])) {
        return kSeqNames[this->loopSeq];
    }
    return this->walking && RsNpcModel_HasAt(this, RS_NPC_SEQ_WALK, "walk") ? "walk" : "stand";
}

static void RsNpcModel_Switch(RsNpcModel* this, s16 walking) {
    this->walking = walking;
    RsNpcModel_Start(this, RsNpcModel_Base(this));
}

// The playing sequence's length in seconds, for a one-shot's end: a limb table's cycles, or a flipbook copy's.
static f64 RsNpcModel_SeqSeconds(const RsNpcModel* this) {
    const RsNpcSeqTables seq = RsNpcModel_Seq(this, this->seqIndex, this->seq);
    if (this->limbs) {
        return seq.limbs != NULL ? seq.limbs->totalCycles / 50.0 : 0.0;
    } else {
        const ArchivePropsAnimCopy* c = seq.poses;
        u32 total = 0;
        for (s32 k = 0; c != NULL && k < c->poseCount; k++) {
            total += c->cycles[k];
        }
        return total / 50.0;
    }
}

// THE SHOWCASE: the step the shared clock is on, and its sequence. The playlist is stand, then each other sequence
// the copy has (walk aside: it is the patrol's), each followed by the stand again.
static void RsNpcModel_Showcase(RsNpcModel* this) {
    const char* list[2 * RS_NPC_SEQ_COUNT];
    s32 n = 0, step;
    for (s32 i = 0; i < RS_NPC_SEQ_COUNT; i++) {
        const char* name = kSeqNames[i];
        if (strcmp(name, "stand") == 0 || strcmp(name, "walk") == 0 || !RsNpcModel_HasAt(this, i, name)) {
            continue;
        }
        list[n++] = "stand";
        list[n++] = name;
    }
    if (n == 0) {
        return;
    }
    step = (s32)fmod(floor(RsAnimProp_ClockSeconds() / RS_NPC_MODEL_SHOWCASE_SLOT), (f64)n);
    if (step != this->showStep) {
        this->showStep = (s16)step;
        RsNpcModel_Start(this, list[step]);
    }
}

// THE WALK: stand, turn round, walk a leg, stand. A one-shot that has run its length goes back to the base.
void RsNpcModel_Update(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    const f32 length = this->tiles * 40.0f;

    // A one-shot ends; so does THE LOOP's sequence, even a death that would hold, so it starts over.
    if ((RsNpcModel_SeqMode(this->seq) == 1 || strcmp(this->seq, RsNpcModel_Base(this)) == 0) &&
        RsNpcModel_SeqMode(this->seq) != 0 &&
        RsAnimProp_ClockSeconds() - this->seqStart >= RsNpcModel_SeqSeconds(this)) {
        RsNpcModel_Start(this, RsNpcModel_Base(this));
    }
    if (this->showcase && this->tiles <= 0) {
        RsNpcModel_Showcase(this);
        return;
    }
    if (this->tiles <= 0) {
        return;
    }
    if (!this->walking) {
        if (RsAnimProp_ClockSeconds() - this->seqStart >= RS_NPC_MODEL_STAND_SECONDS &&
            strcmp(this->seq, "stand") == 0) {
            this->leg ^= 1;
            this->travelled = 0.0f;
            this->targetYaw = thisx->home.rot.y + (this->leg ? 0x8000 : 0);
            RsNpcModel_Switch(this, 1);
        }
        return;
    }
    // It moves along the leg's own direction from the first tick, and its body turns to it as it goes.
    Math_ScaledStepToS(&thisx->world.rot.y, this->targetYaw, RS_NPC_MODEL_TURN_STEP);
    thisx->shape.rot.y = thisx->world.rot.y;
    {
        const f32 step = MIN(RS_NPC_MODEL_WALK_SPEED, length - this->travelled);
        thisx->world.pos.x += Math_SinS(this->targetYaw) * step;
        thisx->world.pos.z += Math_CosS(this->targetYaw) * step;
        this->travelled += step;
    }
    if (this->travelled >= length) {
        // The leg's end, exactly: home, or home plus the patrol along the home yaw.
        thisx->world.pos.x = thisx->home.pos.x + (this->leg ? 0.0f : Math_SinS(thisx->home.rot.y) * length);
        thisx->world.pos.z = thisx->home.pos.z + (this->leg ? 0.0f : Math_CosS(thisx->home.rot.y) * length);
        RsNpcModel_Switch(this, 0);
    }
}

// The cycle into a sequence `elapsed` seconds after its start: looped (mode 0) or held at the end (modes 1 and 2).
static f64 RsNpcModel_Cycle(f64 elapsed, u32 total, s32 mode) {
    const f64 c = (elapsed > 0.0 ? elapsed : 0.0) * 50.0;
    if (mode == 0) {
        return fmod(c, (f64)total);
    }
    return c < total ? c : (f64)total - 0.001;
}

// The idle's pose now (THE IDLE, RsNpcModel.h): RsBoat_FacilityPose's pick, the bake's clock from the copy's start.
// An NPC's stand sequence replays for as long as it stands (the client restarts its movement sequence when one ends),
// though the sequence itself may say play-once (frameStep -1, the Man's 808): so a looping sequence loops, whole. A
// one-shot holds its last pose once it has run (its end hands it back to the base in Update).
static s32 RsNpcModel_Pose(const ArchivePropsAnimCopy* copy, f64 since, s32 mode) {
    const int32_t forced = RsAnimProp_ForcedPose();
    ArchivePropsAnimCopy looped = *copy;
    u32 total = 0;

    looped.frameStep = copy->poseCount;
    if (forced == RS_ANIMPROP_FORCE_REST) {
        return copy->poseCount;
    }
    if (forced >= 0) {
        return MIN(forced, copy->poseCount - 1);
    }
    for (s32 k = 0; k < copy->poseCount; k++) {
        total += copy->cycles[k];
    }
    // A pinned or rewound clock (`staticbake clock`) can read before the switch: hold the first pose.
    return RsAnimProp_PoseAt(&looped, (int64_t)floor(RsNpcModel_Cycle(RsAnimProp_ClockSeconds() - since,
                                                                      total > 0 ? total : 1, mode)));
}

// The last frame of a table in which some label still has a body (a 3x3 part that does not squash space to nothing).
static s32 RsNpcModel_LastLiveFrame(const RsNpcLimbs* t) {
    for (s32 k = t->frames - 1; k > 0; k--) {
        for (s32 i = 0; i < t->slots; i++) {
            const f32* m = &t->m[(k * t->slots + i) * 12];
            const f32 det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) +
                            m[2] * (m[4] * m[9] - m[5] * m[8]);
            if (fabsf(det) > 1e-3f) {
                return k;
            }
        }
    }
    return 0;
}

// THE LIMBS: one sequence's label matrices now, into `out` (12 floats a slot, the table's row-major 3x4). Frame k and
// k + 1 blended by the time into k when `blend`, from `since` in the sequence's mode; a forced pose is that frame
// alone, the rest pose the identity.
static void RsNpcModel_SeqMatrices(const RsNpcLimbs* t, f64 since, s32 mode, s32 blend, f32* out) {
    const int32_t forced = RsAnimProp_ForcedPose();
    s32 k = 0, next = 0;
    f32 frac = 0.0f;

    if (forced == RS_ANIMPROP_FORCE_REST) {
        for (s32 i = 0; i < t->slots; i++) {
            f32* o = &out[i * 12];
            memset(o, 0, 12 * sizeof(f32));
            o[0] = o[5] = o[10] = 1.0f;
        }
        return;
    }
    if (forced >= 0) {
        k = next = MIN(forced, t->frames - 1);
    } else {
        f64 cycle = RsNpcModel_Cycle(RsAnimProp_ClockSeconds() - since, t->totalCycles > 0 ? t->totalCycles : 1, mode);
        for (k = 0; k < t->frames - 1; k++) {
            const f64 len = t->cycles[k] > 0 ? t->cycles[k] : 1;
            if (cycle < len) {
                break;
            }
            cycle -= len;
        }
        frac = blend ? (f32)(cycle / (t->cycles[k] > 0 ? t->cycles[k] : 1)) : 0.0f;
        // A looping sequence blends its last frame into its first; a one-shot's last frame blends into nothing.
        next = (k + 1 < t->frames) ? k + 1 : (mode == 0 ? 0 : k);
        if (mode == 2) {
            // A death holds its last frame - but RS ends some deaths on the model collapsed to nothing (the despawn,
            // the goblin's 6182): hold the last frame that has a body instead, as the flipbook row, which leaves
            // that frame out, does.
            const s32 live = RsNpcModel_LastLiveFrame(t);
            if (k >= live) {
                k = next = live;
                frac = 0.0f;
            } else if (next > live) {
                next = live;
            }
        }
    }
    for (s32 i = 0; i < t->slots; i++) {
        const f32* a = &t->m[(k * t->slots + i) * 12];
        const f32* b = &t->m[(next * t->slots + i) * 12];
        for (s32 j = 0; j < 12; j++) {
            out[i * 12 + j] = a[j] + (b[j] - a[j]) * frac;
        }
    }
}

#define RS_NPC_MAX_SLOTS 1024 // Vardorvis is 390 weight sets (skeletal), Duke Sucellus 727
static f32 sMatNow[RS_NPC_MAX_SLOTS * 12];
static f32 sMatPrev[RS_NPC_MAX_SLOTS * 12];
static f32 sMatOut[RS_NPC_MAX_SLOTS * 12]; // THE PALETTE: the slots as drawn, the cross-fade applied

static s32 sMtxWritten; // the tick drawn last wrote its matrices for VERIFY: a switch thrown between two of its frames did not

s32 RsNpcModel_MtxVerifyOn(void) {
    return sMtxWritten;
}

// THE LIMBS, with THE CROSS-FADE: the matrices now under the actor's matrix, one a slot, recorded for `mtx`. `write`:
// into it as well (THE UNWRITTEN MATRICES); the old route always writes.
static void RsNpcModel_LimbMatrices(RsNpcModel* this, const RsNpcLimbs* t, s32 blend, Mtx* mtx, s32 write) {
    const f64 now = RsAnimProp_ClockSeconds();
    f32 w = 1.0f; // the new sequence's share
    MtxF under;   // THE PALETTE: the actor's matrix, which every slot is built under

    Matrix_Get(&under);
    // FrameInterpolation_BlendTestShift: 0 but in `rsnpc blendtest` (sturdy-bassoon#335).
    RsNpcModel_SeqMatrices(t, this->seqStart - FrameInterpolation_BlendTestShift(), RsNpcModel_SeqMode(this->seq), blend,
                           sMatNow);
    if (blend && gRsNpcCrossFade > 0.0f && this->prevSeq[0] != '\0' && RsAnimProp_ForcedPose() < 0) {
        const f64 into = now - this->seqStart;
        const RsNpcLimbs* p = RsNpcModel_Seq(this, this->prevSeqIndex, this->prevSeq).limbs;
        if (into < gRsNpcCrossFade && p != NULL && p->slots == t->slots) {
            const f32 x = (f32)(into > 0.0 ? into / gRsNpcCrossFade : 0.0);
            w = x * x * (3.0f - 2.0f * x); // eased in and out
            RsNpcModel_SeqMatrices(p, this->prevStart, RsNpcModel_SeqMode(this->prevSeq), blend, sMatPrev);
        } else {
            this->prevSeq[0] = '\0'; // done fading, or nothing to fade from
        }
    }
    for (s32 i = 0; i < t->slots; i++) {
        f32* l = &sMatOut[i * 12];
        MtxF mf;
        for (s32 j = 0; j < 12; j++) {
            const f32 b = sMatNow[i * 12 + j];
            l[j] = w < 1.0f ? sMatPrev[i * 12 + j] + (b - sMatPrev[i * 12 + j]) * w : b;
        }
        if (!write) {
            continue;
        }
        // MtxF's mf[column][row]: the table is row-major, translation in its fourth column.
        mf.xx = l[0]; mf.xy = l[1]; mf.xz = l[2]; mf.xw = l[3];
        mf.yx = l[4]; mf.yy = l[5]; mf.yz = l[6]; mf.yw = l[7];
        mf.zx = l[8]; mf.zy = l[9]; mf.zz = l[10]; mf.zw = l[11];
        mf.wx = 0.0f; mf.wy = 0.0f; mf.wz = 0.0f; mf.ww = 1.0f;
        if (gRsNpcPalette) {
            // THE PALETTE: the tick's own matrix, written with nothing recorded.
            MtxF world;
            SkinMatrix_MtxFMtxFMult(&under, &mf, &world);
            guMtxF2L(world.mf, &mtx[i]);
        } else {
            Matrix_Push();
            Matrix_Mult(&mf, MTXMODE_APPLY);
            MATRIX_TOMTX(&mtx[i]);
            Matrix_Pop();
        }
    }
    if (gRsNpcPalette) {
        FrameInterpolation_RecordPalette(mtx, sMatOut, t->slots);
    }
}

static void RsNpcModel_DrawLimbs(RsNpcModel* this, PlayState* play) {
    Gfx* xlu; // NULL for a list with no translucent faces
    Gfx* model = RsNpcModel_LimbMesh(this, &xlu);
    const RsNpcLimbs* t = RsNpcModel_Seq(this, this->seqIndex, this->seq).limbs;
    const RsNpcLimbs* rest = RsNpcModel_StandLimbs(this);
    Mtx* mtx = NULL;
    s32 write;

    if (model == NULL || rest == NULL) {
        return; // logged once by RsBoat_ModelList / RsBoat_Limbs
    }
    if (t == NULL || t->slots != rest->slots) {
        t = rest; // a table missing or of another mesh: stand
    }
    if (t->slots > RS_NPC_MAX_SLOTS) {
        return;
    }
    if (gRsNpcPalette) {
        RsNpcModel_SkinOffer(this->list, model, xlu); // THE SKIN: `rsnpc skin`
    }
    OPEN_DISPS(play->state.gfxCtx);
    if (gRsNpcPalette && gRsNpcMtx != RS_NPC_MTX_OFF) {
        mtx = FrameInterpolation_PaletteRoom(t->slots); // THE UNWRITTEN MATRICES
    }
    write = mtx == NULL || gRsNpcMtx == RS_NPC_MTX_VERIFY;
    sMtxWritten = gRsNpcMtx == RS_NPC_MTX_VERIFY;
    if (mtx == NULL) {
        mtx = Graph_Alloc(play->state.gfxCtx, t->slots * sizeof(Mtx));
    }
    RsNpcModel_LimbMatrices(this, t, RsNpcModel_Blends(this), mtx, write);
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPSegment(POLY_OPA_DISP++, 0x0D, (uintptr_t)mtx); // a pointer in a C integer: the cast says so
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPDisplayList(POLY_OPA_DISP++, model);
    // The faces RS draws see-through (a row whose `translucency` is translucent: Duke's dome) are the list's `.xlu`,
    // on the same label matrices, in the translucent pass. Segment 0x0D is set again: other draws come between.
    if (xlu != NULL) {
        Gfx_SetupDL_25Xlu(play->state.gfxCtx);
        gSPSegment(POLY_XLU_DISP++, 0x0D, (uintptr_t)mtx);
        gSPMatrix(POLY_XLU_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
        gSPDisplayList(POLY_XLU_DISP++, xlu);
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

void RsNpcModel_Draw(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    RsNpcSeqTables seq;
    Gfx* model;
    const ArchivePropsAnimCopy* copy;

    if (this->limbs) {
        RsNpcModel_DrawLimbs(this, play);
        return;
    }
    // The drawn sequence's own archive (THE OTHER SEQUENCES); the stand's when it has none.
    seq = RsNpcModel_Seq(this, this->seqIndex, this->seq);
    if (seq.flip == NULL) {
        seq = RsNpcModel_Seq(this, RS_NPC_SEQ_STAND, "stand");
    }
    model = seq.flip;
    copy = seq.poses;
    if (model == NULL) {
        return; // RsBoat_ModelList has logged the missing path, once
    }
    OPEN_DISPS(play->state.gfxCtx);
    // The list carries its own materials (lit, RS's base colours as prim colours), as a boat's does.
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPDisplayList(POLY_OPA_DISP++, model);
    if (copy != NULL) {
        this->pose = (s16)RsNpcModel_Pose(copy, this->seqStart, RsNpcModel_SeqMode(this->seq));
        if (this->pose < copy->poseCount && copy->lists[this->pose][ARCHIVE_PROPS_PASS_OPA] != NULL) {
            gSPDisplayList(POLY_OPA_DISP++, copy->lists[this->pose][ARCHIVE_PROPS_PASS_OPA]);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

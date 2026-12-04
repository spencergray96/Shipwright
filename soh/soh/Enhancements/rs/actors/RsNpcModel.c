// Rs_NpcModel (sturdy-bassoon#314 spike): one RS NPC from its own archive, standing or walking. RsNpcModel.h says why.

#include <math.h>
#include <stdio.h>
#include "RsNpcModel.h"
#include "RsAnimProp.h"
#include "global.h"

Gfx* RsBoat_ModelList(const char* listPath); // RsBoatModel.cpp: any archive list by exact path, held once
const ArchivePropsAnimCopy* RsBoat_AnimCopy(const char* listPath, s32 copy); // and its flipbook copies (#291)

void RsNpcModel_Init(Actor* thisx, PlayState* play);
void RsNpcModel_Destroy(Actor* thisx, PlayState* play);
void RsNpcModel_Update(Actor* thisx, PlayState* play);
void RsNpcModel_Draw(Actor* thisx, PlayState* play);

void RsNpcModel_Init(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;

    // %u: params is s16, and an NPC id past 32767 would print negative.
    // A placement's z rotation, when not 0, names a trial build of the kind (#314 step 2, brightness): 7 draws
    // rs_npc_<id>_b07, the still at palette brightness 0.7. The rotation is then cleared, so it never tilts.
    if (thisx->home.rot.z != 0) {
        snprintf(this->list, sizeof(this->list), "objects/rs_props/rs_npc_%u_b%02d/props", (u16)thisx->params,
                 thisx->home.rot.z);
        thisx->world.rot.z = 0;
    } else {
        snprintf(this->list, sizeof(this->list), "objects/rs_props/rs_npc_%u/props", (u16)thisx->params);
    }
    // A patrol (THE WALK, RsNpcModel.h): rot.x tiles. Cleared too, for the same reason.
    this->tiles = thisx->home.rot.x;
    thisx->world.rot.x = 0;
    this->walkList[0] = '\0';
    if (this->tiles > 0) {
        snprintf(this->walkList, sizeof(this->walkList), "objects/rs_props/rs_npc_%u_walk/props",
                 (u16)thisx->params);
    }
    // Actor_Draw applies the actor's scale after its position and yaw: the kind is SCALE times the room's size.
    Actor_SetScale(thisx, 1.0f / RS_NPC_MODEL_SCALE);
    thisx->shape.rot = thisx->world.rot;
    this->pose = -1;
    this->walking = 0;
    this->leg = 1; // as if it had just walked back: its first stand ends in the walk out
    this->targetYaw = thisx->world.rot.y;
    this->travelled = 0.0f;
    this->seqStart = RsAnimProp_ClockSeconds();
}

// The idle's pose now (THE IDLE, RsNpcModel.h): RsBoat_FacilityPose's pick, the bake's clock from the copy's start.
// An NPC's stand sequence replays for as long as it stands (the client restarts its movement sequence when one ends),
// though the sequence itself may say play-once (frameStep -1, the Man's 808): so it always loops, whole.
// The sequence plays from `since` (THE WALK): the bake clock when this actor last switched sequence.
static s32 RsNpcModel_Pose(const ArchivePropsAnimCopy* copy, f64 since) {
    const int32_t forced = RsAnimProp_ForcedPose();
    ArchivePropsAnimCopy looped = *copy;
    f64 elapsed = RsAnimProp_ClockSeconds() - since;

    looped.frameStep = copy->poseCount;
    copy = &looped;
    if (forced == RS_ANIMPROP_FORCE_REST) {
        return copy->poseCount;
    }
    if (forced >= 0) {
        return MIN(forced, copy->poseCount - 1);
    }
    // A pinned or rewound clock (`staticbake clock`) can read before the switch: hold the first pose.
    return RsAnimProp_PoseAt(copy, elapsed > 0.0 ? (int64_t)floor(elapsed * 50.0) : 0);
}

static void RsNpcModel_Switch(RsNpcModel* this, s16 walking) {
    this->walking = walking;
    this->seqStart = RsAnimProp_ClockSeconds();
}

void RsNpcModel_Destroy(Actor* thisx, PlayState* play) {
}

// THE WALK: stand, turn round, walk a leg, stand. A row without a patrol does nothing a tick.
void RsNpcModel_Update(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    const f32 length = this->tiles * 40.0f;

    if (this->tiles <= 0) {
        return;
    }
    if (!this->walking) {
        if (RsAnimProp_ClockSeconds() - this->seqStart >= RS_NPC_MODEL_STAND_SECONDS) {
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

void RsNpcModel_Draw(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    // Walking, the walk's list and its copy; standing, the idle's (THE WALK).
    const char* path = this->walking ? this->walkList : this->list;
    Gfx* model = RsBoat_ModelList(path);
    const ArchivePropsAnimCopy* idle = RsBoat_AnimCopy(path, 0);

    if (model == NULL) {
        return; // RsBoat_ModelList has logged the missing path, once
    }
    OPEN_DISPS(play->state.gfxCtx);
    // The list carries its own materials (lit, RS's base colours as prim colours), as a boat's does.
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPDisplayList(POLY_OPA_DISP++, model);
    if (idle != NULL) {
        this->pose = (s16)RsNpcModel_Pose(idle, this->seqStart);
        if (idle->lists[this->pose][ARCHIVE_PROPS_PASS_OPA] != NULL) {
            gSPDisplayList(POLY_OPA_DISP++, idle->lists[this->pose][ARCHIVE_PROPS_PASS_OPA]);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

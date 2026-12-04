// Rs_NpcModel (sturdy-bassoon#314 spike): one RS NPC still from its own archive. RsNpcModel.h says why.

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
    // Actor_Draw applies the actor's scale after its position and yaw: the kind is SCALE times the room's size.
    Actor_SetScale(thisx, 1.0f / RS_NPC_MODEL_SCALE);
    thisx->shape.rot = thisx->world.rot;
    this->pose = -1;
}

// The idle's pose now (THE IDLE, RsNpcModel.h): RsBoat_FacilityPose's pick, the bake's clock from the copy's start.
// An NPC's stand sequence replays for as long as it stands (the client restarts its movement sequence when one ends),
// though the sequence itself may say play-once (frameStep -1, the Man's 808): so it always loops, whole.
static s32 RsNpcModel_Pose(const ArchivePropsAnimCopy* copy) {
    const int32_t forced = RsAnimProp_ForcedPose();
    ArchivePropsAnimCopy looped = *copy;
    int64_t start = copy->startCycle;
    s32 k;

    looped.frameStep = copy->poseCount;
    copy = &looped;
    if (forced == RS_ANIMPROP_FORCE_REST) {
        return copy->poseCount;
    }
    if (forced >= 0) {
        return MIN(forced, copy->poseCount - 1);
    }
    for (k = 0; k < copy->startPose; k++) {
        start += copy->cycles[k];
    }
    return RsAnimProp_PoseAt(copy, (int64_t)floor(RsAnimProp_ClockSeconds() * 50.0) + start);
}

void RsNpcModel_Destroy(Actor* thisx, PlayState* play) {
}

void RsNpcModel_Update(Actor* thisx, PlayState* play) {
}

void RsNpcModel_Draw(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    Gfx* model = RsBoat_ModelList(this->list);
    const ArchivePropsAnimCopy* idle = RsBoat_AnimCopy(this->list, 0);

    if (model == NULL) {
        return; // RsBoat_ModelList has logged the missing path, once
    }
    OPEN_DISPS(play->state.gfxCtx);
    // The list carries its own materials (lit, RS's base colours as prim colours), as a boat's does.
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPDisplayList(POLY_OPA_DISP++, model);
    if (idle != NULL) {
        this->pose = (s16)RsNpcModel_Pose(idle);
        if (idle->lists[this->pose][ARCHIVE_PROPS_PASS_OPA] != NULL) {
            gSPDisplayList(POLY_OPA_DISP++, idle->lists[this->pose][ARCHIVE_PROPS_PASS_OPA]);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}

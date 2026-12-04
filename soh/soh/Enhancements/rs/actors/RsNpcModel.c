// Rs_NpcModel (sturdy-bassoon#314 spike): one RS NPC still from its own archive. RsNpcModel.h says why.

#include <stdio.h>
#include "RsNpcModel.h"
#include "global.h"

Gfx* RsBoat_ModelList(const char* listPath); // RsBoatModel.cpp: any archive list by exact path, held once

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
}

void RsNpcModel_Destroy(Actor* thisx, PlayState* play) {
}

void RsNpcModel_Update(Actor* thisx, PlayState* play) {
}

void RsNpcModel_Draw(Actor* thisx, PlayState* play) {
    RsNpcModel* this = (RsNpcModel*)thisx;
    Gfx* model = RsBoat_ModelList(this->list);

    if (model == NULL) {
        return; // RsBoat_ModelList has logged the missing path, once
    }
    OPEN_DISPS(play->state.gfxCtx);
    // The list carries its own materials (lit, RS's base colours as prim colours), as a boat's does.
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPDisplayList(POLY_OPA_DISP++, model);
    CLOSE_DISPS(play->state.gfxCtx);
}

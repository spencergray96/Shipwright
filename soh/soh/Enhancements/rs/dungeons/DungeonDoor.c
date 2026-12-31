// Our dungeons' sliding door: see DungeonDoor.h.
#include "DungeonDoor.h"

#include "global.h"
#include "Dungeons.h"
#include "objects/gameplay_keep/gameplay_keep.h"
#include "overlays/actors/ovl_Door_Shutter/z_door_shutter.h" // only for the field Link writes

// Link's code sets `((DoorShutter*)door)->unk_164` on any sliding door he takes.
RS_STATIC_ASSERT(offsetof(RsDungeonDoor, opened) == offsetof(DoorShutter, unk_164), "Link writes `opened` by its place");

// How near Link must stand, in the door's own space: beside its middle, above or below its sill, in front of it.
#define REACH_X 20.0f
#define REACH_Y 15.0f
#define REACH_Z 50.0f
#define REACH_YAW 0x3000 // and how squarely he must face it
#define RISE 200.0f      // how far it slides up
#define LOCK_TICKS 10
#define NAVI_NEEDS_KEY -0x203 // Navi: this door is locked

static void RsDungeonDoor_Idle(RsDungeonDoor* this, PlayState* play);
static void RsDungeonDoor_Open(RsDungeonDoor* this, PlayState* play);
static void RsDungeonDoor_Close(RsDungeonDoor* this, PlayState* play);

void RsDungeonDoor_Init(Actor* thisx, PlayState* play) {
    RsDungeonDoor* this = (RsDungeonDoor*)thisx;

    Actor_SetScale(thisx, 1.0f);
    thisx->uncullZoneForward = 4000.0f;
    thisx->uncullZoneScale = 100.0f;
    thisx->uncullZoneDownward = 400.0f;
    DynaPolyActor_Init(&this->dyna, DPM_UNK);
    Actor_SetFocus(thisx, 60.0f);
    this->lockTimer = (thisx->params & RS_DUNGEON_DOOR_LOCKED) &&
                              !Flags_GetSwitch(play, RS_DUNGEON_DOOR_FLAG(thisx->params))
                          ? LOCK_TICKS
                          : 0;
    this->actionFunc = RsDungeonDoor_Idle;
}

void RsDungeonDoor_Destroy(Actor* thisx, PlayState* play) {
    // The list marks a spawned door by a negative id; given back, it can spawn again.
    play->transiActorCtx.list[GET_TRANSITION_ACTOR_INDEX(thisx)].id *= -1;
}

// 1 or -1 for the side Link could take the door from, 0 if he cannot.
static s32 RsDungeonDoor_LinkSide(RsDungeonDoor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    Vec3f at;
    s16 yaw;

    if (Player_InCsMode(play)) {
        return 0;
    }
    Actor_WorldToActorCoords(&this->dyna.actor, &at, &player->actor.world.pos);
    if (fabsf(at.x) > REACH_X || fabsf(at.y) > REACH_Y || fabsf(at.z) >= REACH_Z) {
        return 0;
    }
    yaw = player->actor.shape.rot.y - this->dyna.actor.shape.rot.y;
    if (at.z > 0.0f) {
        yaw = (s16)(0x8000 - yaw);
    }
    return ABS(yaw) < REACH_YAW ? (at.z >= 0.0f ? 1 : -1) : 0;
}

bool RsDungeonDoor_LinkInDoor(PlayState* play) {
    Actor* actor;

    if (!(GET_PLAYER(play)->stateFlags1 & PLAYER_STATE1_IN_CUTSCENE)) {
        return false;
    }
    for (actor = play->actorCtx.actorLists[ACTORCAT_DOOR].head; actor != NULL; actor = actor->next) {
        if (actor->id == ACTOR_RS_DUNGEON_DOOR && ((RsDungeonDoor*)actor)->opened) {
            return true;
        }
    }
    return false;
}

static void RsDungeonDoor_Idle(RsDungeonDoor* this, PlayState* play) {
    Player* player = GET_PLAYER(play);
    s32 side;

    if (this->opened) {
        if (this->lockTimer != 0) {
            RsDungeon_SpendKey();
            Flags_SetSwitch(play, RS_DUNGEON_DOOR_FLAG(this->dyna.actor.params));
            Audio_PlayActorSound2(&this->dyna.actor, NA_SE_EV_CHAIN_KEY_UNLOCK);
        }
        this->dyna.actor.velocity.y = 0.0f;
        this->actionFunc = RsDungeonDoor_Open;
        return;
    }
    side = RsDungeonDoor_LinkSide(this, play);
    if (side == 0) {
        return;
    }
    if (this->lockTimer != 0) {
        if (RsDungeon_Keys() <= 0) {
            player->naviTextId = NAVI_NEEDS_KEY;
            return;
        }
        player->doorTimer = LOCK_TICKS; // he waits for the chains
    }
    // The offer: A takes it, and Link's code then sets `opened`.
    player->doorType = PLAYER_DOORTYPE_SLIDING;
    player->doorDirection = side;
    player->doorActor = &this->dyna.actor;
}

static void RsDungeonDoor_Open(RsDungeonDoor* this, PlayState* play) {
    Actor* door = &this->dyna.actor;

    if (DECR(this->lockTimer) != 0) {
        return;
    }
    if (door->velocity.y == 0.0f) {
        Audio_PlayActorSound2(door, NA_SE_EV_SLIDE_DOOR_OPEN);
        Camera_ChangeDoorCam(play->cameraPtrs[CAM_ID_MAIN], door, GET_PLAYER(play)->cv.slidingDoorBgCamIndex, 0.0f, 12,
                             15, 10);
    }
    Math_StepToF(&door->velocity.y, 15.0f, 3.0f);
    if (Math_StepToF(&door->world.pos.y, door->home.pos.y + RISE, door->velocity.y) && door->xzDistToPlayer > 50.0f) {
        Audio_PlayActorSound2(door, NA_SE_EV_SLIDE_DOOR_CLOSE);
        this->actionFunc = RsDungeonDoor_Close;
    }
}

static void RsDungeonDoor_Close(RsDungeonDoor* this, PlayState* play) {
    Actor* door = &this->dyna.actor;
    s32 quake;

    Math_StepToF(&door->velocity.y, 20.0f, 8.0f);
    if (!Math_StepToF(&door->world.pos.y, door->home.pos.y, door->velocity.y)) {
        return;
    }
    Audio_PlayActorSound2(door, NA_SE_EV_STONE_BOUND);
    quake = Quake_Add(Play_GetCamera(play, 0), 3);
    Quake_SetSpeed(quake, -32536);
    Quake_SetQuakeValues(quake, 2, 0, 0, 0);
    Quake_SetCountdown(quake, 10);
    Rumble_Request(door->xyzDistToPlayerSq, 180, 20, 100);
    // A void-out now brings Link back to this side of the door.
    Play_SetupRespawnPoint(play, RESPAWN_MODE_DOWN, 0x0EFF);
    this->opened = 0;
    door->velocity.y = 0.0f;
    this->actionFunc = RsDungeonDoor_Idle;
}

void RsDungeonDoor_Update(Actor* thisx, PlayState* play) {
    RsDungeonDoor* this = (RsDungeonDoor*)thisx;

    if (!(GET_PLAYER(play)->stateFlags1 &
          (PLAYER_STATE1_TALKING | PLAYER_STATE1_DEAD | PLAYER_STATE1_GETTING_ITEM | PLAYER_STATE1_IN_ITEM_CS))) {
        this->actionFunc(this, play);
    }
}

void RsDungeonDoor_Draw(Actor* thisx, PlayState* play) {
    RsDungeonDoor* this = (RsDungeonDoor*)thisx;
    const s32 cameraBehind = ABS((s16)(Actor_WorldYawTowardPoint(thisx, &play->view.eye) - thisx->shape.rot.y)) > 0x4000;
    const s32 linkBehind = ABS((s16)(thisx->yawTowardsPlayer - thisx->shape.rot.y)) > 0x4000;

    // A camera left on the far side from Link looks through the door, not at its back.
    if (cameraBehind != linkBehind && !Player_InCsMode(play)) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);

    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    if (cameraBehind) { // the lock hangs on the side being looked at
        Matrix_RotateY(M_PI, MTXMODE_APPLY);
    }
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPDisplayList(POLY_OPA_DISP++, (Gfx*)gDungeonDoorDL);
    if (this->lockTimer != 0) {
        Matrix_Scale(0.01f, 0.01f, 0.025f, MTXMODE_APPLY);
        Actor_DrawDoorLock(play, this->lockTimer, DOORLOCK_NORMAL);
    }

    CLOSE_DISPS(play->state.gfxCtx);
}

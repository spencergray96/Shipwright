#pragma once
/*
 * THE DUNGEON DOOR (actor Rs_DungeonDoor): the sliding metal door of our dungeons, plain or locked with a small key.
 * The registry stands one at every `door` of a layout (Dungeons.cpp). A locked one spends a key of the dungeon Link is
 * in and keeps its switch flag, so it stays open.
 *
 * It stands in the scene's transition-actor list, as any door Link walks through must: his own door code
 * (z_player.c, Player_ActionHandler_1) looks the door up there.
 */
#include <stdbool.h>
#include <stddef.h>

#include "z64.h"
#include "soh/Enhancements/rs/RsAssert.h"

// params: 0 a plain door, else a lock and its switch flag, 0-31. The engine puts the list index above bit 10.
#define RS_DUNGEON_DOOR_LOCKED 0x40
#define RS_DUNGEON_DOOR_FLAG(params) ((params)&0x3F)

struct RsDungeonDoor;
typedef void (*RsDungeonDoorActionFunc)(struct RsDungeonDoor*, PlayState*);

typedef struct RsDungeonDoor {
    DynaPolyActor dyna; // no collision of its own: Link only passes through his door action
    s16 opened;         // LINK WRITES THIS when he takes the door, so it must stay where his code looks (DungeonDoor.c)
    s8 lockTimer;       // 10 while locked, then counts down as the chains fall away; 0 for no lock
    RsDungeonDoorActionFunc actionFunc;
} RsDungeonDoor;

#ifdef __cplusplus
extern "C" {
#endif
void RsDungeonDoor_Init(Actor* thisx, PlayState* play);
void RsDungeonDoor_Destroy(Actor* thisx, PlayState* play);
void RsDungeonDoor_Update(Actor* thisx, PlayState* play);
void RsDungeonDoor_Draw(Actor* thisx, PlayState* play);
// True while Link is on his walk through one of these doors.
bool RsDungeonDoor_LinkInDoor(PlayState* play);
#ifdef __cplusplus
}
#endif

#pragma once
/*
 * THE SMALL KEY of our dungeons: lying on the floor (actor Rs_DungeonKey), held up when Link takes it, and counted in
 * the corner of the screen. It goes to the dungeon Link is in (Dungeons.h) and nowhere else.
 */
#include "z64.h"

// params: the collectible flag that says it was taken, 1-31. A key already taken never appears.
typedef struct RsDungeonKeyActor {
    Actor actor;
} RsDungeonKeyActor;

#ifdef __cplusplus
extern "C" {
#endif
void RsDungeonKey_Init(Actor* thisx, PlayState* play);
void RsDungeonKey_Destroy(Actor* thisx, PlayState* play);
void RsDungeonKey_Update(Actor* thisx, PlayState* play);
void RsDungeonKey_Draw(Actor* thisx, PlayState* play);

// The counter, drawn where Interface_Draw draws one. Nothing until this dungeon's first key.
void RsDungeonKey_DrawCounter(PlayState* play);
#ifdef __cplusplus
}
#endif

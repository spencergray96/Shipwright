#pragma once
#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

int  CustomTestDungeonScene_IsCustomScene(s32 sceneId);
int  CustomTestDungeonScene_TrySpawn(PlayState* play, s32 sceneId, s32 spawn);
void CustomTestDungeonScene_InitRoom(PlayState* play, RoomContext* roomCtx);

#ifdef __cplusplus
}
#endif

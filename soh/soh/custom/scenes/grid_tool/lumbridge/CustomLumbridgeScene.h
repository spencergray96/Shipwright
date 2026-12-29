#pragma once
#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

int  CustomLumbridgeScene_IsCustomScene(s32 sceneId);
int  CustomLumbridgeScene_TrySpawn(PlayState* play, s32 sceneId, s32 spawn);
void CustomLumbridgeScene_InitRoom(PlayState* play, RoomContext* roomCtx);

#ifdef __cplusplus
}
#endif

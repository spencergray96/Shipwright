#pragma once
#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

int  CustomCharacters333Scene_IsCustomScene(s32 sceneId);
int  CustomCharacters333Scene_TrySpawn(PlayState* play, s32 sceneId, s32 spawn);
void CustomCharacters333Scene_InitRoom(PlayState* play, RoomContext* roomCtx);

#ifdef __cplusplus
}
#endif

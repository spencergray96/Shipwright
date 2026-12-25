#pragma once
#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

int  CustomScene335RsNpcLineUpLimbsOnlyScene_IsCustomScene(s32 sceneId);
int  CustomScene335RsNpcLineUpLimbsOnlyScene_TrySpawn(PlayState* play, s32 sceneId, s32 spawn);
void CustomScene335RsNpcLineUpLimbsOnlyScene_InitRoom(PlayState* play, RoomContext* roomCtx);

#ifdef __cplusplus
}
#endif

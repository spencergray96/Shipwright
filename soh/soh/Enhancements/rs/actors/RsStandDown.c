/*
 * RsStandDown.c - the far-actor stand-down (sturdy-bassoon#345): RsStandDown.h says what each gate leaves out and what
 * brings an actor back.
 */

#include <string.h> // memset

#include "RsStandDown.h"
#include "global.h"

s32 gRsStandDown = 1;
f32 gRsStandDownColliderDist = 1000.0f;
f32 gRsStandDownUpdateDist = 1200.0f;
f32 gRsStandDownBand = 100.0f;

static RsStandDownStats sStats;
static u32 sTick; // the tick sStats.updates, .stood and .offList count

static void RsStandDown_ClearTick(RsStandDownStats* stats) {
    stats->updates = 0;
    stats->stood = 0;
    stats->offList = 0;
}

void RsStandDown_GetStats(PlayState* play, RsStandDownStats* out) {
    *out = sStats;
    if (sTick != play->gameplayFrames) { // no actor that uses this updated on the tick just run
        RsStandDown_ClearTick(out);
    }
}

void RsStandDown_ResetStats(void) {
    memset(&sStats, 0, sizeof(sStats));
}

// Whether an actor is past `dist`, or was and has not yet come the band nearer.
static u8 RsStandDown_IsFar(u8 wasFar, f32 distSq, f32 dist) {
    const f32 edge = wasFar ? dist - gRsStandDownBand : dist;

    return distSq > SQ(edge);
}

s32 RsStandDown_Check(RsStandDown* standDown, const RsSettle* settle, PlayState* play, const Actor* actor, s32 idle) {
    const f32 distSq = actor->xyzDistToPlayerSq; // Actor_UpdateAll wrote it just before this update
    const u8 colliderWasFar = standDown->colliderFar;
    s32 still;

    if (play->gameplayFrames != sTick) {
        RsStandDown_ClearTick(&sStats);
        sTick = play->gameplayFrames;
    }
    sStats.updates++;
    if (!gRsStandDown) {
        memset(standDown, 0, sizeof(*standDown));
        return 0;
    }

    standDown->colliderFar = RsStandDown_IsFar(colliderWasFar, distSq, gRsStandDownColliderDist);
    standDown->updateFar = RsStandDown_IsFar(standDown->updateFar, distSq, gRsStandDownUpdateDist);
    if (standDown->colliderFar) {
        sStats.offList++;
    }
    if (standDown->colliderFar != colliderWasFar) {
        if (standDown->colliderFar) {
            sStats.closes++;
        } else {
            sStats.opens++;
        }
    }

    still = RsSettle_IsStill(settle, actor);
    if (standDown->updateFar && idle && still) {
        sStats.stood++;
        if (!standDown->stood) {
            sStats.downs++;
        }
        standDown->stood = 1;
        return 1;
    }
    if (standDown->stood) {
        if (!standDown->updateFar) {
            sStats.wakeNear++;
        } else if (!still) {
            sStats.wakeMoved++;
        }
    }
    if (standDown->updateFar && still) {
        sStats.keptBusy++; // far and still, so only being busy kept it from standing down
    }
    standDown->stood = 0;
    return 0;
}

void RsStandDown_SetOC(const RsStandDown* standDown, PlayState* play, Collider* collider) {
    if (!standDown->colliderFar) {
        CollisionCheck_SetOC(play, &play->colChkCtx, collider);
    }
}

/*
 * RsSettle.c - the settled floor check (sturdy-bassoon#344): RsSettle.h says what settled means and what wakes an
 * actor.
 */

#include <string.h> // memcpy, memcmp, memset

#include "RsSettle.h"
#include "RsBoat.h" // RsBoat_ExactFloorY
#include "global.h"

// How many quiet checks make an actor settled. One is too few: bgCheckFlags carries flags that last a tick, and an
// actor spawned into a wall is walked out of it over several, so one can stop it short.
#define RS_SETTLE_CHECKS 4

// BgCheck casts for the floor from this far over the feet (func_8002E2AC).
#define RS_SETTLE_FLOOR_RAY 50.0f
// More than a standing actor's gravity takes it down before its walls are checked.
#define RS_SETTLE_DIP 10.0f

s32 gRsSettleMode = RS_SETTLE_ON;
// A second. It is the longest a change nothing announces can go unseen, and costs a settled actor a twentieth of a
// full check a tick.
s32 gRsSettleRefresh = 20;

static RsSettleStats sStats;
static u32 sTick; // the tick sStats.skips and .full count
static u16 sNextPhase;

void RsSettle_GetStats(PlayState* play, RsSettleStats* out) {
    *out = sStats;
    if (sTick != play->gameplayFrames) { // no actor that uses this updated on the tick just run
        out->skips = 0;
        out->full = 0;
    }
}

void RsSettle_ResetStats(void) {
    memset(&sStats, 0, sizeof(sStats));
}

static void RsSettle_Count(u32 tick, s32 skipped) {
    if (tick != sTick) {
        sStats.skips = 0;
        sStats.full = 0;
        sTick = tick;
    }
    if (skipped) {
        sStats.skips++;
    } else {
        sStats.full++;
    }
}

static s32 RsSettle_Moved(const RsSettle* settle, const Actor* actor) {
    return actor->world.pos.x != settle->pos.x || actor->world.pos.y != settle->pos.y ||
           actor->world.pos.z != settle->pos.z || actor->speedXZ != 0.0f || actor->velocity.y != settle->velocityY ||
           actor->gravity != settle->gravity || actor->bgCheckFlags != settle->bgCheckFlags;
}

// Another collider pushed it since its last update.
static s32 RsSettle_Pushed(const Actor* actor) {
    const Vec3f* push = &actor->colChkInfo.displacement;

    return push->x != 0.0f || push->y != 0.0f || push->z != 0.0f;
}

s32 RsSettle_IsStill(const RsSettle* settle, const Actor* actor) {
    return settle->quiet >= RS_SETTLE_CHECKS && !RsSettle_Moved(settle, actor) && !RsSettle_Pushed(actor);
}

// What wakes a settled actor this tick, or RS_SETTLE_WAKE_COUNT for nothing.
static RsSettleWake RsSettle_Wake(const RsSettle* settle, const Actor* actor, u32 tick, f32 wallCheckRadius) {
    Vec3f middle;

    if (RsSettle_Moved(settle, actor)) {
        return RS_SETTLE_WAKE_MOVED;
    }
    if (RsSettle_Pushed(actor)) {
        return RS_SETTLE_WAKE_PUSHED;
    }
    if (tick != settle->lastTick + 1) {
        return RS_SETTLE_WAKE_RESUMED;
    }
    // Everything the check can touch: the floor ray over the feet, and the wall sphere, centred on it or just under.
    middle = actor->world.pos;
    middle.y += RS_SETTLE_FLOOR_RAY * 0.5f;
    if (DynaPoly_ChangedNear(&middle, RS_SETTLE_FLOOR_RAY * 0.5f + RS_SETTLE_DIP + wallCheckRadius)) {
        return RS_SETTLE_WAKE_DYNA;
    }
    if ((tick + settle->phase) % (u32)gRsSettleRefresh == 0) {
        return RS_SETTLE_WAKE_REFRESH;
    }
    return RS_SETTLE_WAKE_COUNT;
}

void RsSettle_FullCheck(PlayState* play, Actor* actor, f32 wallCheckHeight, f32 wallCheckRadius, f32 ceilingCheckHeight,
                        s32 flags) {
    if ((actor->bgCheckFlags & BGCHECKFLAG_GROUND) && actor->floorBgId != BGCHECK_SCENE &&
        func_800433A4(&play->colCtx, actor->floorBgId, actor)) {
        // Carried. The check measures this tick's move from here, and must not carry it again: it does so by
        // floorBgId, which it then sets afresh.
        actor->prevPos = actor->world.pos;
        actor->floorBgId = BGCHECK_SCENE;
        if (actor->speedXZ == 0.0f && !RsSettle_Pushed(actor)) {
            flags &= ~1; // no wall check
            actor->bgCheckFlags &= ~BGCHECKFLAG_WALL;
        }
    }
    Actor_MoveXZGravity(actor);
    Actor_UpdateBgCheckInfo(play, actor, wallCheckHeight, wallCheckRadius, ceilingCheckHeight, flags);
    // Standing on it: grounded also covers up to 11 over a floor that is dropping away.
    if ((actor->bgCheckFlags & BGCHECKFLAG_GROUND) && actor->floorBgId != BGCHECK_SCENE &&
        actor->world.pos.y == actor->floorHeight) {
        actor->floorHeight = RsBoat_ExactFloorY(play, actor->floorPoly, actor->floorBgId, actor->world.pos.x,
                                                actor->world.pos.z, actor->floorHeight);
        actor->world.pos.y = actor->floorHeight;
    }
}

void RsSettle_MoveAndCheck(RsSettle* settle, PlayState* play, Actor* actor, f32 wallCheckHeight, f32 wallCheckRadius,
                           f32 ceilingCheckHeight, s32 flags) {
    const u32 tick = play->gameplayFrames; // counts only ticks that update actors, so a pause is not a gap
    const s32 wasSettled = settle->quiet >= RS_SETTLE_CHECKS;
    s32 skip = 0;
    s32 changed;
    Actor before;

    if (gRsSettleMode != RS_SETTLE_OFF && wasSettled) {
        const RsSettleWake wake = RsSettle_Wake(settle, actor, tick, wallCheckRadius);

        if (wake == RS_SETTLE_WAKE_COUNT) {
            skip = 1;
        } else {
            sStats.wakes[wake]++;
        }
    }
    settle->lastTick = tick;
    RsSettle_Count(tick, skip);
    if (skip && gRsSettleMode == RS_SETTLE_ON) {
        return;
    }

    // The whole Actor, padding and all, so that no field the pair writes can be missed. memcpy rather than `=`, which
    // need not copy the padding between fields.
    memcpy(&before, actor, sizeof(before));
    RsSettle_FullCheck(play, actor, wallCheckHeight, wallCheckRadius, ceilingCheckHeight, flags);
    changed = memcmp(&before, actor, sizeof(before)) != 0;

    if (skip && changed) {
        sStats.mismatches++;
    }
    // Nor while it is pushed: a push can leave it where it stands but marked as touching a wall, and the first check
    // without the push clears the mark.
    if (changed || RsSettle_Pushed(actor) || !(actor->bgCheckFlags & BGCHECKFLAG_GROUND) ||
        actor->floorBgId != BGCHECK_SCENE ||
        ((actor->bgCheckFlags & BGCHECKFLAG_WALL) && actor->wallBgId != BGCHECK_SCENE)) {
        settle->quiet = 0;
        return;
    }
    if (!wasSettled && ++settle->quiet >= RS_SETTLE_CHECKS) {
        settle->phase = sNextPhase++;
    }
    // Remembered after every quiet check, not only the one that settles it: an actor put down at the same height
    // elsewhere on its floor is still settled, and must not be compared with where it stood before.
    settle->pos = actor->world.pos;
    settle->velocityY = actor->velocity.y;
    settle->gravity = actor->gravity;
    settle->bgCheckFlags = actor->bgCheckFlags;
}

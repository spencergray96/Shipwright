/*
 * RsSettle.c - the settled floor check (sturdy-bassoon#344): RsSettle.h says what settled means and what wakes an
 * actor.
 */

#include <string.h> // memcpy, memcmp, memset

#include "RsSettle.h"
#include "global.h"

// How many quiet checks make an actor settled. One is too few: bgCheckFlags carries flags that last a tick, and an
// actor spawned into a wall is walked out of it over several, so one froze a few up to 18 units short of where the full
// check leaves them. With four, 600 actors in two crowds ended where they do without the skip, to the bit.
#define RS_SETTLE_CHECKS 4

// BgCheck casts for the floor from this far over the feet (func_8002E2AC).
#define RS_SETTLE_FLOOR_RAY 50.0f

s32 gRsSettleMode = RS_SETTLE_ON;
// A second. It is the longest a change nothing announces can go unseen, and costs a settled actor a twentieth of a
// full check a tick.
s32 gRsSettleRefresh = 20;

static RsSettleStats sStats;
static u32 sTickSkips;
static u32 sTickFull;
static u32 sTick;
static u16 sNextPhase;

void RsSettle_GetStats(RsSettleStats* out) {
    *out = sStats;
}

void RsSettle_ResetStats(void) {
    memset(&sStats, 0, sizeof(sStats));
}

static void RsSettle_Count(u32 tick, s32 skipped) {
    if (tick != sTick) { // the first of a new tick: the last one's counts are whole
        sStats.skips = sTickSkips;
        sStats.full = sTickFull;
        sTickSkips = 0;
        sTickFull = 0;
        sTick = tick;
    }
    if (skipped) {
        sTickSkips++;
    } else {
        sTickFull++;
    }
}

// What wakes a settled actor this tick, or RS_SETTLE_WAKE_COUNT for nothing.
static RsSettleWake RsSettle_Wake(const RsSettle* settle, const Actor* actor, u32 tick, f32 wallCheckRadius) {
    const Vec3f* push = &actor->colChkInfo.displacement;
    Vec3f middle;

    if (actor->world.pos.x != settle->pos.x || actor->world.pos.y != settle->pos.y ||
        actor->world.pos.z != settle->pos.z || actor->speedXZ != 0.0f || actor->velocity.y != settle->velocityY ||
        actor->gravity != settle->gravity || actor->bgCheckFlags != settle->bgCheckFlags) {
        return RS_SETTLE_WAKE_MOVED;
    }
    if (push->x != 0.0f || push->y != 0.0f || push->z != 0.0f) {
        return RS_SETTLE_WAKE_PUSHED;
    }
    // Everything the check can touch: the floor ray over the feet, and the wall sphere, whose centre is on that ray.
    middle = actor->world.pos;
    middle.y += RS_SETTLE_FLOOR_RAY * 0.5f;
    if (DynaPoly_RebuiltNear(&middle, RS_SETTLE_FLOOR_RAY * 0.5f + wallCheckRadius)) {
        return RS_SETTLE_WAKE_DYNA;
    }
    if ((tick + settle->phase) % (u32)gRsSettleRefresh == 0) {
        return RS_SETTLE_WAKE_REFRESH;
    }
    return RS_SETTLE_WAKE_COUNT;
}

void RsSettle_MoveAndCheck(RsSettle* settle, PlayState* play, Actor* actor, f32 wallCheckHeight, f32 wallCheckRadius,
                           f32 ceilingCheckHeight, s32 flags) {
    const u32 tick = play->state.frames;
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
    RsSettle_Count(tick, skip);
    if (skip && gRsSettleMode == RS_SETTLE_ON) {
        return;
    }

    // The whole Actor, padding and all, so that no field the pair writes can be missed. memcpy rather than `=`, which
    // need not copy the padding between fields.
    memcpy(&before, actor, sizeof(before));
    Actor_MoveXZGravity(actor);
    Actor_UpdateBgCheckInfo(play, actor, wallCheckHeight, wallCheckRadius, ceilingCheckHeight, flags);
    changed = memcmp(&before, actor, sizeof(before)) != 0;

    if (skip && changed) {
        sStats.mismatches++;
    }
    if (changed || !(actor->bgCheckFlags & BGCHECKFLAG_GROUND) || actor->floorBgId != BGCHECK_SCENE ||
        ((actor->bgCheckFlags & BGCHECKFLAG_WALL) && actor->wallBgId != BGCHECK_SCENE)) {
        settle->quiet = 0;
        return;
    }
    if (!wasSettled && ++settle->quiet >= RS_SETTLE_CHECKS) {
        settle->phase = sNextPhase++;
    }
    // Remembered after every quiet check, not only the one that settles it: an actor put down exactly on another floor
    // is still settled, and must not be compared with where it stood before.
    settle->pos = actor->world.pos;
    settle->velocityY = actor->velocity.y;
    settle->gravity = actor->gravity;
    settle->bgCheckFlags = actor->bgCheckFlags;
}

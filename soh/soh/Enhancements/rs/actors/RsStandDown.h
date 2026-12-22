#ifndef SOH_RS_STAND_DOWN_H
#define SOH_RS_STAND_DOWN_H

#include "z64.h"
#include "RsSettle.h"

#ifdef __cplusplus
extern "C" {
#endif

// THE FAR-ACTOR STAND-DOWN (sturdy-bassoon#345). What an actor that only waits for Link - to be talked to, walked into,
// picked up - may leave out while he is far away. Two gates, each at its own distance from LINK, never from the camera,
// so one beside him but out of view is as solid and as ready to talk as one he is looking at:
//
//   THE COLLIDER, past gRsStandDownColliderDist: it is not put on the OC list. The list holds
//   COLLISION_CHECK_OC_MAX for the whole scene in the order actors update, so a crowd across the map filled it and the
//   ones refused could be the ones beside Link, who then walked through them.
//
//   THE UPDATE, past gRsStandDownUpdateDist: the whole update returns at once, if the actor is idle and still. Idle is
//   the caller's to say. Still is RsSettle_IsStill: a teleport, a throw or a push gets a full update however far away.
//
// A gate that has closed opens again only gRsStandDownBand nearer than it closed, so an actor on the line does not
// flicker. Both are read afresh every tick: Link arriving by any means opens them on that same tick, and the settled
// floor check then runs in full once (RS_SETTLE_WAKE_RESUMED). If a whole crowd comes into range on one tick, they all
// pay it on that tick; that is one tick of what every tick cost without the settled check, and needs a teleport.
//
// NOT GATED: an actor's draw (its model's pose comes from a clock in the draw, so it still animates), and all that
// Actor_UpdateAll does around an update (distance to Link, targeting, the update hooks).
//
// The distance is 3-D. An actor on the storey above Link is near, on purpose: he is one stair or fall from it.

// One actor's memory. Lives in the actor's own struct, so a spawn starts it zeroed: near, and awake.
typedef struct RsStandDown {
    u8 colliderFar;
    u8 updateFar;
    u8 stood; // its last update returned at once
} RsStandDown;

// For this session only, set by `agenttest standdown`. The defaults are what every launch plays with.
extern s32 gRsStandDown; // 0: both gates stay open
// World units, 0 <= band <= collider <= update. Well past anything Link reaches: a talk is offered at 110.
extern f32 gRsStandDownColliderDist;
extern f32 gRsStandDownUpdateDist;
extern f32 gRsStandDownBand;

typedef struct RsStandDownStats {
    u32 updates;   // over the tick just run: updates that asked
    u32 stood;     // of those, the ones that returned at once
    u32 offList;   // of those, the ones that kept their collider off the list, stood down or not
    u32 closes;    // the rest since RsStandDown_ResetStats: colliders taken off the list
    u32 opens;     // colliders put back on it
    u32 downs;     // actors that stood down
    u32 wakeNear;  // ones that came back because Link came near
    u32 wakeMoved; // ones that came back because they were moved, thrown or pushed
    u32 keptBusy;  // updates a far, still actor ran because it was not idle
} RsStandDownStats;

// Between ticks: during one, the first three are only as far as it has got.
void RsStandDown_GetStats(PlayState* play, RsStandDownStats* out);
void RsStandDown_ResetStats(void);

// First thing in an update. 1: stand down, return at once. `idle`: the actor is waiting for Link and nothing has been
// asked of it since its last update.
s32 RsStandDown_Check(RsStandDown* standDown, const RsSettle* settle, PlayState* play, const Actor* actor, s32 idle);

// In place of CollisionCheck_SetOC, later in the same update.
void RsStandDown_SetOC(const RsStandDown* standDown, PlayState* play, Collider* collider);

#ifdef __cplusplus
}
#endif

#endif // SOH_RS_STAND_DOWN_H

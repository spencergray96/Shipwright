#ifndef SOH_RS_SETTLE_H
#define SOH_RS_SETTLE_H

#include <stdint.h>

#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

// THE SETTLED FLOOR CHECK (sturdy-bassoon#344). An actor standing still pays for a floor raycast and a wall check
// every tick (Actor_UpdateBgCheckInfo, 9-25 us on the reference machine) only to land on the floor it already stands
// on. RsSettle_MoveAndCheck takes the place of an update's Actor_MoveXZGravity + Actor_UpdateBgCheckInfo pair and runs
// neither while the actor is settled. The two go together: the move adds gravity every tick and only the check takes
// it back out.
//
// SETTLED: RS_SETTLE_CHECKS full checks in a row left every byte of the Actor as they found it, with the actor on the
// scene's own floor, touching no dynapoly wall and pushed by nothing. So a skipped tick writes nothing the full one
// would have written. An actor on a lift, a boat or any other dynapoly floor never settles: it is carried, and its
// floor can go away.
//
// IT WAKES, on the same tick, when something other than this pair moved it or changed what the pair would do
// (RsSettleWake). Nothing announces a change of the scene's own collision or of a water surface; no actor here reads
// the water fields, and the refresh picks either up within gRsSettleRefresh ticks. Rising water is the one thing a
// skipped tick can hold back that is seen: the three ripples of water first covering an actor.
//
// For an actor whose update calls the pair once, with the same arguments every time.

// Why a settled actor ran the full check, counted by RsSettleStats.
typedef enum RsSettleWake {
    RS_SETTLE_WAKE_MOVED,   // its position, speed, fall speed, gravity or bgCheckFlags changed since the last check
    RS_SETTLE_WAKE_PUSHED,  // another collider pushed it (colChkInfo.displacement)
    RS_SETTLE_WAKE_DYNA,    // a dynapoly body beside it moved, appeared or went away (DynaPoly_ChangedNear)
    RS_SETTLE_WAKE_RESUMED, // it did not check last tick (an ocarina froze it, or it stood down far from Link,
                            // RsStandDown.h), so a wake may have been missed
    RS_SETTLE_WAKE_REFRESH, // its turn: one full check every gRsSettleRefresh ticks
    RS_SETTLE_WAKE_COUNT
} RsSettleWake;

// One actor's memory. Lives in the actor's own struct, so a spawn starts it zeroed: not settled.
typedef struct RsSettle {
    Vec3f pos; // the actor as the last full check left it
    f32 velocityY;
    f32 gravity;
    u32 lastTick; // the tick it last came to the check on, skipped or not
    u16 bgCheckFlags;
    u16 phase; // which tick of the refresh interval is its own, handed out in turn as actors settle
    u8 quiet;  // full checks in a row that changed nothing, up to RS_SETTLE_CHECKS, which is settled
} RsSettle;

typedef enum RsSettleMode {
    RS_SETTLE_OFF,   // the full check every tick, by every actor that updates (RsStandDown.h: a far one may not)
    RS_SETTLE_ON,    // the default: a settled actor skips it
    RS_SETTLE_VERIFY // run it on the ticks a skip would have taken, and count the ones that changed the actor
} RsSettleMode;

// For this session only, set by `agenttest settle`. The defaults are what every launch plays with.
extern s32 gRsSettleMode;
extern s32 gRsSettleRefresh; // ticks between a settled actor's full checks, at least 1

typedef struct RsSettleStats {
    u32 skips;                       // over the tick just run: updates that skipped, or in verify mode would have
    u32 full;                        // over the tick just run: updates that ran the full check for any other reason
    u32 wakes[RS_SETTLE_WAKE_COUNT]; // the rest since RsSettle_ResetStats
    u32 mismatches;                  // verify mode only: must stay 0, but for a water surface that moves
} RsSettleStats;

// Between ticks: during one, skips and full are only as far as it has got.
void RsSettle_GetStats(PlayState* play, RsSettleStats* out);
void RsSettle_ResetStats(void);

void RsSettle_MoveAndCheck(RsSettle* settle, PlayState* play, Actor* actor, f32 wallCheckHeight, f32 wallCheckRadius,
                           f32 ceilingCheckHeight, s32 flags);

// 1 while the actor is settled and nothing has moved, thrown or pushed it since its last check. It does not ask about
// dynapoly bodies: whoever leaves the check out on this answer owes a full one when it comes back, which the gap in
// lastTick gives it.
s32 RsSettle_IsStill(const RsSettle* settle, const Actor* actor);

#ifdef __cplusplus
}
#endif

#endif // SOH_RS_SETTLE_H

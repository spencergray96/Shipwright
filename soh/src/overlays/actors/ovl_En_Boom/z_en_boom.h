#ifndef Z_EN_BOOM_H
#define Z_EN_BOOM_H

#include <libultraship/libultra.h>
#include "global.h"

struct EnBoom;

typedef void (*EnBoomActionFunc)(struct EnBoom*, PlayState*);

typedef struct EnBoom {
    /* 0x0000 */ Actor actor;
    /* 0x014C */ ColliderQuad collider;
    /* 0x01CC */ Actor* moveTo; // actor boomerang moves toward
    /* 0x01D0 */ Actor* grabbed; // actor grabbed by the boomerang
    /* 0x01D4 */ u8 returnTimer; // returns to Link when 0
    /* 0x01D5 */ u8 activeTimer; // increments once every update
    /* 0x01D8 */ s32 effectIndex;
    /* 0x01DC */ WeaponInfo boomerangInfo;
    /* 0x01F8 */ EnBoomActionFunc actionFunc;
} EnBoom; // size = 0x01FC

// #region SOH [Fork] The mod's own boomerang (sturdy-bassoon#320), a piece of gear (RsGear.h). It is this same actor, thrown
// with params EN_BOOM_GEAR; vanilla's is 0, and nothing below touches that one. Every item the gear boomerang touches rides
// along, instead of the first turning it back, and all of them are given to Link as he catches it. An item says who has it
// with its own `child`: the boomerang, then Link. No list, and no pointer followed.
#define EN_BOOM_VANILLA 0
#define EN_BOOM_GEAR 1

typedef enum EnBoomCarry {
    EN_BOOM_CARRY_FREE,
    EN_BOOM_CARRY_HELD,  // on the boomerang: it puts the item where it is, and the item does nothing else
    EN_BOOM_CARRY_GIVEN, // Link's: the item stays on him until its own pickup code has given it
} EnBoomCarry;

#ifdef __cplusplus
extern "C" {
#endif
// Asked by an item at the head of its update. An item whose boomerang went without being caught is free again.
s32 EnBoom_CarryState(PlayState* play, Actor* item);
// Whether the one in the air is the gear boomerang, which looks for items itself: they then stay off the collision list, where
// the nearest would take the hit from whatever else it reached, and turn it back.
s32 EnBoom_GearIsOut(PlayState* play);
#ifdef __cplusplus
}
#endif
// #endregion

#endif

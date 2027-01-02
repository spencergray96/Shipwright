#ifndef SOH_RS_ARROWS_H
#define SOH_RS_ARROWS_H

#include <stdint.h>

#include "z64.h"
#include "soh/cvar_prefixes.h"

// THE ARROWS OF THE GEAR BOWS (sturdy-bassoon#366): a count of their own, apart from the vanilla bow's quiver, and what
// kind they are. RsGear.h says what a gear bow is.
//
// ONE COUNT, ONE KIND. The save holds how many he has, how many he can carry and the number of the arrow TIER he has
// unlocked. A higher tier replaces the old arrows: the count stays and every arrow, in his hand or lying about, is the
// new kind from then on (the owner, 2026-12-31).
//
// A NEW TIER is a row in RsArrows.cpp's table and its assets, all found by the row's token:
//   mods/rs-props-rs_arrow_<token>.o2r   the arrow he nocks and shoots (RsWield.h)
//   rs/items/ground/<token>_1 to _5      what a drop of 1, 2, 3, 4 and 5 or more looks like (mods/rs-items.o2r)
// and a call to RsArrows_SetTier where he earns it.
//
// DROPS. func_8001F404 (z_en_item00.c), which vanilla asks what any drop should be, asks RsArrows_FromDrop first. A gear
// arrow drop is a vanilla EnItem00 whose id is ITEM00_GEAR_ARROWS plus how many, so it pops, bounces, blinks, times out,
// rides the boomerang and is taken as vanilla's do. How many, and which arrow drops become these, is kDrops.

typedef struct RsArrowTier {
    int32_t tier;      // its number. IN SAVES: append only, never renumber or reuse
    const char* token; // names its assets, above, and it on the console
    const char* name;  // RS's name, each word capitalised as OoT's item names are
    int32_t rsItemId;  // the plain, unpoisoned item its icons are drawn from
    // What sets a tier apart in play (damage, an effect) goes here. Nothing does yet: they all hit as vanilla's plain arrow.
} RsArrowTier;

#define RS_ARROWS_CAPACITY 30      // what he starts with; an upgrade is one RsArrows_SetCapacity
#define RS_ARROWS_CAPACITY_MAX 99  // two digits on the button
#define RS_ARROWS_ICONS 5          // RS draws a stack of 1, 2, 3, 4, and 5 for every larger one

#ifdef __cplusplus
extern "C" {
#endif

int32_t RsArrows_Count(void);
int32_t RsArrows_Capacity(void);
const RsArrowTier* RsArrows_Tier(void); // the unlocked one; never NULL

// Each 0, changing nothing, when out of range: 0 to the capacity, 1 to RS_ARROWS_CAPACITY_MAX, a tier in the table.
int32_t RsArrows_Set(int32_t count);
int32_t RsArrows_SetCapacity(int32_t capacity); // a count over it comes down to it
int32_t RsArrows_SetTier(int32_t tier);         // the count carries over

void RsArrows_Spend(void);          // one, shot
void RsArrows_Gain(int32_t count);  // up to the capacity; the rest is lost, as vanilla's is

// How many gear arrows this vanilla drop (an Item00Type) becomes, or 0: it stays vanilla's. Rolls each time it is asked.
int32_t RsArrows_FromDrop(int32_t dropId);
// Whether a flexible drop should be arrows, given whether vanilla thinks so: a gear bow's owner may be short of gear arrows.
int32_t RsArrows_FlexWanted(int32_t vanillaWants);

// Whether the current tier's icon for a drop of this many is packed.
int32_t RsArrows_IconFound(int32_t count);
// That icon, under the matrix already set, which faces the camera.
void RsArrows_DrawPickup(PlayState* play, int32_t count);
// How far right of its actor a pickup is drawn, in icon units (RS pixels, 36 across). The stacks lean up and to the
// right, so drawn about the icon's middle their tails sit left of the shadow; the 4 and 5 stacks fill the icon and
// have no room to be moved inside it (rs-items.json's `shiftX` moves the narrower ones further). The CVar is for tuning.
#define CVAR_RS_ARROW_PICKUP_SHIFT_X CVAR_ENHANCEMENT("RsArrowPickupShiftX")
float RsArrows_PickupShiftX(void);

// The save's part, called by RsGear.cpp's `rsGear` section.
void RsArrows_Reset(void); // a new file, or one from before gear arrows: full, of the first tier
void RsArrows_Save(void);
void RsArrows_Load(void);

#ifdef __cplusplus
}
#endif

#endif // SOH_RS_ARROWS_H

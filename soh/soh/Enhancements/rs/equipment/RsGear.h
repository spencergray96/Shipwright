#ifndef SOH_RS_GEAR_H
#define SOH_RS_GEAR_H

#include <stdint.h>

#include "z64.h"

// GEAR: RuneScape weapons that are items of their own (sturdy-bassoon#340). A piece of gear is not a skin over a vanilla
// item. It has its own item number, sits on a C button beside the vanilla bow or slingshot, and behaves as its row says
// at BOTH ages: a gear bow is a bow in young Link's hands too. RsWield.h draws it.
//
// The engine asks here wherever it would index a table by item number or ask "is he an adult?" to choose between the bow
// and the slingshot. Those calls are the whole footprint: z_player.c (what the item does, what it shoots), z_parameter.c
// (its icon and count), z_play.c (no age rule). Two more know the numbers without asking:
// gItemIcons (z_inventory.c) has a stand-in icon for each, and AdditionalReticles.cpp counts PLAYER_IA_GEAR_BOW as a bow.
//
// GEAR BOWS HAVE ARROWS OF THEIR OWN since 2026-12-31 (the owner, #366: later arrows are to be better ones, not only more).
// Until then the count was the vanilla bow's and a gear bow brought a quiver. RsArrows.h has the count, the kinds and the
// drops, and the engine asks it in z_player.c (what is left to shoot, one spent), z_parameter.c and SlotGrid.cpp (the
// digits), z_en_item00.c (the drops), Infinite/Ammo.cpp (the cheat).

// What a gear item is, to Player.
typedef enum RsGearBehaviour {
    RS_GEAR_BOW,       // aims, nocks and looses as the vanilla bow does, plain arrows only
    RS_GEAR_BOOMERANG, // thrown as the vanilla boomerang is, then flies its own way (z_en_boom.h, EN_BOOM_GEAR)
} RsGearBehaviour;

typedef struct RsGearDef {
    int32_t item;       // its item number. IN SAVES, on the C buttons: append only, never renumber or reuse
    const char* token;  // the save's key, the console's word, its held model's (rs_wield_<token>) and its icon's
    const char* name;   // RS's name, each word capitalised as OoT's item names are
    int32_t behaviour;  // RsGearBehaviour
} RsGearDef;

#ifdef __cplusplus
extern "C" {
#endif

int32_t RsGear_Count(void);
const RsGearDef* RsGear_At(int32_t index);      // NULL out of range
const RsGearDef* RsGear_Def(int32_t item);      // NULL when that item number is no gear
const RsGearDef* RsGear_ByToken(const char* token);

int32_t RsGear_Owned(int32_t item);
// Owned from now on.
void RsGear_Give(int32_t item);
// Off every button at both ages.
void RsGear_Unequip(int32_t item);
// That, and no longer owned.
void RsGear_Take(int32_t item);
// Puts it on a button (1 C-left, 2 C-down, 3 C-right) of the age Link is now, off any other. Each age keeps its own
// buttons, as with vanilla items. 0 when he does not own it or there is no such button.
int32_t RsGear_Equip(int32_t item, int32_t button);

// The PLAYER_IA_ that Player holds it as; PLAYER_IA_NONE when it is no gear.
int32_t RsGear_ItemAction(int32_t item);
int32_t RsGear_IsBow(int32_t item);
// Whether the boomerang in his hand is gear. Both kinds are held as PLAYER_IA_BOOMERANG, so the action cannot say.
int32_t RsGear_HoldsBoomerang(Player* player);
// The gear bow in this player's hand, or NULL.
const RsGearDef* RsGear_HeldBy(Player* player);
// Whether Link owns a gear bow, so gear arrows are of use to him.
int32_t RsGear_OwnsBow(void);

// Its icon's archive path (RS_ITEM_ICON_W x RS_ITEM_ICON_H, RGBA16, loaded as a tile), or NULL when it is no gear or its
// icon is not packed.
const char* RsGear_IconPath(int32_t item);
// Draws a button's icon at x, y, `width` square, in the HUD's overlay list, with the colour and alpha already set. 0 when
// it is no gear or its icon is not packed (mods/rs-items.o2r): the caller draws gItemIcons' stand-in.
int32_t RsGear_DrawIcon(PlayState* play, int32_t item, int32_t x, int32_t y, int32_t width);

#ifdef __cplusplus
}
#endif

#endif // SOH_RS_GEAR_H

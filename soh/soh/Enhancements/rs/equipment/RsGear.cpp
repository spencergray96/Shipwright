// RsGear.cpp - RuneScape weapons that are items of their own (sturdy-bassoon#340). RsGear.h says what gear is.

#include "RsGear.h"
#include "RsArrows.h"

#include <cstdio>
#include <cstring>

#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/rs/items/RsItems.h"
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "macros.h"
#include "functions.h"
#include "variables.h"
extern PlayState* gPlayState;
}

namespace {

// THE GEAR LIST. Append only: `item` is in saves.
const RsGearDef kGear[] = {
    { ITEM_GEAR_FIRST + 0, "magic_shortbow", "Magic Shortbow", RS_GEAR_BOW },
    { ITEM_GEAR_FIRST + 1, "gear_boomerang", "RS Boomerang", RS_GEAR_BOOMERANG }, // vanilla's model until it has its own
    { ITEM_GEAR_FIRST + 2, "dragon_scimitar", "Dragon Scimitar", RS_GEAR_SWORD },
};
constexpr int32_t kCount = ARRAY_COUNT(kGear);
static_assert(ITEM_GEAR_FIRST + kCount - 1 <= ITEM_GEAR_LAST, "widen ITEM_GEAR_LAST, gItemIcons and its extern");

// A STAND-IN until the owner settles how Link gets each of these (a chest, a shop, a quest; sturdy-bassoon#366, #367): every
// save has them from when it is loaded, on no button. To end it for one, take it out of here.
constexpr int32_t kOnEverySave[] = { ITEM_GEAR_FIRST + 0, ITEM_GEAR_FIRST + 1, ITEM_GEAR_FIRST + 2 };

constexpr f32 kChildReach = 3000.0f; // the Kokiri Sword's, in sMeleeWeaponLengths

bool sOwned[kCount] = {};

// The icon's archive path, in an aligned row: the renderer takes an odd address for raw pixels (RsItemArt.h).
struct alignas(2) IconPath {
    char path[64];
};
IconPath sIcons[kCount];
bool sIconFound[kCount] = {};

int32_t IndexOf(int32_t item) {
    for (int32_t i = 0; i < kCount; i++) {
        if (kGear[i].item == item) {
            return i;
        }
    }
    return -1;
}

ItemEquips* const kEquips[] = { &gSaveContext.equips, &gSaveContext.childEquips, &gSaveContext.adultEquips };

// The vanilla sword an age's equipment value says he chose, as B names it.
u8 ChosenSword(const ItemEquips& equips) {
    switch ((equips.equipment & gEquipMasks[EQUIP_TYPE_SWORD]) >> gEquipShifts[EQUIP_TYPE_SWORD]) {
        case EQUIP_VALUE_SWORD_KOKIRI:
            return ITEM_SWORD_KOKIRI;
        case EQUIP_VALUE_SWORD_MASTER:
            return ITEM_SWORD_MASTER;
        case EQUIP_VALUE_SWORD_BIGGORON:
            return gSaveContext.bgsFlag == 0 &&
                           CHECK_OWNED_EQUIP_ALT(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_BROKENGIANTKNIFE)
                       ? ITEM_SWORD_KNIFE
                       : ITEM_SWORD_BGS;
        default:
            return ITEM_NONE;
    }
}

// B after its gear sword came off.
void SwordBack(ItemEquips& equips) {
    if (&equips == &gSaveContext.childEquips) {
        // What vanilla always keeps here. His equipment value says the Master Sword, which he had just drawn from the
        // pedestal when it was stored.
        equips.buttonItems[0] = ITEM_SWORD_KOKIRI;
        return;
    }
    equips.buttonItems[0] = ChosenSword(equips);
    if (equips.buttonItems[0] == ITEM_NONE && &equips == &gSaveContext.equips) {
        gSaveContext.infTable[29] = 1; // swordless, or the HUD fills the empty B again
    }
}

// Whether B's item is one a horse or a game puts there for a while.
bool IsLent(int32_t on) {
    return on == ITEM_BOW || on == ITEM_SLINGSHOT || on == ITEM_BOMBCHU || on == ITEM_FISHING_POLE;
}

// Takes gear off the buttons, at both ages: `item`, or with -1 whatever is no longer his or no longer exists.
void ClearButtons(int32_t item) {
    for (ItemEquips* equips : kEquips) {
        for (int32_t b = 0; b < (int32_t)ARRAY_COUNT(equips->buttonItems); b++) {
            const int32_t on = equips->buttonItems[b];
            const bool gear = on >= ITEM_GEAR_FIRST && on <= ITEM_GEAR_LAST;
            if (gear && (item < 0 ? RsGear_Owned(on) == 0 : on == item)) {
                if (b == 0) {
                    SwordBack(*equips);
                    continue;
                }
                equips->buttonItems[b] = ITEM_NONE;
                equips->cButtonSlots[b - 1] = SLOT_NONE;
            }
        }
    }
    // The sword put by while B is lent to something else.
    const int32_t lent = gSaveContext.buttonStatus[0];
    if (RsGear_IsSword(lent) && (item < 0 ? RsGear_Owned(lent) == 0 : lent == item)) {
        gSaveContext.buttonStatus[0] = ChosenSword(gSaveContext.equips);
    }
}

// --- the save section -------------------------------------------------------------------------------------------
//
// One flag a piece of gear, keyed by TOKEN, and since version 2 the gear bows' arrows (RsArrows.h):
//   "rsGear": { "magic_shortbow": true, "gear_boomerang": true, "dragon_scimitar": true, "arrows": 30, "arrowCapacity": 30, "arrowTier": 0 }
// A new row is a new key and reads false from an older file. A version 1 file, whose gear bow shot the vanilla bow's
// arrows, loads with a full count of its own; the vanilla count and quiver stay as they were. What is on a button is the item number in vanilla's own `equips`, which is why the
// list's numbers never change; a number no row has any more is cleared once the file is loaded.

void InitFile(bool) {
    for (bool& owned : sOwned) {
        owned = false;
    }
    RsArrows_Reset();
}

void SaveGear(SaveContext*, int, bool) {
    for (int32_t i = 0; i < kCount; i++) {
        SaveManager::Instance->SaveData(kGear[i].token, sOwned[i]);
    }
    RsArrows_Save();
}

void LoadGearV1() {
    for (int32_t i = 0; i < kCount; i++) {
        SaveManager::Instance->LoadData(kGear[i].token, sOwned[i], false);
    }
    RsArrows_Reset();
}

void LoadGearV2() {
    LoadGearV1();
    RsArrows_Load();
}

void RegisterGear() {
    // ShipInit "*" functions re-run on preset apply and config drop; AddSaveFunction asserts on a duplicate name.
    static bool sRegistered = false;
    if (sRegistered) {
        return;
    }
    sRegistered = true;
    SaveManager::Instance->AddInitFunction(InitFile);
    SaveManager::Instance->AddSaveFunction("rsGear", 2, SaveGear, true, SECTION_PARENT_NONE);
    SaveManager::Instance->AddLoadFunction("rsGear", 1, LoadGearV1);
    SaveManager::Instance->AddLoadFunction("rsGear", 2, LoadGearV2);
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnLoadGame>([](int32_t) {
        for (const int32_t item : kOnEverySave) {
            RsGear_Give(item);
        }
        ClearButtons(-1);
    });
    for (int32_t i = 0; i < kCount; i++) {
        std::snprintf(sIcons[i].path, sizeof(sIcons[i].path), "__OTR__rs/items/%s", kGear[i].token);
        sIconFound[i] =
            Ship::Context::GetRawInstance()->GetResourceManager()->LoadResourceProcess(sIcons[i].path) != nullptr;
        if (!sIconFound[i]) {
            SPDLOG_INFO("[rs_gear] no icon {} in mods/: its button shows a vanilla icon", sIcons[i].path);
        }
    }
}
RegisterShipInitFunc gearInit(RegisterGear);

} // namespace

extern "C" int32_t RsGear_Count(void) {
    return kCount;
}

extern "C" const RsGearDef* RsGear_At(int32_t index) {
    return index >= 0 && index < kCount ? &kGear[index] : nullptr;
}

extern "C" const RsGearDef* RsGear_Def(int32_t item) {
    return RsGear_At(IndexOf(item));
}

extern "C" const RsGearDef* RsGear_ByToken(const char* token) {
    for (const RsGearDef& def : kGear) {
        if (std::strcmp(def.token, token) == 0) {
            return &def;
        }
    }
    return nullptr;
}

extern "C" int32_t RsGear_Owned(int32_t item) {
    const int32_t i = IndexOf(item);
    return i >= 0 && sOwned[i];
}

extern "C" void RsGear_Give(int32_t item) {
    const int32_t i = IndexOf(item);
    if (i >= 0) {
        sOwned[i] = true;
    }
}

extern "C" void RsGear_Unequip(int32_t item) {
    if (IndexOf(item) >= 0) {
        ClearButtons(item);
    }
}

extern "C" void RsGear_Take(int32_t item) {
    const int32_t i = IndexOf(item);
    if (i >= 0) {
        sOwned[i] = false;
        RsGear_Unequip(item);
    }
}

extern "C" int32_t RsGear_Equip(int32_t item, int32_t button) {
    if (!RsGear_Owned(item) || button < 0 || button > 3 || (button == 0) != (RsGear_IsSword(item) != 0)) {
        return 0;
    }
    ItemEquips& equips = gSaveContext.equips;
    if (button == 0) {
        if (IsLent(equips.buttonItems[0])) {
            return 0;
        }
        equips.buttonItems[0] = (u8)item;
        gSaveContext.infTable[29] = 0; // not swordless
        return 1;
    }
    for (int32_t b = 1; b < (int32_t)ARRAY_COUNT(equips.buttonItems); b++) {
        if (equips.buttonItems[b] == item) {
            equips.buttonItems[b] = ITEM_NONE;
        }
    }
    equips.buttonItems[button] = (u8)item;
    equips.cButtonSlots[button - 1] = SLOT_NONE; // in no slot of the Items page
    return 1;
}

extern "C" int32_t RsGear_ItemAction(int32_t item) {
    const RsGearDef* def = RsGear_Def(item);
    if (def == nullptr) {
        return PLAYER_IA_NONE;
    }
    // A boomerang and a sword share vanilla's action: aiming, the throw, the catch and the camera all ask for the one by
    // name, and for the other the swings, its damage and the last blow on Ganon.
    switch (def->behaviour) {
        case RS_GEAR_BOW:
            return PLAYER_IA_GEAR_BOW;
        case RS_GEAR_SWORD:
            return PLAYER_IA_SWORD_MASTER;
        default:
            return PLAYER_IA_BOOMERANG;
    }
}

extern "C" int32_t RsGear_IsSword(int32_t item) {
    const RsGearDef* def = RsGear_Def(item);
    return def != nullptr && def->behaviour == RS_GEAR_SWORD;
}

extern "C" const RsGearDef* RsGear_SwordOnB(void) {
    const int32_t on = gSaveContext.equips.buttonItems[0];
    if (RsGear_IsSword(on)) {
        return RsGear_Def(on);
    }
    // B lent on horseback or in a game: its sword waits in the button's status, which is 0 or 255 otherwise. It can stay
    // there afterwards, so an empty B counts only while he is not swordless: with no bow, a horse empties it.
    const bool lent = IsLent(on) || (on == ITEM_NONE && gSaveContext.infTable[29] == 0);
    return lent && RsGear_IsSword(gSaveContext.buttonStatus[0]) ? RsGear_Def(gSaveContext.buttonStatus[0]) : nullptr;
}

extern "C" int32_t RsGear_HoldsSword(Player* player) {
    // By B alone: the action is the Master Sword's own, and a cutscene that has young Link draw his sword gives him the
    // Kokiri Sword's. Dark Link is a Player too, and holds the Master Sword.
    return gPlayState != nullptr && player == GET_PLAYER(gPlayState) &&
           (player->heldItemAction == PLAYER_IA_SWORD_MASTER || player->heldItemAction == PLAYER_IA_SWORD_KOKIRI) &&
           RsGear_SwordOnB() != nullptr;
}

extern "C" f32 RsGear_SwordReach(Player* player, f32 vanilla) {
    return LINK_IS_CHILD && RsGear_HoldsSword(player) ? kChildReach : vanilla;
}

extern "C" int32_t RsGear_SwordTrail(Player* player, int32_t vanilla) {
    return RsGear_HoldsSword(player) ? TRAIL_TYPE_DRAGON_SCIMITAR : vanilla;
}

extern "C" int32_t RsGear_IsBow(int32_t item) {
    return RsGear_ItemAction(item) == PLAYER_IA_GEAR_BOW;
}

extern "C" int32_t RsGear_HoldsBoomerang(Player* player) {
    if (player->heldItemAction != PLAYER_IA_BOOMERANG) {
        return 0;
    }
    // By the button first, as RsGear_HeldBy: heldItemId stays as it was when one boomerang follows the other. No guess after
    // that: what is not known to be gear is vanilla's.
    const int32_t button = player->heldItemButton;
    int32_t item = button >= 0 && button < (int32_t)ARRAY_COUNT(gSaveContext.equips.buttonItems)
                       ? gSaveContext.equips.buttonItems[button]
                       : ITEM_NONE;
    if (item != ITEM_BOOMERANG && RsGear_Def(item) == nullptr) {
        item = player->heldItemId;
    }
    const RsGearDef* def = RsGear_Def(item);
    return def != nullptr && def->behaviour == RS_GEAR_BOOMERANG;
}

extern "C" const RsGearDef* RsGear_HeldBy(Player* player) {
    if (player->heldItemAction != PLAYER_IA_GEAR_BOW) {
        return nullptr;
    }
    // By the button it was drawn with first: Player leaves heldItemId alone when one bow follows another (#353).
    const int32_t button = player->heldItemButton;
    if (button >= 0 && button < (int32_t)ARRAY_COUNT(gSaveContext.equips.buttonItems) &&
        RsGear_IsBow(gSaveContext.equips.buttonItems[button])) {
        return RsGear_Def(gSaveContext.equips.buttonItems[button]);
    }
    if (RsGear_IsBow(player->heldItemId)) {
        return RsGear_Def(player->heldItemId);
    }
    for (int32_t i = 0; i < kCount; i++) {
        if (sOwned[i] && kGear[i].behaviour == RS_GEAR_BOW) {
            return &kGear[i];
        }
    }
    return nullptr;
}

extern "C" int32_t RsGear_OwnsBow(void) {
    for (int32_t i = 0; i < kCount; i++) {
        if (sOwned[i] && kGear[i].behaviour == RS_GEAR_BOW) {
            return 1;
        }
    }
    return 0;
}

extern "C" const char* RsGear_IconPath(int32_t item) {
    const int32_t i = IndexOf(item);
    return i >= 0 && sIconFound[i] ? sIcons[i].path : nullptr;
}

extern "C" int32_t RsGear_DrawIcon(PlayState* play, int32_t item, int32_t x, int32_t y, int32_t width) {
    const char* icon = RsGear_IconPath(item);
    if (icon == nullptr) {
        return 0;
    }
    // RS's sprite is 36 x 32: as wide as the button's icon, and centred down it. In quarter pixels, which is what a
    // texture rectangle's corners are: whole pixels drew it up to 3% short and off centre, and the Gear page's slot,
    // a different size, rounded the other way (sturdy-bassoon#366).
    const int32_t height4 = (width * 4 * RS_ITEM_ICON_H + RS_ITEM_ICON_W / 2) / RS_ITEM_ICON_W;
    const int32_t top4 = y * 4 + (width * 4 - height4) / 2;
    OPEN_DISPS(play->state.gfxCtx);
    // A tile, not a block: LoadBlock stops at 4096 texels (RsItemPickup.c).
    gDPLoadTextureTile(OVERLAY_DISP++, (u8*)icon, G_IM_FMT_RGBA, G_IM_SIZ_16b, RS_ITEM_ICON_W, RS_ITEM_ICON_H,
                       0, 0, RS_ITEM_ICON_W - 1, RS_ITEM_ICON_H - 1, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                       G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gSPWideTextureRectangle(OVERLAY_DISP++, x << 2, top4, (x + width) << 2, top4 + height4, G_TX_RENDERTILE, 0, 0,
                            (RS_ITEM_ICON_W << 10) / width, (RS_ITEM_ICON_H << 12) / height4);
    CLOSE_DISPS(play->state.gfxCtx);
    return 1;
}

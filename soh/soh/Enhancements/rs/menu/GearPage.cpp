/*
 * GearPage.cpp - RuneScape gear on the scroll (sturdy-bassoon#340): the Items page's grid, with a slot for each row of
 * RsGear.cpp's list, in its order, but for swords: those go on B, and where they are picked is not settled
 * (sturdy-bassoon#367). A slot is empty until the piece is his. A C button puts it on that button, as an item
 * goes on one from the Items page, flying icon and all; gear has no age, so nothing here is ever grey.
 *
 * Draws through the menu's helpers only (RsMenu.h's page seam) - no OPEN_DISPS, no Gfx macro here.
 */

#include "RsMenu.h"
#include "SlotGrid.h"

#include <libultraship/bridge/consolevariablebridge.h>

#include "soh/cvar_prefixes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/Enhancements/rs/equipment/RsGear.h"
#include "soh/Enhancements/rs/items/RsItems.h"
#include "soh/Enhancements/rs/text/TextFile.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
#include "overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h"
extern PlayState* gPlayState;
}

static_assert(ITEM_GEAR_LAST - ITEM_GEAR_FIRST < RsSlotGrid_kSlots, "more gear than the page has slots");

// The gear this slot is for, or NULL.
static const RsGearDef* GearFor(int32_t slot) {
    for (int32_t i = 0; i < RsGear_Count(); i++) {
        const RsGearDef* def = RsGear_At(i);
        if (!RsGear_IsSword(def->item) && slot-- == 0) {
            return def;
        }
    }
    return nullptr;
}

// The gear he has in this slot, or NULL.
static const RsGearDef* GearIn(int32_t slot) {
    const RsGearDef* def = GearFor(slot);
    return def != nullptr && RsGear_Owned(def->item) ? def : nullptr;
}

static bool Occupied(int32_t slot) {
    return GearIn(slot) != nullptr;
}

static RsSlotGrid sGrid = { "gear", Occupied };
static int32_t sPageIndex = -1;

static void GearPageNodes(int32_t pageIndex, void* userData) {
    (void)pageIndex;
    (void)userData;
    RsSlotGrid_Nodes(&sGrid);
}

static bool OnAButton(int32_t item) {
    const int32_t buttons = CVarGetInteger(CVAR_ENHANCEMENT("DpadEquips"), 0) != 0
                                ? (int32_t)ARRAY_COUNT(gSaveContext.equips.buttonItems)
                                : 4;
    for (int32_t b = 1; b < buttons; b++) {
        if (gSaveContext.equips.buttonItems[b] == item) {
            return true;
        }
    }
    return false;
}

static void GearPageDraw(struct PlayState* play, int32_t pageIndex, void* userData) {
    (void)play;
    (void)pageIndex;
    (void)userData;
    RsVanilla_DrawTracks(&sGrid.tracks);
    for (int32_t slot = 0; slot < RsSlotGrid_kSlots; slot++) {
        const RsGearDef* def = GearIn(slot);
        if (def == nullptr) {
            continue;
        }
        if (OnAButton(def->item)) {
            RsSlotGrid_DrawOutline(slot);
        }
        const char* icon = RsGear_IconPath(def->item);
        if (icon != nullptr) {
            // RS's sprite is 36 x 32: as wide as the slot, and centred down it, as on its button.
            RsMenu_DrawIconInSlot(icon, RS_MENU_TEX_RS_ITEM, RS_ITEM_ICON_W, RS_ITEM_ICON_H, RsSlotGrid_X(slot),
                                  RsSlotGrid_Y(slot), RsSlotGrid_kIcon, 255, 255, 255, 255, false);
        } else {
            RsMenu_DrawIcon(gItemIcons[def->item], RS_MENU_TEX_RGBA32, 32, 32, RsSlotGrid_X(slot), RsSlotGrid_Y(slot),
                            RsSlotGrid_kIcon, RsSlotGrid_kIcon, 255, 255, 255, 255, false);
        }
        if (RsGear_IsBow(def->item)) {
            RsSlotGrid_DrawGearArrows(slot);
        }
    }
}

static void GearPageInput(int32_t pageIndex, int32_t level, uint16_t press, int32_t navY, void* userData) {
    (void)pageIndex;
    (void)navY;
    (void)userData;
    if (level != 0 || gPlayState == nullptr ||
        (press & RsVanilla_EquipButtons(gPlayState->state.input[0].cur.button)) == 0) {
        return;
    }
    const RsMenuCursorNode* node = RsMenu_CursorAt(RsMenu_CursorIndex());
    const int32_t slot = node != nullptr ? RsSlotGrid_SlotOf(sGrid, node->id) : -1;
    if (slot < 0) {
        return;
    }
    const RsGearDef* def = GearIn(slot);
    if (def == nullptr) {
        RsMenu_PlaySfxId(NA_SE_SY_ERROR);
        return;
    }
    // The hook is how SoH's ItemUnequip takes a press on the button that already holds it.
    if (GameInteractor_Should(VB_EQUIP_ITEM_TO_C_BUTTON, true, gPlayState, (u16)SLOT_NONE, (u16)def->item)) {
        const int16_t x = RsSlotGrid_X(slot);
        const int16_t y = RsSlotGrid_Y(slot);
        RsVanilla_BeginEquip(press, (u16)def->item, SLOT_NONE, x, y, x, y);
    }
}

static void GearPageName(int32_t pageIndex, const RsMenuCursorNode* node, RsMenuNameInfo* info, void* userData) {
    (void)pageIndex;
    (void)userData;
    const int32_t slot = RsSlotGrid_SlotOf(sGrid, node->id);
    const RsGearDef* def = slot >= 0 ? GearIn(slot) : nullptr;
    info->alternates = true;
    info->subState = RsVanilla_EquipSubState();
    if (def != nullptr) {
        info->item = def->item;
        // Must outlive the draw, and the next call is the next tick's.
        static std::string sName;
        sName = RsTextFile_Name(std::string("gear.") + def->token + ".name", def->name);
        info->nameText = sName.c_str();
        info->prompt = RS_MENU_PROMPT_C_EQUIP;
    }
}

static void GearPageHud(int32_t pageIndex, uint8_t status[9], void* userData) {
    (void)pageIndex;
    (void)userData;
    RsVanilla_HudButtons(PAUSE_ITEM, status);
}

int32_t RsMenuGearPage_Register() {
    RsMenuPage page;
    page.id = "gear";
    page.title = "Gear";
    page.draw = GearPageDraw;
    page.nodes = GearPageNodes;
    page.input = GearPageInput;
    page.claim = RsVanilla_ClaimEquipDpad;
    page.stickModel = RS_MENU_STICK_KALEIDO_SEQUENTIAL;
    page.hud = GearPageHud;
    page.name = GearPageName;
    page.toText = "To Gear";
    sPageIndex = RsMenu_RegisterPageStruct(page);
    return sPageIndex;
}

void RsMenuGearPage_Describe(RsMenuPortInfo* info) {
    info->pageId = "gear";
    info->pageIndex = sPageIndex;
    RsSlotGrid_Describe(sGrid, info);
    for (RsMenuSlotInfo& s : info->slots) {
        const RsGearDef* def = GearFor(s.slot);
        if (def != nullptr) {
            s.item = def->item;
            s.itemName = RsVanilla_ItemToken(s.item);
        }
    }
}

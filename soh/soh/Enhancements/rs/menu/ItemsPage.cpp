/*
 * ItemsPage.cpp - vanilla's Select Item page, ported onto the scroll (sturdy-bassoon#111 stage 8).
 * Positions and movement are SlotGrid.cpp's, which the Gear page shares; contents from
 * gSaveContext.inventory, equipping from KaleidoScope_SetupItemEquip/UpdateItemEquip. VanillaPages.h
 * has what the three ports share.
 *
 * Draws through the menu's helpers only (RsMenu.h's page seam) - no OPEN_DISPS, no Gfx macro here.
 *
 * NOT PORTED, on purpose: the cursor's own look (the menu's yellow box stands in for kaleido's corners
 * and its 2-unit icon zoom), SoH's item-cycling extras (mask select, rando trade cycling, Roc's
 * Feather). The name panel under the scroll is NamePanel.cpp's since #132; this page says what it names.
 * The flying-icon equip animation IS ported since #125 (EquipFlight.cpp): the equip lands, and the save
 * changes, when the icon reaches its button.
 * Also kaleido's `cursorItem == PAUSE_ITEM_NONE` -> `stickRelX = 40` (z_kaleido_item.c:460-461), which
 * walks the cursor right with no input: that value only marks the page arrows, which here are hands.
 *
 * Author: Spencer (with Claude)
 * Created: 2026-09-21
 */

#include "VanillaPagesInternal.h"
#include "RsMenu.h"
#include "SlotGrid.h"

#include <libultraship/bridge/consolevariablebridge.h>

#include "soh/cvar_prefixes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
#include "overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h"
extern PlayState* gPlayState;
}

static bool Occupied(int32_t slot) {
    return gSaveContext.inventory.items[slot] != ITEM_NONE;
}

static RsSlotGrid sGrid = { "items", Occupied };
static int32_t sPageIndex = -1;

static void ItemsPageNodes(int32_t pageIndex, void* userData) {
    (void)pageIndex;
    (void)userData;
    RsSlotGrid_Nodes(&sGrid);
}

// The ammo counts, kaleido's gAmmoItems (z_kaleido_item.c:12) - which of the first 15 slots show a
// count - and SoH's BetterAmmoRendering, which counts every slot whose item uses ammo.
static bool SlotShowsAmmo(int32_t slot, bool better) {
    const int32_t item = gSaveContext.inventory.items[slot];
    if (item == ITEM_NONE) {
        return false;
    }
    if (better) {
        return item == ITEM_STICK || item == ITEM_NUT || item == ITEM_BOMB || item == ITEM_BOW ||
               item == ITEM_SLINGSHOT || item == ITEM_BOMBCHU || item == ITEM_BEAN;
    }
    return slot < 15 && gAmmoItems[slot] != ITEM_NONE;
}

// --- drawing: KaleidoScope_DrawItemSelect, z_kaleido_item.c:736-818 --------------------------------

// Every button's item that is in a slot of this page.
static void DrawEquippedOutlines() {
    const bool dpad = CVarGetInteger(CVAR_ENHANCEMENT("DpadEquips"), 0) != 0;
    for (int32_t i = 0; i < (int32_t)ARRAY_COUNT(gSaveContext.equips.cButtonSlots); i++) {
        const int32_t slot = gSaveContext.equips.cButtonSlots[i];
        const int32_t item = gSaveContext.equips.buttonItems[i + 1];
        if (slot == SLOT_NONE || slot >= RsSlotGrid_kSlots || (i >= 3 && !dpad)) {
            continue;
        }
        if (item == ITEM_NONE || (item >= ITEM_SHIELD_DEKU && item <= ITEM_BOOTS_HOVER)) {
            continue;
        }
        RsSlotGrid_DrawOutline(slot);
    }
}

static void ItemsPageDraw(struct PlayState* play, int32_t pageIndex, void* userData) {
    (void)play;
    (void)pageIndex;
    (void)userData;
    RsVanilla_DrawTracks(&sGrid.tracks);
    DrawEquippedOutlines();
    for (int32_t slot = 0; slot < RsSlotGrid_kSlots; slot++) {
        const int32_t item = gSaveContext.inventory.items[slot];
        if (item == ITEM_NONE) {
            continue;
        }
        RsMenu_DrawIcon(gItemIcons[item], RS_MENU_TEX_RGBA32, 32, 32, RsSlotGrid_X(slot), RsSlotGrid_Y(slot),
                        RsSlotGrid_kIcon, RsSlotGrid_kIcon, 255, 255, 255, 255, !CHECK_AGE_REQ_ITEM(item));
    }
    const bool better = CVarGetInteger(CVAR_ENHANCEMENT("BetterAmmoRendering"), 0) != 0;
    for (int32_t slot = 0; slot < RsSlotGrid_kSlots; slot++) {
        if (SlotShowsAmmo(slot, better)) {
            const int32_t item = gSaveContext.inventory.items[slot];
            RsSlotGrid_DrawAmmo(slot, item, !CHECK_AGE_REQ_SLOT(SLOT(item)));
        }
    }
}

// --- equipping (half 2): z_kaleido_item.c:694-715 ---------------------------------------------------
//
// A C button (or a D-pad slot, under DpadEquips) with the cursor on an item: the age and sold-out
// checks, VB_EQUIP_ITEM_TO_C_BUTTON - through which SoH's ItemUnequip takes a press on the button that
// already holds the item - and then the write. The error sound where kaleido plays it.
static void ItemsPageInput(int32_t pageIndex, int32_t level, uint16_t press, int32_t navY, void* userData) {
    (void)pageIndex;
    (void)navY;
    (void)userData;
    if (level != 0 || gPlayState == nullptr) {
        return;
    }
    const uint16_t buttons = RsVanilla_EquipButtons(gPlayState->state.input[0].cur.button);
    if ((press & buttons) == 0) {
        return;
    }
    const RsMenuCursorNode* node = RsMenu_CursorAt(RsMenu_CursorIndex());
    const int32_t slot = node != nullptr ? RsSlotGrid_SlotOf(sGrid, node->id) : -1;
    if (slot < 0) {
        return;
    }
    const u16 item = gSaveContext.inventory.items[slot];
    if (CHECK_AGE_REQ_SLOT(slot) && item != ITEM_SOLD_OUT && item != ITEM_NONE) {
        if (GameInteractor_Should(VB_EQUIP_ITEM_TO_C_BUTTON, true, gPlayState, (u16)slot, item)) {
            // From the slot's drawn top-left - kaleido's itemVtx corner, inset 2 like it - and via the
            // Bow's slot (3, kaleido's itemVtx[12]) if a magic arrow's effect runs.
            RsVanilla_BeginEquip(press, item, (u16)slot, RsSlotGrid_X(slot), RsSlotGrid_Y(slot),
                                 RsSlotGrid_X(SLOT_BOW), RsSlotGrid_Y(SLOT_BOW));
        }
    } else {
        RsMenu_PlaySfxId(NA_SE_SY_ERROR);
    }
}

// #132: what the name panel says on this page - KaleidoScope_DrawItemSelect's cursorItem and nameColorSet
// (z_kaleido_item.c:442, :676-688) and UpdateNamePanel's item-page rules. The timer always runs here
// (:2509); the C prompt shows unless PauseAnyCursor has put the cursor on an empty slot (:2292-2294), which is
// also the one way to be named nothing (:2452-2458).
static void ItemsPageName(int32_t pageIndex, const RsMenuCursorNode* node, RsMenuNameInfo* info, void* userData) {
    (void)pageIndex;
    (void)userData;
    const int32_t slot = RsSlotGrid_SlotOf(sGrid, node->id);
    if (slot < 0) {
        return;
    }
    const int32_t item = gSaveContext.inventory.items[slot];
    info->item = item == ITEM_NONE ? -1 : item;
    info->grey = !CHECK_AGE_REQ_SLOT(slot);
    info->alternates = true;
    info->subState = RsVanilla_EquipSubState();
    info->prompt = item == ITEM_NONE ? RS_MENU_PROMPT_NONE : RS_MENU_PROMPT_C_EQUIP;
}

// #125: the HUD buttons vanilla shows on this page.
static void ItemsPageHud(int32_t pageIndex, uint8_t status[9], void* userData) {
    (void)pageIndex;
    (void)userData;
    RsVanilla_HudButtons(PAUSE_ITEM, status);
}

int32_t RsMenuItemsPage_Register() {
    RsMenuPage page;
    page.id = "items";
    page.title = "Items";
    page.draw = ItemsPageDraw;
    page.nodes = ItemsPageNodes;
    page.input = ItemsPageInput;
    page.claim = RsVanilla_ClaimEquipDpad;
    page.stickModel = RS_MENU_STICK_KALEIDO_SEQUENTIAL;
    page.hud = ItemsPageHud;
    page.ownsItemHighlight = false; // the menu's yellow box, not kaleido's corner cursor
    page.name = ItemsPageName;
    page.toLabel = RsVanilla_ToPageLabel(PAUSE_ITEM);
    sPageIndex = RsMenu_RegisterPageStruct(page);
    return sPageIndex;
}

void RsMenuItemsPage_Describe(RsMenuPortInfo* info) {
    info->pageId = "items";
    info->pageIndex = sPageIndex;
    RsSlotGrid_Describe(sGrid, info);
    for (RsMenuSlotInfo& s : info->slots) {
        s.item = gSaveContext.inventory.items[s.slot];
        s.itemName = RsVanilla_ItemToken(s.item);
        s.grey = s.owned && !CHECK_AGE_REQ_ITEM(s.item);
    }
}

#ifndef SOH_RS_MENU_VANILLA_PAGES_INTERNAL_H
#define SOH_RS_MENU_VANILLA_PAGES_INTERNAL_H

// What the three ported pages share with each other and with VanillaPages.cpp, and nothing else
// includes. VanillaPages.h is the public, z64-free half; this one may assume z64.h has been included.

#include <stdint.h>
#include <string>

#include "VanillaPages.h"

struct PlayState;

// One page's mapping from kaleido's page-local units into the menu's 320x240 space (VanillaPages.h):
// uniform scale 1, one offset. `left`/`top` are a quad's page-local left edge and TOP edge (y up).
struct RsVanillaMap {
    int16_t offsetX;
    int16_t offsetY;
    int16_t X(int16_t left) const {
        return (int16_t)(offsetX + left);
    }
    int16_t Y(int16_t top) const {
        return (int16_t)(offsetY - top);
    }
};

// The enum token for an ITEM_ id (`ITEM_HOOKSHOT`), from SoH's own ImGui item table; a piece of gear's own token; `id_<n>` for
// anything it does not carry. Never contains a space, so it is safe mid-line in a key=value marker.
std::string RsVanilla_ItemToken(int32_t item);

// SoH's PauseAnyCursor enhancement - the cursor may stop on empty slots - exactly as kaleido reads it
// (z_kaleido_item.c:446, z_kaleido_equipment.c:205).
bool RsVanilla_PauseAnyCursor();

// Kaleido's C-button (and D-pad slot) equip, flying icon included (EquipFlight.cpp, #125). Begin is
// KaleidoScope_SetupItemEquip: the button the press names, the sound and the flight - nothing is written
// until the icon lands, a few ticks later, when the write is kaleido's own (the magic-arrow -> bow
// fixup, the swap, the equip-dupe fix, Interface_LoadItemIcon1). `slotX/slotY` is the slot's top-left
// in the menu's 320x240 space as it is drawn now, `bowX/bowY` the Bow slot's (a magic arrow's first
// stop). False when `press` names no button or a flight is already up. The caller has already done the
// age and sold-out checks and fired VB_EQUIP_ITEM_TO_C_BUTTON, exactly where kaleido does.
bool RsVanilla_BeginEquip(uint16_t press, uint16_t item, uint16_t slot, int16_t slotX, int16_t slotY, int16_t bowX,
                          int16_t bowY);
// One game tick of the flight (KaleidoScope_UpdateItemEquip); the menu calls it while it is up.
void RsVanilla_UpdateEquipFlight(PlayState* play);
// While true the menu takes no input, as kaleido takes none in its sub-state 3.
bool RsVanilla_EquipFlightActive();
// Lands a flight at once (the menu is closing under it), or does nothing.
void RsVanilla_FinishEquipFlight(PlayState* play);
// The OnInterfaceDrawItemButtonsEnd callback: the flying icon, over the HUD's buttons.
void RsVanilla_DrawEquipFlight(void* play);

// The buttons that equip on these pages this tick: C-left/C-down/C-right, plus the D-pad when SoH's
// DpadEquips is on and either DPadOnPause is off or C-up is held - kaleido's `buttonsToCheck`
// (z_kaleido_item.c:696-701). `cur` is the held mask, for the C-up test.
uint16_t RsVanilla_EquipButtons(uint16_t cur);

// The ported pages' `claim` callback: when the D-pad is an equip button (above), it is the page's and
// the cursor does not walk on it - kaleido's DpadEquips never moves the cursor with it.
uint16_t RsVanilla_ClaimEquipDpad(int32_t pageIndex, uint16_t held, void* userData);

// The HUD button states vanilla pause shows on a page (RsMenuPageHudFn), measured on vanilla pause
// (sturdy-bassoon docs/test-runs/2026-09-22-issue-125-pause-hud) and matching D_8082AB6C
// (z_kaleido_scope_PAL.c:906-919) as KaleidoScope_SwitchPage applies it, AssignableTunicsAndBoots
// included (:1274-1284). `kaleidoPage` is PAUSE_ITEM, PAUSE_QUEST or PAUSE_EQUIP.
void RsVanilla_HudButtons(int32_t kaleidoPage, uint8_t status[9]);

// Counts an equip the pages performed, for `menu equips`' `done=`.
void RsVanilla_CountEquip();

// #132: the "To <page>" label the name panel shows on a page arrow turning to `kaleidoPage` (PAUSE_ITEM,
// PAUSE_EQUIP or PAUSE_QUEST) - four textures by language, for a page's `toLabel`; null for any other page.
const void* const* RsVanilla_ToPageLabel(int32_t kaleidoPage);
// #132: the Items and Equipment pages' kaleido sub-state for the name panel (RsMenuNameInfo::subState): 3 while
// an equipped icon is flying, kaleido's item-equip state, else 0.
int32_t RsVanilla_EquipSubState();

// #301 (a proof of concept): rows of RS's settings-slider track under a page's slots, a notch circle (socket)
// under every slot, owned or not, no knob. VanillaPages.cpp has the assembly and why it is seam-free.
//
// A block of `rows` x `sockets`: the first row's first socket centred at (`firstX`, `firstY`) in the menu's
// 320x240 space (y down), sockets 32 apart (RsVanilla_kTrackPitch, the ports' slot pitch: the pieces are 16 units),
// rows `rowPitch` apart. Draw only from a page's draw callback, BEFORE its icons; it goes through
// RsMenu_BeginRawDraw, so the next RsMenu_Draw* call pushes its own state again.
constexpr int16_t RsVanilla_kTrackPitch = 32;
struct RsVanillaTracks {
    int16_t firstX;
    int16_t firstY;
    int16_t rowPitch;
    int32_t rows;
    int32_t sockets;
    // What the last draw did, for `menu dump`.
    int32_t quads = 0;
    int32_t missing = 0;
    uint32_t draws = 0;
};
void RsVanilla_DrawTracks(RsVanillaTracks* tracks);
// Fills `info`'s track lines; `slotOf(row, socket)` is the page's slot (cursor point) under that socket and
// `owned(slot)` whether it holds something.
void RsVanilla_DescribeTracks(const RsVanillaTracks& tracks, int32_t (*slotOf)(int32_t row, int32_t socket),
                              bool (*owned)(int32_t slot), RsMenuPortInfo* info);

// The pages, one file each. Register returns the ring index; Describe fills one port line.
int32_t RsMenuItemsPage_Register();
int32_t RsMenuEquipmentPage_Register();
int32_t RsMenuQuestStatusPage_Register();
int32_t RsMenuGearPage_Register(); // ours, not a port, and last in the ring; idempotent
void RsMenuGearPage_Describe(RsMenuPortInfo* info);
void RsMenuItemsPage_Describe(RsMenuPortInfo* info);
void RsMenuEquipmentPage_Describe(RsMenuPortInfo* info);
void RsMenuQuestStatusPage_Describe(RsMenuPortInfo* info);

#endif // SOH_RS_MENU_VANILLA_PAGES_INTERNAL_H

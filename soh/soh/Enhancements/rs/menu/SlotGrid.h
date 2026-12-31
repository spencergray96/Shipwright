#ifndef SOH_RS_MENU_SLOT_GRID_H
#define SOH_RS_MENU_SLOT_GRID_H

// Vanilla's Select Item grid, 6 slots by 4, as the Items and Gear pages both use it (SlotGrid.cpp): where a slot is, how
// the cursor walks it, the stone tracks behind it, and the marks drawn on a slot. What a slot holds is the page's.

#include <stdint.h>
#include <string>

#include "VanillaPagesInternal.h"

constexpr int32_t RsSlotGrid_kCols = 6;
constexpr int32_t RsSlotGrid_kRows = 4;
constexpr int32_t RsSlotGrid_kSlots = RsSlotGrid_kCols * RsSlotGrid_kRows;
constexpr int16_t RsSlotGrid_kIcon = 28;

// The tracks behind the grid, for RsVanilla_DrawTracks.
RsVanillaTracks RsSlotGrid_Tracks();

// One page's grid. Its cursor nodes are `<prefix>_NN`, NN the slot.
struct RsSlotGrid {
    const char* prefix;
    bool (*occupied)(int32_t slot);
    int32_t lastSlot = 0; // where the cursor last stood, and comes back to
    RsVanillaTracks tracks = RsSlotGrid_Tracks();
};

// A slot's icon box, its top-left, in the menu's 320x240 space.
int16_t RsSlotGrid_X(int32_t slot);
int16_t RsSlotGrid_Y(int32_t slot);
// The slot a cursor node is, or -1 when it is not one of this page's.
int32_t RsSlotGrid_SlotOf(const RsSlotGrid& grid, const std::string& id);
// The whole of a page's `nodes` callback.
void RsSlotGrid_Nodes(RsSlotGrid* grid);

// From a page's draw callback only. `item` is the vanilla item whose count shows; `grey` greys it for his age.
void RsSlotGrid_DrawOutline(int32_t slot);
void RsSlotGrid_DrawAmmo(int32_t slot, int32_t item, bool grey);
void RsSlotGrid_DrawGearArrows(int32_t slot); // the same for a gear bow's (RsArrows.h)

// Everything but the page's id and index, and each slot's `item`, `itemName` and `grey`.
void RsSlotGrid_Describe(const RsSlotGrid& grid, RsMenuPortInfo* info);

#endif // SOH_RS_MENU_SLOT_GRID_H

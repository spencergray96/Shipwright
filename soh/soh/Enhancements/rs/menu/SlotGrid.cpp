/*
 * SlotGrid.cpp - the Items page's 6 x 4 slot grid, for every page laid out like it: Items and Gear. Positions from
 * KaleidoScope_InitVertices, movement from KaleidoScope_DrawItemSelect, the ammo digits and the equipped outline from
 * the same file. What a slot holds is the page's.
 *
 * Draws through the menu's helpers only (RsMenu.h's page seam) - no OPEN_DISPS, no Gfx macro here.
 */

#include "SlotGrid.h"
#include "RsMenu.h"

#include <cstdio>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/Enhancements/rs/equipment/RsArrows.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
#include "textures/parameter_static/parameter_static.h"
extern const char* _gAmmoDigit0Tex[];
}

// --- geometry: KaleidoScope_InitVertices, z_kaleido_scope_PAL.c:3108-3143 --------------------------
// A 6 x 4 grid at a 32-unit pitch, x from -96 and the top row's top edge at 58, each icon inset 2 and
// 28 square. Drawn extent: x -94..94, y 56..-68 (188 x 124), which fits the 216 x 138 page rect at
// scale 1 with 14 units spare either side - the edge columns clear the hands by 20.
constexpr int32_t kCols = RsSlotGrid_kCols;
constexpr int32_t kRows = RsSlotGrid_kRows;
constexpr int32_t kSlots = RsSlotGrid_kSlots;
constexpr int16_t kPitch = 32;
constexpr int16_t kIcon = RsSlotGrid_kIcon;
static int16_t SlotLeft(int32_t slot) {
    return (int16_t)(-96 + kPitch * (slot % kCols) + 2);
}
static int16_t SlotTop(int32_t slot) {
    return (int16_t)(58 - kPitch * (slot / kCols) - 2);
}
// The mapping (VanillaPages.h): the drawn extent's centre (0, -6) onto the rect's centre (160, 120).
constexpr RsVanillaMap kMap = { 160, 114 };

int16_t RsSlotGrid_X(int32_t slot) {
    return kMap.X(SlotLeft(slot));
}

int16_t RsSlotGrid_Y(int32_t slot) {
    return kMap.Y(SlotTop(slot));
}

// --- movement: KaleidoScope_DrawItemSelect, z_kaleido_item.c:457-671 -------------------------------
//
// Each function below is one of kaleido's cursor branches with pauseCtx's cursor replaced by locals,
// run from `start` - so it answers "where would kaleido's cursor go from here" without a pauseCtx.

// Left/right (:476-542). Scans the columns beyond the cursor on its own row first, then on each row
// below it (wrapping to the top), and gives up to the page arrow on that side when it comes back round
// to its own row. Returns a slot, or RS_MENU_LINK_HAND_LEFT/RIGHT.
static int32_t MoveHorizontal(const RsSlotGrid& grid, int32_t start, int32_t dir) {
    const bool any = RsVanilla_PauseAnyCursor();
    const int32_t startX = start % kCols;
    const int32_t startY = start / kCols;
    int32_t x = startX;
    int32_t y = startY;
    int32_t point = start;
    while (true) {
        if (dir < 0) {
            if (x != 0) {
                x--;
                point--;
                if (grid.occupied(point) || any) {
                    return point;
                }
                continue;
            }
        } else if (x < kCols - 1) {
            x++;
            point++;
            if (grid.occupied(point) || any) {
                return point;
            }
            continue;
        }
        x = startX;
        y++;
        if (y >= kRows) {
            y = 0;
        }
        point = x + y * kCols;
        if (point >= kSlots) {
            point = x;
        }
        if (y == startY) {
            return dir < 0 ? RS_MENU_LINK_HAND_LEFT : RS_MENU_LINK_HAND_RIGHT;
        }
    }
}

// Up/down (:627-670). Its own column only, skipping empties; at the top or bottom edge it stays put.
static int32_t MoveVertical(const RsSlotGrid& grid, int32_t start, int32_t dir) {
    const bool any = RsVanilla_PauseAnyCursor();
    int32_t y = start / kCols;
    int32_t point = start;
    while (true) {
        if (dir < 0) {
            if (y == 0) {
                return RS_MENU_LINK_NONE;
            }
            y--;
            point -= kCols;
        } else {
            if (y >= kRows - 1) {
                return RS_MENU_LINK_NONE;
            }
            y++;
            point += kCols;
        }
        if (grid.occupied(point) || any) {
            return point;
        }
    }
}

// Stepping off a page arrow (:552-623): from the left arrow, column by column from the left, each top
// to bottom; from the right arrow, the same from the right. Nothing found reaches the other arrow.
// (These two ignore PauseAnyCursor, as kaleido's do.)
static int32_t EnterFromLeft(const RsSlotGrid& grid) {
    for (int32_t x = 0; x < kCols; x++) {
        for (int32_t y = 0; y < kRows; y++) {
            if (grid.occupied(x + y * kCols)) {
                return x + y * kCols;
            }
        }
    }
    return RS_MENU_LINK_HAND_RIGHT;
}

static int32_t EnterFromRight(const RsSlotGrid& grid) {
    for (int32_t x = kCols - 1; x >= 0; x--) {
        for (int32_t y = 0; y < kRows; y++) {
            if (grid.occupied(x + y * kCols)) {
                return x + y * kCols;
            }
        }
    }
    return RS_MENU_LINK_HAND_LEFT;
}

static bool IsNode(const RsSlotGrid& grid, int32_t slot) {
    return grid.occupied(slot) || RsVanilla_PauseAnyCursor();
}

static std::string NodeId(const RsSlotGrid& grid, int32_t slot) {
    char id[32];
    std::snprintf(id, sizeof(id), "%s_%02d", grid.prefix, slot);
    return id;
}

int32_t RsSlotGrid_SlotOf(const RsSlotGrid& grid, const std::string& id) {
    for (int32_t slot = 0; slot < kSlots; slot++) {
        if (id == NodeId(grid, slot)) {
            return slot;
        }
    }
    return -1;
}

// KaleidoScope_SetDefaultCursor (z_kaleido_scope_PAL.c:1226-1246): an empty remembered slot moves on
// to the next occupied one, wrapping; an empty page has none.
static int32_t EntrySlot(const RsSlotGrid& grid) {
    if (grid.occupied(grid.lastSlot)) {
        return grid.lastSlot;
    }
    for (int32_t i = 1; i < kSlots; i++) {
        const int32_t slot = (grid.lastSlot + i) % kSlots;
        if (grid.occupied(slot)) {
            return slot;
        }
    }
    return -1;
}

void RsSlotGrid_Nodes(RsSlotGrid* page) {
    RsSlotGrid& grid = *page;
    const int32_t cursorSlot = RsSlotGrid_SlotOf(grid, RsMenu_CursorId());
    if (cursorSlot >= 0) {
        grid.lastSlot = cursorSlot;
    }
    // Slot -> node index, for the edges.
    int32_t nodeOf[kSlots];
    for (int32_t slot = 0; slot < kSlots; slot++) {
        nodeOf[slot] = -1;
        if (IsNode(grid, slot)) {
            nodeOf[slot] = RsMenu_AddCursorNode(NodeId(grid, slot).c_str(), RsSlotGrid_X(slot), RsSlotGrid_Y(slot),
                                                kIcon, kIcon);
        }
    }
    auto toNode = [&](int32_t target) {
        return target >= 0 ? nodeOf[target] : target;
    };
    for (int32_t slot = 0; slot < kSlots; slot++) {
        if (nodeOf[slot] < 0) {
            continue;
        }
        RsMenu_LinkCursorNode(nodeOf[slot], toNode(MoveHorizontal(grid, slot, -1)),
                              toNode(MoveHorizontal(grid, slot, 1)), toNode(MoveVertical(grid, slot, -1)),
                              toNode(MoveVertical(grid, slot, 1)));
    }
    RsMenu_LinkHands(toNode(EnterFromLeft(grid)), toNode(EnterFromRight(grid)));
    const int32_t entry = EntrySlot(grid);
    RsMenu_SetCursorGrid(entry >= 0 ? nodeOf[entry] : -1);
}

// --- slot tracks (sturdy-bassoon#301, a proof of concept) -------------------------------------------
//
// One row of RS's settings-slider track under each row of slots, a socket under every slot, owned or not, so the
// parchment shows where the cursor can land. The assembly is VanillaPages.cpp's (RsVanilla_DrawTracks). The six
// sockets sit under the six columns' centres, so the row spans x 64..256, inside the page rect and clear of the
// hands. Drawn first: the equipped outlines, the icons, the ammo and the menu's cursor box all draw over it.
RsVanillaTracks RsSlotGrid_Tracks() {
    return { (int16_t)(RsSlotGrid_X(0) + kIcon / 2), (int16_t)(RsSlotGrid_Y(0) + kIcon / 2), kPitch, kRows, kCols };
}
static_assert(kPitch == RsVanilla_kTrackPitch, "the track's pieces assume the 32-unit slot pitch");

static int32_t TrackSlot(int32_t row, int32_t socket) {
    return row * kCols + socket;
}

// --- drawing: KaleidoScope_DrawItemSelect, z_kaleido_item.c:736-818 --------------------------------

// The equipped outline sits 2 units outside the icon, 32 square (:3145-3182).
void RsSlotGrid_DrawOutline(int32_t slot) {
    RsMenu_DrawIcon(gEquippedItemOutlineTex, RS_MENU_TEX_IA8, 32, 32, (int16_t)(RsSlotGrid_X(slot) - 2),
                    (int16_t)(RsSlotGrid_Y(slot) - 2), 32, 32, 255, 255, 255, 255, false);
}

// The count's two 8 x 8 digits sit 22 below the icon's top, the tens digit only from 10.
static void DrawDigits(int32_t slot, int32_t ammo, u8 r, u8 g, u8 b) {
    int32_t tens = 0;
    while (ammo >= 10) {
        tens++;
        ammo -= 10;
    }
    const int16_t x = RsSlotGrid_X(slot);
    const int16_t y = (int16_t)(RsSlotGrid_Y(slot) + 22);
    if (tens != 0) {
        RsMenu_DrawIcon(_gAmmoDigit0Tex[tens], RS_MENU_TEX_IA8, 8, 8, x, y, 8, 8, r, g, b, 255, false);
    }
    RsMenu_DrawIcon(_gAmmoDigit0Tex[ammo], RS_MENU_TEX_IA8, 8, 8, (int16_t)(x + 6), y, 8, 8, r, g, b, 255, false);
}

// The gear bows' own arrows (sturdy-bassoon#366), in the colours below: empty, full or between.
void RsSlotGrid_DrawGearArrows(int32_t slot) {
    const int32_t count = RsArrows_Count();
    if (count == 0) {
        DrawDigits(slot, count, 130, 130, 130);
    } else if (count == RsArrows_Capacity()) {
        DrawDigits(slot, count, 120, 255, 0);
    } else {
        DrawDigits(slot, count, 255, 255, 255);
    }
}

// KaleidoScope_DrawAmmoCount (:37-104): the colour says greyed-for-age, empty or full.
void RsSlotGrid_DrawAmmo(int32_t slot, int32_t itemId, bool grey) {
    s16 item = (s16)itemId;
    if (!GameInteractor_Should(VB_DRAW_AMMO_COUNT, true, &item)) {
        return;
    }
    int32_t ammo = AMMO(item);
    u8 r = 255, g = 255, b = 255;
    if (grey) {
        r = g = b = 100;
    } else if (ammo == 0) {
        r = g = b = 130;
    } else if ((item == ITEM_BOMB && AMMO(item) == CUR_CAPACITY(UPG_BOMB_BAG)) ||
               (item == ITEM_BOW && AMMO(item) == CUR_CAPACITY(UPG_QUIVER)) ||
               (item == ITEM_SLINGSHOT && AMMO(item) == CUR_CAPACITY(UPG_BULLET_BAG)) ||
               (item == ITEM_STICK && AMMO(item) == CUR_CAPACITY(UPG_STICKS)) ||
               (item == ITEM_NUT && AMMO(item) == CUR_CAPACITY(UPG_NUTS)) || (item == ITEM_BOMBCHU && ammo == 50) ||
               (item == ITEM_BEAN && ammo == 15) || GameInteractor_Should(VB_COLOR_AMMO_GREEN, false, item)) {
        r = 120;
        g = 255;
        b = 0;
    }
    DrawDigits(slot, ammo, r, g, b);
}

void RsSlotGrid_Describe(const RsSlotGrid& grid, RsMenuPortInfo* info) {
    info->scale = 1.0f;
    info->offsetX = kMap.offsetX;
    info->offsetY = kMap.offsetY;
    info->x0 = RsSlotGrid_X(0);
    info->y0 = RsSlotGrid_Y(0);
    info->x1 = (int16_t)(RsSlotGrid_X(kCols - 1) + kIcon);
    info->y1 = (int16_t)(RsSlotGrid_Y(kSlots - 1) + kIcon);
    info->slots.clear();
    for (int32_t slot = 0; slot < kSlots; slot++) {
        RsMenuSlotInfo s = {};
        s.node = NodeId(grid, slot);
        s.slot = slot;
        s.x = RsSlotGrid_X(slot);
        s.y = RsSlotGrid_Y(slot);
        s.w = kIcon;
        s.h = kIcon;
        s.item = ITEM_NONE;
        s.itemName = RsVanilla_ItemToken(ITEM_NONE);
        s.owned = grid.occupied(slot);
        s.isNode = IsNode(grid, slot);
        info->slots.push_back(s);
    }
    RsVanilla_DescribeTracks(grid.tracks, TrackSlot, grid.occupied, info);
}

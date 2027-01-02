// RsArrows.cpp - the arrows of the gear bows (sturdy-bassoon#366). RsArrows.h says what they are.

#include "RsArrows.h"

#include <algorithm>
#include <cstdio>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <spdlog/spdlog.h>

#include "RsGear.h"
#include "soh/Enhancements/rs/actors/RsActors.h"
#include "soh/Enhancements/rs/actors/RsItemPickup.h"
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "macros.h"
#include "functions.h"
#include "variables.h"
}

namespace {

// THE TIERS. Append only: `tier` is in saves.
const RsArrowTier kTiers[] = {
    { 0, "rune_arrow", "Rune Arrow", 892 },
    // DEBUG, only ever unlocked from the console (`gear arrows tier 99`): shows that a tier is a row and its assets. It has
    // none, so its drops are placeholder squares and the bow shoots what its own list names.
    { 99, "debug_arrow", "Debug Arrow", 0 },
};
constexpr int32_t kTierCount = ARRAY_COUNT(kTiers);

// THE DROPS: what vanilla's arrow drops become. The amounts and the odds are all here.
struct Drop {
    int32_t id;
    int32_t least, most;
};
const Drop kDrops[] = {
    { ITEM00_ARROWS_SINGLE, 1, 1 },
    { ITEM00_ARROWS_SMALL, 1, 5 }, // vanilla gives 5
    { ITEM00_ARROWS_MEDIUM, 10, 10 },
    { ITEM00_ARROWS_LARGE, 30, 30 },
};
constexpr float kShareWithBothBows = 0.5f; // with only a gear bow, all of them
constexpr int32_t kFlexBelow = 6;          // vanilla's own number for "short of"
constexpr float kPickupShiftX = 2.0f;       // RsArrows.h

static_assert(ITEM00_GEAR_ARROWS + RS_ARROWS_CAPACITY_MAX == ITEM00_GEAR_ARROWS_LAST, "a drop's id holds any count");

int32_t sCount = RS_ARROWS_CAPACITY;
int32_t sCapacity = RS_ARROWS_CAPACITY;
const RsArrowTier* sTier = &kTiers[0];

// The icons' archive paths, in aligned rows: the renderer takes an odd address for raw pixels (RsItemArt.h).
struct alignas(2) IconPath {
    char path[64];
};
IconPath sIcons[kTierCount][RS_ARROWS_ICONS];
bool sIconFound[kTierCount][RS_ARROWS_ICONS] = {};

const RsArrowTier* TierOf(int32_t tier) {
    const auto found =
        std::find_if(std::begin(kTiers), std::end(kTiers), [&](const RsArrowTier& t) { return t.tier == tier; });
    return found != std::end(kTiers) ? found : nullptr;
}

int32_t IconOf(int32_t count) {
    return std::clamp(count, 1, RS_ARROWS_ICONS) - 1;
}

bool OwnsVanillaBow() {
    return INV_CONTENT(ITEM_BOW) != ITEM_NONE;
}

void FindIcons() {
    auto resources = Ship::Context::GetRawInstance()->GetResourceManager();
    for (int32_t t = 0; t < kTierCount; t++) {
        for (int32_t i = 0; i < RS_ARROWS_ICONS; i++) {
            std::snprintf(sIcons[t][i].path, sizeof(sIcons[t][i].path), "__OTR__rs/items/ground/%s_%d", kTiers[t].token,
                          (int)(i + 1));
            sIconFound[t][i] = resources->LoadResourceProcess(sIcons[t][i].path) != nullptr;
            if (!sIconFound[t][i]) {
                SPDLOG_INFO("[rs_gear] no icon {} in mods/: its drop shows a square", sIcons[t][i].path);
            }
        }
    }
}
RegisterShipInitFunc arrowsInit(FindIcons);

} // namespace

extern "C" int32_t RsArrows_Count(void) {
    return sCount;
}

extern "C" int32_t RsArrows_Capacity(void) {
    return sCapacity;
}

extern "C" const RsArrowTier* RsArrows_Tier(void) {
    return sTier;
}

extern "C" int32_t RsArrows_Set(int32_t count) {
    if (count < 0 || count > sCapacity) {
        return 0;
    }
    sCount = count;
    return 1;
}

extern "C" int32_t RsArrows_SetCapacity(int32_t capacity) {
    if (capacity < 1 || capacity > RS_ARROWS_CAPACITY_MAX) {
        return 0;
    }
    sCapacity = capacity;
    sCount = std::min(sCount, sCapacity);
    return 1;
}

extern "C" int32_t RsArrows_SetTier(int32_t tier) {
    const RsArrowTier* found = TierOf(tier);
    if (found == nullptr) {
        return 0;
    }
    sTier = found;
    return 1;
}

extern "C" void RsArrows_Spend(void) {
    sCount = std::max(0, sCount - 1);
}

extern "C" void RsArrows_Gain(int32_t count) {
    const int32_t before = sCount;
    sCount = std::min(sCapacity, sCount + count);
    char line[128];
    std::snprintf(line, sizeof(line), "rs_gear event=arrows_gain count=%d added=%d total=%d capacity=%d arrow=%s",
                  (int)count, (int)(sCount - before), (int)sCount, (int)sCapacity, sTier->token);
    RsAgent_Marker(line);
}

extern "C" int32_t RsArrows_FromDrop(int32_t dropId) {
    const auto drop =
        std::find_if(std::begin(kDrops), std::end(kDrops), [&](const Drop& d) { return d.id == dropId; });
    if (drop == std::end(kDrops) || !RsGear_OwnsBow() ||
        (OwnsVanillaBow() && Rand_ZeroOne() >= kShareWithBothBows)) {
        return 0;
    }
    const int32_t range = drop->most - drop->least + 1;
    return drop->least + std::min(range - 1, (int32_t)(Rand_ZeroOne() * range));
}

extern "C" int32_t RsArrows_FlexWanted(int32_t vanillaWants) {
    if (!RsGear_OwnsBow()) {
        return vanillaWants;
    }
    return sCount < kFlexBelow || (vanillaWants && OwnsVanillaBow());
}

extern "C" int32_t RsArrows_IconFound(int32_t count) {
    return sIconFound[sTier - kTiers][IconOf(count)];
}

extern "C" void RsArrows_DrawPickup(PlayState* play, int32_t count) {
    RsItemPickup_DrawIconPath(play, RsArrows_IconFound(count) ? sIcons[sTier - kTiers][IconOf(count)].path : nullptr);
}

extern "C" float RsArrows_PickupShiftX(void) {
    return CVarGetFloat(CVAR_RS_ARROW_PICKUP_SHIFT_X, kPickupShiftX);
}

extern "C" void RsArrows_Reset(void) {
    sCount = sCapacity = RS_ARROWS_CAPACITY;
    sTier = &kTiers[0];
}

extern "C" void RsArrows_Save(void) {
    SaveManager::Instance->SaveData("arrows", sCount);
    SaveManager::Instance->SaveData("arrowCapacity", sCapacity);
    SaveManager::Instance->SaveData("arrowTier", sTier->tier);
}

// A bad number is logged and repaired, never asserted: it comes from a file (RsItems.cpp).
extern "C" void RsArrows_Load(void) {
    int32_t count = 0, capacity = 0, tier = 0;
    SaveManager::Instance->LoadData("arrows", count, (int32_t)RS_ARROWS_CAPACITY);
    SaveManager::Instance->LoadData("arrowCapacity", capacity, (int32_t)RS_ARROWS_CAPACITY);
    SaveManager::Instance->LoadData("arrowTier", tier, (int32_t)0);
    RsArrows_Reset();
    if (!RsArrows_SetCapacity(capacity)) {
        SPDLOG_ERROR("[rs_gear] the save's arrowCapacity {} is out of range; using {}", capacity, sCapacity);
    }
    if (!RsArrows_SetTier(tier)) {
        SPDLOG_ERROR("[rs_gear] this build has no arrow tier {}; using {}", tier, sTier->tier);
    }
    sCount = std::clamp(count, 0, sCapacity);
}

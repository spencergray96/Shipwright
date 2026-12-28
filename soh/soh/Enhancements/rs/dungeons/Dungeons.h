#pragma once
/*
 * DUNGEONS: which of our scenes are dungeons, and everything that belongs to one of them. Read
 * sturdy-bassoon docs/reference/DUNGEONS.md first; the decision is docs/decisions/2026-12-27-dungeon-registry.md.
 *
 * Vanilla has no dungeon type. A dungeon is a scene number that a couple of dozen `switch` lists happen to name, and its keys
 * and items are arrays indexed by gSaveContext.mapIndex, which only the scenes on Map_Init's list set. A scene of ours
 * is on none of those lists, so it would spend and collect the keys of whichever vanilla place Link was in last.
 *
 * Here a dungeon is one entry of a registry, generated from sturdy-bassoon tools/grid-scene-tool/dungeons/<name>.json:
 *
 *   data/Dungeons.inc   the list: slug, role, scene, entrance, music, indoors
 *   data/<slug>.inc     that dungeon's layout (DungeonLayout.h)
 *
 * One entry holds what the loaded file has done there: small keys, the Map, the Compass, the boss key, the areas seen.
 * It is saved under the slug (section "rsDungeons"), never under a number, so scene ids may move between builds.
 *
 * VANILLA IS ASKED, NOT COPIED. Its own key, door and counter code runs in our dungeons. The only change is where it
 * looks: RsDungeon_KeySlot and RsDungeon_ItemSlot answer ours here, and vanilla's own array everywhere else.
 *
 * ONE DUNGEON DIFFERS: a setting in its JSON when that is enough (music, indoors, needsMapItem), else code of its own
 * behind RsDungeon_Is("<slug>") in the ordinary hooks. Nothing in this folder names a dungeon.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// True while Link is in one of our dungeons.
bool RsDungeon_Here(void);
// True while he is in this one.
bool RsDungeon_Is(const char* slug);
// The small-key count (-1: never had one) and the DUNGEON_* item bits of the dungeon Link is in, ours or vanilla's.
int8_t* RsDungeon_KeySlot(void);
uint8_t* RsDungeon_ItemSlot(void);
// Where a file saved in `scene` starts again: the dungeon's entrance, as vanilla does. -1 if it is not one of ours.
int32_t RsDungeon_EntranceForSave(int32_t scene);
// Whether `scene` is one of our dungeons.
bool RsDungeon_IsScene(int32_t scene);

#ifdef __cplusplus
}

#include <memory>
#include <string>
#include <vector>

#include "DungeonLayout.h"

struct RsDungeon {
    // From the build.
    std::string slug;
    std::string role; // "game": a dungeon of the mod. "test": a placeholder or a fixture
    int32_t scene;
    int32_t entrance;
    int32_t music; // -1 keeps the scene's own
    bool indoors;  // no sky, no sun, and the scene's day light at any hour
    // Never null, and a replaced one is never freed: the save thread may be reading it, and only a developer's reload
    // replaces one.
    const RsDungeonLayout* layout;
    // From the loaded file. A new game, and the top of every load, clear these.
    int8_t keys = -1;
    uint8_t items = 0;    // 1 << DUNGEON_KEY_BOSS / DUNGEON_COMPASS / DUNGEON_MAP
    uint32_t visited = 0; // a bit an area of `layout`
};

// Every dungeon in this build, in Dungeons.inc's order.
std::vector<RsDungeon>& RsDungeon_All();
// The one Link is in, or null.
RsDungeon* RsDungeon_Current();
// Puts another layout in use, carrying the areas seen by their ids.
void RsDungeon_SetLayout(RsDungeon& dungeon, const RsDungeonLayout* next);
// The layout this build was made with.
std::unique_ptr<RsDungeonLayout> RsDungeon_CompiledLayout(const RsDungeon& dungeon);

// `dungeon`: list | status | give key|map|compass|bosskey | take key|map|compass|bosskey | clear
int32_t RsDungeonConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);
#endif

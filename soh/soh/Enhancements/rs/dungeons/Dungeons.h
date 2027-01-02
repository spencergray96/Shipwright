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
 * APART FROM VANILLA'S. Our dungeons have their own door (DungeonDoor.h) and small key with its counter (DungeonKey.h).
 * Vanilla's key, door and counter code never runs for them, and nothing in this folder reads or writes vanilla's keys.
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
// The small keys of the dungeon Link is in: how many (-1: never had one, or he is in none), one more, one fewer.
int32_t RsDungeon_Keys(void);
void RsDungeon_AddKey(void);
void RsDungeon_SpendKey(void);
// Whether `scene` is one of our dungeons.
bool RsDungeon_IsScene(int32_t scene);

#ifdef __cplusplus
}

#include <memory>
#include <string>
#include <vector>

#include "DungeonLayout.h"

// A dungeon's other items, a bit each of RsDungeon::items. Saved, so never renumbered.
enum RsDungeonItem { RS_DUNGEON_BOSS_KEY = 0, RS_DUNGEON_COMPASS = 1, RS_DUNGEON_MAP = 2 };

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
    uint8_t items = 0;    // 1 << RsDungeonItem
    uint32_t visited = 0; // a bit an area of `layout`
};

// Every dungeon in this build, in Dungeons.inc's order.
std::vector<RsDungeon>& RsDungeon_All();
// The one Link is in, or null.
RsDungeon* RsDungeon_Current();
// Its title and an area's name as a player reads them (sturdy-bassoon#170), their text keys, and the sizes the pause map
// draws them at, which a swapped name is measured against. A key is dungeon.<slug>.title or dungeon.<slug>.area.<id>,
// with '_' for the '-' the grid tool puts in an area's id ("bone-pit"): a text key has no '-'.
std::string RsDungeon_TitleKey(const RsDungeon& dungeon);
std::string RsDungeon_AreaKey(const RsDungeon& dungeon, int32_t area);
std::string RsDungeon_Title(const RsDungeon& dungeon);
std::string RsDungeon_AreaName(const RsDungeon& dungeon, int32_t area);
constexpr float RS_DUNGEON_TITLE_SCALE = 1.0f;
constexpr float RS_DUNGEON_AREA_SCALE = 0.75f;
// Puts another layout in use, carrying the areas seen by their ids.
void RsDungeon_SetLayout(RsDungeon& dungeon, const RsDungeonLayout* next);
// The layout this build was made with.
std::unique_ptr<RsDungeonLayout> RsDungeon_CompiledLayout(const RsDungeon& dungeon);

// `dungeon`: list | status | give key|map|compass|bosskey | take key|map|compass|bosskey | clear
int32_t RsDungeonConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);
#endif

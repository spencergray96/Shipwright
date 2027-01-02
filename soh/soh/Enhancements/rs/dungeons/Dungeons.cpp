// The dungeon registry, what a file keeps of each dungeon, and the doors and keys that stand in it: see Dungeons.h.
#include "Dungeons.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <spdlog/spdlog.h>

#include "DungeonDoor.h"
#include "DungeonKey.h"
#include "soh/ActorDB.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"
#include "soh/Enhancements/rs/text/TextFile.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "macros.h"
#include "sequence.h"
#include "variables.h"
extern PlayState* gPlayState;
}

namespace {

// --- the registry ----------------------------------------------------------------------------------------------------
struct Compiled {
    const char* slug;
    const char* role;
    int32_t scene;
    int32_t entrance;
    int32_t music;
    bool indoors;
    const char* const* lines;
    size_t lineCount;
};
#include "data/Dungeons.inc"

// A dungeon that does not read still stands in the registry, empty, so its keys and its save are its own.
const RsDungeonLayout* EmptyLayout(const std::string& title) {
    auto* empty = new RsDungeonLayout();
    empty->title = title;
    empty->width = empty->depth = 1;
    empty->floors.push_back({ "", 0.0f, { 0 } });
    return empty;
}

std::unique_ptr<RsDungeonLayout> ReadCompiled(const Compiled& c) {
    std::string text, error;
    for (size_t i = 0; i < c.lineCount; i++) {
        text += c.lines[i];
        text += '\n';
    }
    auto layout = RsDungeonLayout_Parse(c.slug, text, &error);
    if (layout == nullptr) {
        SPDLOG_CRITICAL("Dungeons: {}'s compiled-in layout does not read: {}", c.slug, error);
    }
    return layout;
}

RsDungeon* ByScene(int32_t scene) {
    for (RsDungeon& d : RsDungeon_All()) {
        if (d.scene == scene) {
            return &d;
        }
    }
    return nullptr;
}

} // namespace

std::vector<RsDungeon>& RsDungeon_All() {
    static std::vector<RsDungeon> sAll = [] {
        std::vector<RsDungeon> all;
        for (const Compiled& c : kCompiled) {
            const RsDungeonLayout* layout = ReadCompiled(c).release();
            all.push_back({ c.slug, c.role, c.scene, c.entrance, c.music, c.indoors,
                            layout != nullptr ? layout : EmptyLayout(c.slug) });
        }
        return all;
    }();
    return sAll;
}

RsDungeon* RsDungeon_Current() {
    return gPlayState == nullptr ? nullptr : ByScene(gPlayState->sceneNum);
}

std::unique_ptr<RsDungeonLayout> RsDungeon_CompiledLayout(const RsDungeon& dungeon) {
    for (const Compiled& c : kCompiled) {
        if (dungeon.slug == c.slug) {
            return ReadCompiled(c);
        }
    }
    return nullptr;
}

std::string RsDungeon_TitleKey(const RsDungeon& dungeon) {
    return "dungeon." + dungeon.slug + ".title";
}

std::string RsDungeon_AreaKey(const RsDungeon& dungeon, int32_t area) {
    std::string id = dungeon.layout->areas[area].id;
    std::replace(id.begin(), id.end(), '-', '_');
    return "dungeon." + dungeon.slug + ".area." + id;
}

std::string RsDungeon_Title(const RsDungeon& dungeon) {
    return RsTextFile_Name(RsDungeon_TitleKey(dungeon), dungeon.layout->title);
}

std::string RsDungeon_AreaName(const RsDungeon& dungeon, int32_t area) {
    return RsTextFile_Name(RsDungeon_AreaKey(dungeon, area), dungeon.layout->areas[area].name);
}

void RsDungeon_SetLayout(RsDungeon& dungeon, const RsDungeonLayout* next) {
    uint32_t visited = 0;
    for (size_t was = 0; was < dungeon.layout->areas.size(); was++) {
        for (size_t now = 0; now < next->areas.size(); now++) {
            if ((dungeon.visited >> was & 1) && next->areas[now].id == dungeon.layout->areas[was].id) {
                visited |= 1u << now;
            }
        }
    }
    dungeon.visited = visited;
    dungeon.layout = next;
}

// --- the one Link is in ---------------------------------------------------------------------------------------------

extern "C" bool RsDungeon_Here(void) {
    return RsDungeon_Current() != nullptr;
}

extern "C" bool RsDungeon_Is(const char* slug) {
    const RsDungeon* here = RsDungeon_Current();
    return here != nullptr && here->slug == slug;
}

extern "C" int32_t RsDungeon_Keys(void) {
    const RsDungeon* here = RsDungeon_Current();
    return here != nullptr ? here->keys : -1;
}

extern "C" void RsDungeon_AddKey(void) {
    if (RsDungeon* here = RsDungeon_Current()) {
        here->keys = (int8_t)std::clamp(here->keys + 1, 1, 99);
    }
}

extern "C" void RsDungeon_SpendKey(void) {
    if (RsDungeon* here = RsDungeon_Current(); here != nullptr && here->keys > 0) {
        here->keys--;
    }
}

extern "C" bool RsDungeon_IsScene(int32_t scene) {
    return ByScene(scene) != nullptr;
}

namespace {

// --- entering one ----------------------------------------------------------------------------------------------------
TransitionActorEntry sDoors[64];
std::vector<ActorEntry> sActors;

// The small keys, on the end of the room's own actor list. One already taken kills itself. The room sets its list just before each run of the hook, so a run never adds to its own.
void AddKeys(const RsDungeon& d) {
    if (d.layout->keys.empty()) {
        return;
    }
    const ActorEntry* own = gPlayState->setupActorList;
    sActors.clear();
    for (int32_t i = 0; i < gPlayState->numSetupActors; i++) {
        sActors.push_back(own[i]);
    }
    for (const RsDungeonKey& k : d.layout->keys) {
        ActorEntry& e = sActors.emplace_back();
        e = {};
        e.id = ACTOR_RS_DUNGEON_KEY;
        e.pos = { (s16)k.x, (s16)d.layout->floors[k.floor].y, (s16)k.z };
        e.params = (s16)k.flag;
    }
    gPlayState->setupActorList = sActors.data();
    gPlayState->numSetupActors = (s16)sActors.size();
}

// The doors, both sides room 0, are handed over before the room spawns its transition actors. The hook runs twice a load (InitScene, then InitRoom once they are up); the door list must not
// be rebuilt the second time, since a spawned door negates its id.
void OnSceneCommands(int16_t scene) {
    const RsDungeon* d = ByScene(scene);
    if (d == nullptr || gPlayState == nullptr) {
        return;
    }
    AddKeys(*d);
    if (gPlayState->transiActorCtx.numActors != 0) {
        return;
    }
    int32_t n = 0;
    for (const RsDungeonCut& c : d->layout->cuts) {
        if (!c.door || n >= (int32_t)ARRAY_COUNT(sDoors)) {
            continue;
        }
        TransitionActorEntry& e = sDoors[n++];
        e = {};
        e.sides[0].room = e.sides[1].room = 0;
        e.sides[0].effects = e.sides[1].effects = -1; // no camera of its own
        e.id = ACTOR_RS_DUNGEON_DOOR;
        e.pos = { (s16)c.doorX, (s16)d->layout->floors[c.floor].y, (s16)c.doorZ };
        e.rotY = c.vertical ? 0x4000 : 0;
        e.params = c.lock >= 0 ? RS_DUNGEON_DOOR_LOCKED | c.lock : 0;
    }
    gPlayState->transiActorCtx.list = sDoors;
    gPlayState->transiActorCtx.numActors = (u8)n;

    if (d->music >= 0) {
        gPlayState->sequenceCtx.seqId = (u8)d->music;
    }
    if (d->indoors) {
        EnvironmentContext& env = gPlayState->envCtx;
        env.indoors = true;
        env.skyboxDisabled = env.sunMoonDisabled = true;
        // Indoors, the floor under Link picks the light setting, and a grid-tool floor picks the first: dawn. So every
        // setting is the scene's second, its day.
        static EnvLightSettings sDay[12];
        const EnvLightSettings day = env.lightSettingsList[env.numLightSettings > 1 ? 1 : 0];
        std::fill(std::begin(sDay), std::end(sDay), day);
        env.lightSettingsList = sDay;
        env.numLightSettings = std::min<u8>(env.numLightSettings, ARRAY_COUNT(sDay));
    }
}

// --- the save section ------------------------------------------------------------------------------------------------
//
// JSON shape, version 1, one struct a dungeon, under its slug:
//   "rsDungeons": { "varrock_sewers": { "keys": 2, "items": 0, "areas": ["hall", "ring"],
//                                       "flags": { "chest": 0, "swch": 2, "clear": 0, "collect": 6 } } }
//
// `areas` are IDS, not bits: an index moves whenever an area is added, and a name may change.
//
// `flags` are the scene's saved flags (doors unlocked, keys taken). The base section keeps them too, but by scene
// NUMBER, which moves when branches merge: the keys would be spent and the doors locked again. So these win on load.
// Sections load in name order, so "base" is always in place first.
//
// All of it is written when the game saves, like the rest of the file, and never on its own.

// Every new game, and the top of every LoadFile: one file's dungeons cannot leak into the next.
void InitFile(bool isDebug) {
    for (RsDungeon& d : RsDungeon_All()) {
        d.keys = -1;
        d.items = 0;
        d.visited = 0;
    }
}

void Save(SaveContext* saveContext, int sectionID, bool fullSave) {
    for (const RsDungeon& d : RsDungeon_All()) {
        std::vector<std::string> areas;
        for (size_t a = 0; a < d.layout->areas.size(); a++) {
            if (d.visited >> a & 1) {
                areas.push_back(d.layout->areas[a].id);
            }
        }
        SaveManager::Instance->SaveStruct(d.slug, [&] {
            SaveManager::Instance->SaveData("keys", d.keys);
            SaveManager::Instance->SaveData("items", d.items);
            SaveManager::Instance->SaveData("areas", areas);
            SaveManager::Instance->SaveStruct("flags", [&] {
                const SavedSceneFlags& f = saveContext->sceneFlags[d.scene];
                SaveManager::Instance->SaveData("chest", f.chest);
                SaveManager::Instance->SaveData("swch", f.swch);
                SaveManager::Instance->SaveData("clear", f.clear);
                SaveManager::Instance->SaveData("collect", f.collect);
            });
        });
    }
}

void LoadV1() {
    for (RsDungeon& d : RsDungeon_All()) {
        SaveManager::Instance->LoadStruct(d.slug, [&] {
            std::vector<std::string> areas;
            SaveManager::Instance->LoadData("keys", d.keys, (int8_t)-1);
            SaveManager::Instance->LoadData("items", d.items);
            SaveManager::Instance->LoadData("areas", areas);
            for (const std::string& id : areas) {
                const auto& all = d.layout->areas;
                const auto it = std::find_if(all.begin(), all.end(), [&](const RsDungeonArea& a) { return a.id == id; });
                if (it != all.end()) {
                    d.visited |= 1u << (it - all.begin());
                } else {
                    SPDLOG_WARN("Dungeons: the save names an area {} does not have: {}", d.slug, id);
                }
            }
            SaveManager::Instance->LoadStruct("flags", [&] {
                SavedSceneFlags& f = gSaveContext.sceneFlags[d.scene];
                SaveManager::Instance->LoadData("chest", f.chest);
                SaveManager::Instance->LoadData("swch", f.swch);
                SaveManager::Instance->LoadData("clear", f.clear);
                SaveManager::Instance->LoadData("collect", f.collect);
            });
        });
    }
}

// A file saved in a dungeon starts again at its entrance, as a dungeon should.
void OnLoadGame(int32_t fileNum) {
    if (const RsDungeon* d = ByScene(gSaveContext.savedSceneNum)) {
        gSaveContext.entranceIndex = d->entrance;
    }
}

void AddActors() {
    ActorDBInit door = {
        "Rs_DungeonDoor",
        "RS dungeon door (sliding; plain, or locked with a small key)",
        ACTOR_RS_DUNGEON_DOOR,
        ACTORCAT_DOOR,
        (u32)(ACTOR_FLAG_UPDATE_CULLING_DISABLED),
        OBJECT_GAMEPLAY_KEEP,
        sizeof(RsDungeonDoor),
        (ActorFunc)RsDungeonDoor_Init,
        (ActorFunc)RsDungeonDoor_Destroy,
        (ActorFunc)RsDungeonDoor_Update,
        (ActorFunc)RsDungeonDoor_Draw,
        nullptr,
    };
    ActorDB::Instance->AddEntry(door);
    ActorDBInit key = {
        "Rs_DungeonKey",
        "RS dungeon small key (lying on the floor)",
        ACTOR_RS_DUNGEON_KEY,
        ACTORCAT_MISC,
        0,
        OBJECT_GAMEPLAY_KEEP,
        sizeof(RsDungeonKeyActor),
        (ActorFunc)RsDungeonKey_Init,
        (ActorFunc)RsDungeonKey_Destroy,
        (ActorFunc)RsDungeonKey_Update,
        (ActorFunc)RsDungeonKey_Draw,
        nullptr,
    };
    ActorDB::Instance->AddEntry(key);
}

void RegisterDungeons() {
    COND_HOOK(AfterSceneCommands, true, OnSceneCommands);
    COND_HOOK(OnLoadGame, true, OnLoadGame);
    // Only the moment is vanilla's: it draws no counter in a scene off its own list.
    COND_VB_SHOULD(VB_RENDER_KEY_COUNTER, true, { RsDungeonKey_DrawCounter(gPlayState); });
    // As RsPrefs.cpp: ShipInit re-runs, and AddSaveFunction and AddEntry assert on a duplicate name.
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;
    AddActors();
    RsDungeon_All(); // read them now, so the save thread never does
    SaveManager::Instance->AddInitFunction(InitFile);
    SaveManager::Instance->AddSaveFunction("rsDungeons", 1, Save, true, SECTION_PARENT_NONE);
    SaveManager::Instance->AddLoadFunction("rsDungeons", 1, LoadV1);
}
RegisterShipInitFunc dungeonsInitFunc(RegisterDungeons);

int32_t ItemBit(const std::string& word) {
    return word == "bosskey" ? RS_DUNGEON_BOSS_KEY
           : word == "compass" ? RS_DUNGEON_COMPASS
           : word == "map" ? RS_DUNGEON_MAP
           : -1;
}

} // namespace

// --- the console -----------------------------------------------------------------------------------------------------

int32_t RsDungeonConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "status" : args[0];
    char buf[480];
    auto row = [&](const char* op, const RsDungeon& d) {
        const bool here = &d == RsDungeon_Current();
        // In the scene the live flags are the actor context's; the save context gets them when Link leaves.
        const SavedSceneFlags& saved = gSaveContext.sceneFlags[d.scene];
        std::snprintf(buf, sizeof(buf),
                      "op=%s slug=%s role=%s scene=0x%X entrance=0x%X here=%d keys=%d items=0x%X visited=0x%X switches=0x%X "
                      "collected=0x%X areas=%zu locks=%zu keys_placed=%zu title=\"%s\"",
                      op, d.slug.c_str(), d.role.c_str(), d.scene, d.entrance, here ? 1 : 0, d.keys, d.items, d.visited,
                      here ? gPlayState->actorCtx.flags.swch : saved.swch,
                      here ? gPlayState->actorCtx.flags.collect : saved.collect, d.layout->areas.size(),
                      (size_t)std::count_if(d.layout->cuts.begin(), d.layout->cuts.end(),
                                            [](const RsDungeonCut& c) { return c.lock >= 0; }),
                      d.layout->keys.size(), RsDungeon_Title(d).c_str());
        lines.push_back(buf);
    };
    if (sub == "list") {
        for (const RsDungeon& d : RsDungeon_All()) {
            row("dungeon", d);
        }
        return 0;
    }
    RsDungeon* here = RsDungeon_Current();
    if (sub == "status" && here == nullptr) {
        lines.push_back("op=status here=none");
        return 0;
    }
    const bool give = sub == "give", take = sub == "take";
    if (!give && !take && sub != "status" && sub != "clear") {
        lines.push_back("usage: dungeon [status] | list | give|take key|map|compass|bosskey | clear");
        return 1;
    }
    if (here == nullptr) {
        lines.push_back("op=" + sub + " result=error error=not_in_a_dungeon");
        return 1;
    }
    if (give || take) {
        const std::string what = args.size() >= 2 ? args[1] : "";
        const int32_t bit = ItemBit(what);
        if (what != "key" && bit < 0) {
            lines.push_back("op=" + sub + " result=error error=bad_item want=key|map|compass|bosskey");
            return 1;
        }
        if (bit < 0) {
            give ? RsDungeon_AddKey() : RsDungeon_SpendKey();
        } else if (give) {
            here->items |= 1 << bit;
        } else {
            here->items &= ~(1 << bit);
        }
    } else if (sub == "clear") {
        here->keys = -1;
        here->items = 0;
        here->visited = 0;
        gPlayState->actorCtx.flags.swch = gPlayState->actorCtx.flags.collect = 0;
        gPlayState->actorCtx.flags.chest = gPlayState->actorCtx.flags.clear = 0;
    }
    row("status", *here);
    return 0;
}

namespace {

const ConsoleSink::Command dungeonCommand(
    "dungeon", RsDungeonConsole_Run,
    "Our dungeons, and what this file has done in them: status | list | give|take key|map|compass|bosskey | clear.",
    { { "status|list|give|take|clear", Ship::ArgumentType::TEXT, true }, { "item", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints dungeonHints("dungeon", R"(
status                  the dungeon Link is in: its keys, items, flags and areas seen
list                    every dungeon in this build
give                    gives this dungeon's item, as picking it up would
  key                   a small key
  map                   the Map
  compass               the Compass
  bosskey               the boss key
take                    takes one away
  key                   a small key
  map                   the Map
  compass               the Compass
  bosskey               the boss key
clear                   this dungeon as a new file has it; doors and keys come back on the next entry
)");

} // namespace

#pragma once
/*
 * A DUNGEON'S LAYOUT: its floors, areas, doors and keys, as the grid tool worked them out from the map
 * (sturdy-bassoon tools/grid-scene-tool/src/shared/dungeonMap.ts, dungeonMapLines). One JSON document, read by one
 * parser from either place: compiled in (data/<slug>.inc), or the live file `dungeonmap reload` reads.
 */
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct RsDungeonArea {
    std::string id;   // what a save file keeps
    std::string name; // what the player reads
    int32_t floor;
    int32_t x0, y0, x1, y1; // bounds, tiles
};
struct RsDungeonRect {
    int32_t area, x0, y0, x1, y1;
};
struct RsDungeonHalf {
    int32_t area, x, y, shape;
};
struct RsDungeonCut {
    int32_t a, b; // the areas on the low and the high side
    int32_t floor;
    int32_t vertical; // 1: a line of constant x
    int32_t at, from, to;
    int32_t door;
    int32_t doorX, doorZ; // scene units
    int32_t lock;         // the switch flag of a small-key lock; -1 for none
};
struct RsDungeonKey {
    int32_t x, z; // scene units
    int32_t floor;
    int32_t flag; // the collectible flag that says it was taken
};
struct RsDungeonFloor {
    std::string label;             // "B1"
    float y;                       // its floor's height, scene units
    std::vector<uint8_t> tileArea; // area + 1, row 0 south
};
struct RsDungeonLayout {
    std::string title;
    bool needsMapItem = false; // the HUD map waits for this dungeon's Map item, as vanilla's does
    int32_t width = 0, depth = 0;
    float unitsPerTile = 40.0f;
    std::vector<RsDungeonFloor> floors; // bottom first
    std::vector<RsDungeonArea> areas;
    std::vector<RsDungeonRect> rects, walls;
    std::vector<RsDungeonHalf> halves;
    std::vector<RsDungeonCut> cuts;
    std::vector<RsDungeonKey> keys;
};

// Every index is checked here, so nothing that draws has to. Null, and why, for a document that does not read or is
// another dungeon's.
std::unique_ptr<RsDungeonLayout> RsDungeonLayout_Parse(const std::string& slug, const std::string& text, std::string* error);

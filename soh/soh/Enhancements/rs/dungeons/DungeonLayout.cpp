// Reads a dungeon's layout: see DungeonLayout.h.
#include "DungeonLayout.h"

#include <nlohmann/json.hpp>
#include <stdexcept>

namespace {
constexpr size_t kMaxAreas = 32;  // visited is a u32
constexpr size_t kMaxFloors = 8;
constexpr int32_t kMaxFlag = 0x1F; // flags above it are forgotten when Link leaves the scene (Flags_SetSwitch)

void Need(bool ok, const char* what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}
} // namespace

std::unique_ptr<RsDungeonLayout> RsDungeonLayout_Parse(const std::string& slug, const std::string& text, std::string* error) {
    auto d = std::make_unique<RsDungeonLayout>();
    try {
        const nlohmann::json j = nlohmann::json::parse(text);
        Need(j.at("slug").get<std::string>() == slug, "another dungeon's file");
        d->title = j.at("title").get<std::string>();
        d->needsMapItem = j.at("needsMapItem").get<bool>();
        d->width = j.at("width").get<int32_t>();
        d->depth = j.at("depth").get<int32_t>();
        d->unitsPerTile = j.at("unitsPerTile").get<float>();
        Need(d->width > 0 && d->width <= 255 && d->depth > 0 && d->depth <= 255 && d->unitsPerTile > 0, "bad size");
        const auto& tiles = j.at("tiles");
        const auto& floors = j.at("floors");
        const auto& areas = j.at("areas");
        const int32_t areaCount = (int32_t)areas.size(), floorCount = (int32_t)floors.size();
        Need(floorCount > 0 && floors.size() <= kMaxFloors && areaCount > 0 && areas.size() <= kMaxAreas,
             "too many or no floors or areas");
        Need(tiles.size() == floors.size() * d->depth, "tile rows");
        for (int32_t f = 0; f < floorCount; f++) {
            RsDungeonFloor floor = { floors[f].at("label").get<std::string>(), floors[f].at("y").get<float>(), {} };
            Need(f == 0 || floor.y > d->floors[f - 1].y, "floors out of order");
            for (int32_t y = 0; y < d->depth; y++) {
                const std::string row = tiles[f * d->depth + y].get<std::string>();
                Need((int32_t)row.size() == d->width, "a tile row's length");
                for (const char c : row) {
                    Need(c == '.' || (c > '0' && c <= '0' + areaCount), "a tile's area");
                    floor.tileArea.push_back(c == '.' ? 0 : (uint8_t)(c - '0'));
                }
            }
            d->floors.push_back(std::move(floor));
        }
        for (const auto& a : areas) {
            const auto box = a.at("box").get<std::vector<int32_t>>();
            Need(box.size() == 4 && box[0] < box[2] && box[1] < box[3], "an area's box");
            const int32_t floor = a.at("floor").get<int32_t>();
            Need(floor >= 0 && floor < floorCount, "an area's floor");
            d->areas.push_back({ a.at("id").get<std::string>(), a.at("name").get<std::string>(), floor, box[0], box[1], box[2], box[3] });
        }
        auto rows = [&](const char* key, size_t n, auto&& each) {
            for (const auto& r : j.at(key)) {
                const auto v = r.get<std::vector<int32_t>>();
                Need(v.size() == n, key);
                each(v);
            }
        };
        auto area = [&](int32_t a, const char* what) { Need(a >= 0 && a < areaCount, what); };
        auto onFloor = [&](int32_t f, const char* what) { Need(f >= 0 && f < floorCount, what); };
        rows("rects", 5, [&](const auto& v) { area(v[0], "rects"), d->rects.push_back({ v[0], v[1], v[2], v[3], v[4] }); });
        rows("walls", 5, [&](const auto& v) { area(v[0], "walls"), d->walls.push_back({ v[0], v[1], v[2], v[3], v[4] }); });
        rows("halves", 4, [&](const auto& v) { area(v[0], "halves"), d->halves.push_back({ v[0], v[1], v[2], v[3] }); });
        rows("cuts", 11, [&](const auto& v) {
            area(v[0], "cuts"), area(v[1], "cuts"), onFloor(v[2], "cuts");
            Need(v[10] >= -1 && v[10] <= kMaxFlag, "a lock's flag");
            d->cuts.push_back({ v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10] });
        });
        rows("keys", 4, [&](const auto& v) {
            onFloor(v[2], "keys");
            Need(v[3] >= 1 && v[3] <= kMaxFlag, "a key's flag"); // collectible flag 0 is never kept
            d->keys.push_back({ v[0], v[1], v[2], v[3] });
        });
    } catch (const std::exception& e) {
        *error = e.what();
        return nullptr;
    }
    return d;
}

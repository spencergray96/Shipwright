// `cropfield` (sturdy-bassoon#320): RsCropFieldConsole.h documents every line.
#include "RsCropFieldConsole.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "RsCropField.h"
#include "soh/Enhancements/console/ConsoleSink.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"

extern PlayState* gPlayState;
}

namespace {

using ConsoleSink::Addf;

const char* const kStubs[] = { "sway", "still", "none" };

std::vector<RsCropField*> Fields() {
    std::vector<RsCropField*> out;
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_PROP].head; a != nullptr; a = a->next) {
        if (a->id == ACTOR_RS_CROPFIELD) {
            out.push_back(reinterpret_cast<RsCropField*>(a));
        }
    }
    return out;
}

bool ParseInt(const std::string& s, int32_t lo, int32_t hi, int32_t* out) {
    char* end = nullptr;
    const long v = strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0' || v < lo || v > hi) {
        return false;
    }
    *out = (int32_t)v;
    return true;
}

int32_t Status(std::vector<std::string>& lines) {
    int32_t ok = 0, tiles = 0, cut = 0, blocks = 0, lists = 0;
    const std::vector<RsCropField*> fields = Fields();
    for (RsCropField* f : fields) {
        const ArchivePropsCropField* d = RsCropField_Get(f, gPlayState);
        ok += d != nullptr ? 1 : 0;
        tiles += d != nullptr ? d->tileCount : 0;
        blocks += d != nullptr ? d->blockCount : 0;
        cut += f->cutCount;
        lists += f->actor.isDrawn ? f->lists : 0;
    }
    int32_t items = 0;
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_MISC].head; a != nullptr; a = a->next) {
        items += a->id == ACTOR_EN_ITEM00 ? 1 : 0;
    }
    Addf(lines, "op=status result=ok fields=%d ok=%d tiles=%d cut=%d blocks=%d lists=%d stub=%s drops=%d height=%d by_block=%d instance=%d items=%d",
         (int)fields.size(), ok, tiles, cut, blocks, lists, kStubs[gRsCropStub], (int)gRsCropDropPercent,
         (int)gRsCropHitHeight, (int)gRsCropBlocks, (int)sizeof(RsCropField), items);
    return 0;
}

int32_t List(std::vector<std::string>& lines) {
    int32_t idx = 0;
    for (RsCropField* f : Fields()) {
        const ArchivePropsCropField* d = RsCropField_Get(f, gPlayState);
        Addf(lines, "field idx=%d state=%s tiles=%d cut=%d blocks=%d lists=%d drawn=%d x=%d y=%d z=%d", idx++,
             ArchiveProps_AnimMissName(f->miss), d != nullptr ? (int)d->tileCount : 0, (int)f->cutCount,
             d != nullptr ? (int)d->blockCount : 0, (int)f->lists, f->actor.isDrawn ? 1 : 0,
             (int)lroundf(f->actor.world.pos.x), (int)lroundf(f->actor.world.pos.y),
             (int)lroundf(f->actor.world.pos.z));
    }
    Addf(lines, "op=list result=ok count=%d", idx);
    return 0;
}

int32_t Near(int32_t n, std::vector<std::string>& lines) {
    struct Row {
        int32_t field, tile, cut;
        Vec3f pos;
        float dist;
    };
    std::vector<Row> rows;
    const Vec3f link = GET_PLAYER(gPlayState)->actor.world.pos;
    int32_t idx = 0;
    for (RsCropField* f : Fields()) {
        const ArchivePropsCropField* d = RsCropField_Get(f, gPlayState);
        for (int32_t i = 0; d != nullptr && i < d->tileCount; i++) {
            const Vec3f& p = d->tiles[i].pos;
            rows.push_back({ idx, i, f->cut[i], p, std::hypot(p.x - link.x, p.z - link.z) });
        }
        idx++;
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.dist < b.dist; });
    const int32_t shown = std::min(n, (int32_t)rows.size());
    for (int32_t i = 0; i < shown; i++) {
        const Row& r = rows[i];
        Addf(lines, "tile idx=%d tile=%d cut=%d x=%d y=%d z=%d dist=%d", r.field, r.tile, r.cut, (int)lroundf(r.pos.x),
             (int)lroundf(r.pos.y), (int)lroundf(r.pos.z), (int)lroundf(r.dist));
    }
    Addf(lines, "op=near result=ok count=%d", shown);
    return 0;
}

int32_t Cut(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::vector<RsCropField*> fields = Fields();
    int32_t idx = 0, tile = 0;
    if (!ParseInt(args[1], 0, (int32_t)fields.size() - 1, &idx)) {
        Addf(lines, "op=cut result=error error=bad_field fields=%d", (int)fields.size());
        return 1;
    }
    RsCropField* f = fields[idx];
    const ArchivePropsCropField* d = RsCropField_Get(f, gPlayState);
    std::vector<s16> tiles;
    if (d != nullptr && args[2] == "all") {
        for (int32_t i = 0; i < d->tileCount; i++) {
            tiles.push_back((s16)i);
        }
    } else if (d != nullptr && ParseInt(args[2], 0, d->tileCount - 1, &tile)) {
        tiles.push_back((s16)tile);
    } else {
        Addf(lines, "op=cut result=error error=bad_tile tiles=%d", d != nullptr ? (int)d->tileCount : 0);
        return 1;
    }
    const int32_t before = f->cutCount;
    RsCropField_Cut(f, gPlayState, tiles.data(), (s32)tiles.size(), "console");
    Addf(lines, "op=cut result=ok idx=%d cut=%d", idx, f->cutCount - before);
    return 0;
}

} // namespace

int32_t RsCropFieldConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "" : args[0];
    int32_t n = 6;

    if (gPlayState == nullptr) {
        Addf(lines, "op=%s result=error error=no_scene", sub.empty() ? "usage" : sub.c_str());
        return 1;
    }
    if (sub == "status" && args.size() == 1) {
        return Status(lines);
    }
    if (sub == "list" && args.size() == 1) {
        return List(lines);
    }
    if (sub == "near" && (args.size() == 1 || (args.size() == 2 && ParseInt(args[1], 1, 64, &n)))) {
        return Near(n, lines);
    }
    if (sub == "cut" && args.size() == 3) {
        return Cut(args, lines);
    }
    if (sub == "reset" && args.size() == 1) {
        int32_t grown = 0;
        for (RsCropField* f : Fields()) {
            grown += f->cutCount;
            f->cutCount = 0;
            memset(f->cut, 0, sizeof(f->cut));
        }
        Addf(lines, "op=reset result=ok grown=%d", grown);
        return 0;
    }
    if (sub == "stub" && args.size() == 2) {
        for (int32_t i = 0; i < 3; i++) {
            if (args[1] == kStubs[i]) {
                gRsCropStub = i;
                Addf(lines, "op=stub result=ok stub=%s", kStubs[i]);
                return 0;
            }
        }
    }
    if (sub == "drops" && args.size() == 2 && ParseInt(args[1], 0, 100, &n)) {
        gRsCropDropPercent = n;
        Addf(lines, "op=drops result=ok percent=%d", n);
        return 0;
    }
    if (sub == "height" && args.size() == 2 && ParseInt(args[1], 1, 200, &n)) {
        gRsCropHitHeight = n;
        Addf(lines, "op=height result=ok height=%d", n);
        return 0;
    }
    if (sub == "blocks" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        gRsCropBlocks = args[1] == "on" ? 1 : 0;
        Addf(lines, "op=blocks result=ok by_block=%d", (int)gRsCropBlocks);
        return 0;
    }
    lines.push_back("op=usage result=error usage=\"cropfield status | list | near [<n>] | cut <idx> <tile|all> | reset | "
                    "stub sway|still|none | drops <0-100> | height <1-200> | blocks on|off\"");
    return 1;
}

namespace {

const ConsoleSink::Command cropFieldCommand(
    "cropfield", RsCropFieldConsole_Run,
    "The wheat Link can cut, one actor a field (sturdy-bassoon#320): status | list | near [<n>] | cut <idx> <tile|all> "
    "| reset | stub sway|still|none | drops <0-100> | height <1-200> | blocks on|off. stub picks what a cut tile leaves, drops how often "
    "one drops something, reset stands it all up again. This session only.",
    { { "status|list|near|cut|reset|stub|drops|height|blocks", Ship::ArgumentType::TEXT },
      { "value", Ship::ArgumentType::TEXT, true },
      { "tile", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints cropFieldHints("cropfield", R"(
status                    fields, tiles, how many are cut
list                      each field, its tiles and place
near [<n>]                the tiles nearest Link
cut <idx> <tile|all>      cut wheat as the sword does
reset                     stand every tile up again
stub                      what a cut tile leaves behind
  sway                    short stalks that move in the wind
  still                   short stalks that hold still
  none                    bare ground
drops <0-100>             percent of cut tiles that roll a drop
height <1-200>            how high above ground a blade still cuts
blocks                    how untouched wheat is drawn
  on                      sixteen tiles at a time (the default)
  off                     each tile alone, to measure
)");

} // namespace

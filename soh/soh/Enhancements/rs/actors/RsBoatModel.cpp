// The boat's RS models (sturdy-bassoon#256, #262): each kind as one archive prop list in the boat's own model space -
// its hull at the origin, turn 0 (the lit export sits on the origin rule; only the generator's turn and move put
// copies into world space), and the skiff's Sailing parts (trim, keel, helm, sails) beside it at the template boats'
// offsets, welded onto the hull where RS shares their vertices. Rs_Boat draws it under its own matrix, so it follows
// the hull's position, yaw, bob and rock.
//
// Each archive is `rs-props-rs_boat_<kind>.o2r` in mods/, made by generate_props.py from the kind's committed
// placement list, soh/soh/custom/rs_boats/rs_boat_<kind>_props.json (docs/notes/2026-10-24-sailing-boat-prototype.md
// says how). Not in mods/: that kind draws its placeholder box.
//
// Held, not re-resolved, as ArchivePropLists.cpp holds a room's lists: the list's address is its resource's
// instruction vector, stable only while the resource lives. And loaded by its exact path, which never looks at alt/.


#include "RsBoat.h"
#include "RsNpcModel.h"
#include "soh/Enhancements/rs/boats/RsBoatFit.h"
#include "soh/Enhancements/rs/boats/RsBoatSail.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <fast/resource/type/DisplayList.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/resource/archive/ArchiveManager.h>
#include <spdlog/spdlog.h>

namespace {

// By list path, once each: a null entry is a path already looked for and not found.
std::map<std::string, std::shared_ptr<Fast::DisplayList>> sModels;
// Each held list's length, by its address (#338 spike: RsBoat_ListLength).
std::map<const Gfx*, u32> sLengths;

std::shared_ptr<Fast::DisplayList> Load(const char* path, bool quiet = false) {
    auto resources = Ship::Context::GetRawInstance()->GetResourceManager();
    if (!resources->GetArchiveManager()->HasFile(path)) {
        if (!quiet) {
            SPDLOG_INFO("[rs_boat] {} is in no mounted archive: that boat draws its placeholder box", path);
        }
        return nullptr;
    }
    auto list = std::dynamic_pointer_cast<Fast::DisplayList>(resources->LoadResource(path, true));
    if (list == nullptr || list->Instructions.empty()) {
        SPDLOG_WARN("[rs_boat] {} is not a display list: that boat draws its placeholder box", path);
        return nullptr;
    }
    SPDLOG_INFO("[rs_boat] drawing a boat from {}", path);
    sLengths[(const Gfx*)list->Instructions.data()] = (u32)list->Instructions.size();
    // Its textures that scroll in RS (Nieve's fire cape, sturdy-bassoon#352), before the caller can offer the list to
    // the bake: a baked draw keeps the rate it was recorded under. The rates bind to image paths and outlive the list.
    ArchiveProps::RegisterListScrolls(path);
    return list;
}

// By list path, once each: a null entry is a list with no recolour file, or one that would not read.
std::map<std::string, std::unique_ptr<RsBoatRecolour>> sRecolours;

// generate_props.py's THE RECOLOUR FILE: `segment`, `locs <part> <prop> <loc>...`, `slot <k> <part> <look> <n>
// <rgb>...`, `image <k> <name> <size>` (#287: slot k's cloth has texture coordinates for that sail's picture, in a
// square that size). A slot out of order, a part or look the build does not know, or more slots or tiers than fit: the
// whole file is refused, logged, and an empty table returned, so every slot the list calls is a no-op and it draws as
// its archive has it. An image line for a slot this file has not got, a sail this build does not know or that is
// another kind's, or a size that is not RS_BOAT_SAIL_SIZE (coordinates scaled for another square) is logged and
// skipped: that cloth draws its colour. Only a list with no file at all (an archive from before tiers) gets none.
std::unique_ptr<RsBoatRecolour> ReadRecolour(s32 kind, const std::string& path) {
    auto archives = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager();
    if (!archives->HasFile(path)) {
        return nullptr;
    }
    auto file = archives->LoadFile(path);
    if (file == nullptr || file->Buffer == nullptr) {
        SPDLOG_WARN("[rs_boat] {} would not load: its list draws as its archive has it", path);
        return std::make_unique<RsBoatRecolour>();
    }
    auto out = std::make_unique<RsBoatRecolour>();
    out->count = 0;
    std::istringstream text(std::string(file->Buffer->begin() + file->BufferOffset, file->Buffer->end()));
    std::string line;
    std::map<std::string, bool> checked;
    while (std::getline(text, line)) {
        std::istringstream w(line);
        std::string what;
        w >> what;
        if (what == "segment") {
            // The list calls this segment at this stride: RsBoat_Draw fills RS_BOAT_LOOK_SEGMENT at its own.
            int32_t segment = -1, stride = -1;
            std::string strideWord;
            w >> segment >> strideWord >> stride;
            if (segment != RS_BOAT_LOOK_SEGMENT || strideWord != "stride" || stride != RS_BOAT_RECOLOUR_STRIDE) {
                SPDLOG_ERROR("[rs_boat] {}: '{}' is not segment {} stride {}: its list draws as its archive has it", path,
                             line, RS_BOAT_LOOK_SEGMENT, RS_BOAT_RECOLOUR_STRIDE);
                return std::make_unique<RsBoatRecolour>();
            }
        } else if (what == "locs") {
            // The first placement of each part is its own (a trim's follow the hull): its locs are the catalogue's.
            std::string part, prop;
            w >> part >> prop;
            const int32_t slot = RsBoatFit_SlotByName(part.c_str());
            if (checked[part]) {
                continue;
            }
            checked[part] = true;
            int32_t loc;
            // A facility's first tier is 1: its 0 is empty (#288).
            for (int32_t tier = RsBoatFit_SlotIsCore(slot) ? 0 : 1; w >> loc; tier++) {
                const RsBoatTier* row = RsBoatFit_Tier(kind, slot, tier);
                if (row == nullptr || row->loc != loc) {
                    SPDLOG_WARN("[rs_boat] {}: {} tier {} draws loc {}, and the catalogue says {}", path, part, tier, loc,
                                row == nullptr ? -1 : row->loc);
                }
            }
        } else if (what == "slot") {
            int32_t k = -1, n = -1;
            std::string part, look;
            w >> k >> part >> look >> n;
            RsBoatRecolourSlot s = {};
            s.image = -1;
            s.part = part == "-" ? -1 : RsBoatFit_SlotByName(part.c_str());
            s.look = look == "-" ? -1 : RsBoatFit_LookByName(look.c_str());
            s.tierCount = n;
            bool ok = !w.fail() && k == out->count && k < RS_BOAT_RECOLOUR_MAX_SLOTS && n >= 0 &&
                      n <= RS_BOAT_RECOLOUR_MAX_TIERS && (part == "-" || s.part >= 0) && (look == "-" || s.look >= 0);
            for (int32_t t = 0; ok && t < n; t++) {
                int r = -1, g = -1, b = -1;
                ok = static_cast<bool>(w >> r >> g >> b) && r >= 0 && r <= 255 && g >= 0 && g <= 255 && b >= 0 && b <= 255;
                s.rgb[t][0] = r, s.rgb[t][1] = g, s.rgb[t][2] = b;
            }
            if (!ok) {
                SPDLOG_ERROR("[rs_boat] {}: slot line '{}' does not read: its list draws as its archive has it", path, line);
                return std::make_unique<RsBoatRecolour>();
            }
            out->slots[out->count++] = s;
        } else if (what == "image") {
            int32_t k = -1, size = 0;
            std::string name;
            w >> k >> name >> size;
            const int32_t sail = RsBoatSail_ByName(name.c_str());
            if (w.fail() || k < 0 || k >= out->count || sail < 0 || RsBoatSail_Kind(sail) != kind ||
                size != RS_BOAT_SAIL_SIZE) {
                SPDLOG_WARN("[rs_boat] {}: '{}' names no slot here, no sail of this kind, or not this build's square "
                            "({}): that cloth draws its colour",
                            path, line, RS_BOAT_SAIL_SIZE);
                continue;
            }
            out->slots[k].image = sail;
        }
    }
    SPDLOG_INFO("[rs_boat] {}: {} recolour slots", path, out->count);
    return out;
}

} // namespace

extern "C" const RsBoatRecolour* RsBoat_Recolour(s32 kind, const char* listPath) {
    auto found = sRecolours.find(listPath);
    if (found == sRecolours.end()) {
        found = sRecolours.emplace(listPath, ReadRecolour(kind, std::string(listPath) + ".recolour")).first;
    }
    return found->second.get();
}

extern "C" u32 RsBoat_ListLength(const Gfx* list) {
    auto found = sLengths.find(list);
    return found != sLengths.end() ? found->second : 0;
}

extern "C" Gfx* RsBoat_ModelList(const char* listPath) {
    auto found = sModels.find(listPath);
    if (found == sModels.end()) {
        found = sModels.emplace(listPath, Load(listPath)).first;
    }
    return found->second != nullptr ? (Gfx*)found->second->Instructions.data() : nullptr;
}

namespace {

// A list's flipbook copies (sturdy-bassoon#291): generate_props' `<list>.anim`, one line a copy, and each copy's
// pose lists under `<listdir>/copies/<id>/`, in the list's own space (a boat list's is the kind's model space).
// The record Rs_AnimProp reads, so RsAnimProp_PoseAt picks the pose; its arrays live beside it.
struct BoatAnimCopy {
    ArchivePropsAnimCopy c = {};
    std::vector<s32> frames;
    std::vector<s32> cycles;
    std::unique_ptr<Gfx* [][ARCHIVE_PROPS_PASSES]> lists;
    std::string rest; // its rest pose's list path, for the draw cull's reach
};
// By list path, read once: empty for a list with no table, or one that would not read (logged).
std::map<std::string, std::vector<std::unique_ptr<BoatAnimCopy>>> sAnims;

// One `.anim` line: `<id> <check> <frameStep> <startPose> <startCycle> <frame>:<cycles> ...`. The check pairs a map's
// actor row with its archive; a boat list has no row, so it is not read.
std::unique_ptr<BoatAnimCopy> ReadAnimLine(const std::string& listPath, const std::string& line) {
    std::istringstream w(line);
    std::string id, pose;
    s32 check = 0;
    auto copy = std::make_unique<BoatAnimCopy>();
    ArchivePropsAnimCopy& c = copy->c;
    if (!(w >> id >> check >> c.frameStep >> c.startPose >> c.startCycle)) {
        return nullptr;
    }
    while (w >> pose) {
        int frame = -1, cycles = 0;
        if (sscanf(pose.c_str(), "%d:%d", &frame, &cycles) != 2 || frame < 0 || cycles < 1) {
            return nullptr;
        }
        copy->frames.push_back(frame);
        copy->cycles.push_back(cycles);
    }
    c.poseCount = (s32)copy->frames.size();
    if (c.poseCount < 2 || c.poseCount > ARCHIVE_PROPS_ANIM_POSES_MAX || c.startPose < 0 || c.startPose >= c.poseCount ||
        c.startCycle < 0 || c.startCycle >= copy->cycles[c.startPose]) {
        return nullptr;
    }
    c.frames = copy->frames.data();
    c.cycles = copy->cycles.data();
    copy->lists.reset(new Gfx* [(size_t)c.poseCount + 1][ARCHIVE_PROPS_PASSES]());
    c.lists = copy->lists.get();
    const std::string dir = listPath.substr(0, listPath.rfind('/')) + "/copies/" + id + "/";
    copy->rest = dir + "rest";
    for (s32 k = 0; k <= c.poseCount; k++) {
        const std::string name = dir + (k < c.poseCount ? "f" + std::to_string(copy->frames[k]) : std::string("rest"));
        c.lists[k][ARCHIVE_PROPS_PASS_OPA] = RsBoat_ModelList(name.c_str());
        c.lists[k][ARCHIVE_PROPS_PASS_XLU] = RsBoat_TranslucentList(name.c_str());
        if (c.lists[k][ARCHIVE_PROPS_PASS_OPA] == nullptr) {
            SPDLOG_ERROR("[rs_boat] {}: copy {} has no pose list {}: none of the list's copies draws", listPath, id, name);
            return nullptr;
        }
    }
    return copy;
}

std::vector<std::unique_ptr<BoatAnimCopy>> ReadAnim(const std::string& listPath) {
    std::vector<std::unique_ptr<BoatAnimCopy>> out;
    auto archives = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager();
    const std::string path = listPath + ".anim";
    if (!archives->HasFile(path)) {
        return out;
    }
    auto file = archives->LoadFile(path);
    if (file == nullptr || file->Buffer == nullptr) {
        SPDLOG_WARN("[rs_boat] {} would not load: its flipbook copies draw nothing", path);
        return out;
    }
    std::istringstream text(std::string(file->Buffer->begin() + file->BufferOffset, file->Buffer->end()));
    std::string line;
    while (std::getline(text, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        auto copy = ReadAnimLine(listPath, line);
        if (copy == nullptr) {
            SPDLOG_ERROR("[rs_boat] {}: '{}' does not read: none of the list's flipbook copies draws", path, line);
            return {};
        }
        out.push_back(std::move(copy));
    }
    SPDLOG_INFO("[rs_boat] {}: {} flipbook copies", path, out.size());
    return out;
}

} // namespace

extern "C" const ArchivePropsAnimCopy* RsBoat_AnimCopy(const char* listPath, s32 copy) {
    auto found = sAnims.find(listPath);
    if (found == sAnims.end()) {
        found = sAnims.emplace(listPath, ReadAnim(listPath)).first;
    }
    return copy >= 0 && copy < (s32)found->second.size() ? &found->second[copy]->c : nullptr;
}

namespace {

// THE LIMBS (RsNpcModel.h): one `<list>.<name>.limbs` table, limb_pack.py's format, held once a path.
struct NpcLimbTable {
    RsNpcLimbs c{};
    std::vector<u16> labels;
    std::vector<u16> cycles;
    std::vector<f32> m;
};
std::map<std::string, std::unique_ptr<NpcLimbTable>> sLimbs;

std::unique_ptr<NpcLimbTable> ReadLimbs(const std::string& path) {
    auto archives = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager();
    if (!archives->HasFile(path)) {
        SPDLOG_INFO("[rs_npc] {} is in no mounted archive: that NPC stands at rest", path);
        return nullptr;
    }
    auto file = archives->LoadFile(path);
    if (file == nullptr || file->Buffer == nullptr) {
        SPDLOG_WARN("[rs_npc] {} would not load: that NPC stands at rest", path);
        return nullptr;
    }
    const uint8_t* p = (const uint8_t*)file->Buffer->data() + file->BufferOffset;
    const size_t size = file->Buffer->size() - file->BufferOffset;
    uint16_t head[6];
    if (size < 16 || memcmp(p, "RSLB", 4) != 0) {
        SPDLOG_ERROR("[rs_npc] {} is not a limb table: that NPC stands at rest", path);
        return nullptr;
    }
    memcpy(head, p + 4, sizeof(head));
    auto out = std::make_unique<NpcLimbTable>();
    const size_t slots = head[1], frames = head[2];
    const size_t want = 16 + 2 * slots + 2 * frames + 4 * 12 * slots * frames;
    if (head[0] != 1 || slots == 0 || frames == 0 || size != want) {
        SPDLOG_ERROR("[rs_npc] {}: version {} slots {} frames {} in {} bytes does not read: that NPC stands at rest",
                     path, head[0], slots, frames, size);
        return nullptr;
    }
    out->labels.resize(slots);
    out->cycles.resize(frames);
    out->m.resize(12 * slots * frames);
    memcpy(out->labels.data(), p + 16, 2 * slots);
    memcpy(out->cycles.data(), p + 16 + 2 * slots, 2 * frames);
    memcpy(out->m.data(), p + 16 + 2 * slots + 2 * frames, 4 * 12 * slots * frames);
    out->c.slots = (u16)slots;
    out->c.frames = (u16)frames;
    out->c.frameStep = (s16)head[3];
    out->c.sequence = head[4];
    out->c.flags = head[5];
    out->c.labels = out->labels.data();
    out->c.cycles = out->cycles.data();
    out->c.m = out->m.data();
    out->c.totalCycles = 0;
    for (u16 c : out->cycles) {
        out->c.totalCycles += c > 0 ? c : 1;
    }
    SPDLOG_INFO("[rs_npc] {}: {} labels, {} frames, {} cycles a loop", path, slots, frames, out->c.totalCycles);
    return out;
}

} // namespace

// THE LIMBS: `<listPath>.<name>.limbs`, or NULL (logged once) when the archive has none or it does not read.
extern "C" const RsNpcLimbs* RsBoat_Limbs(const char* listPath, const char* name) {
    const std::string path = std::string(listPath) + "." + name + ".limbs";
    auto found = sLimbs.find(path);
    if (found == sLimbs.end()) {
        found = sLimbs.emplace(path, ReadLimbs(path)).first;
    }
    return found->second != nullptr ? &found->second->c : nullptr;
}

// A std::map never moves what it holds, so the address stays good.
extern "C" RsNpcTables* RsBoat_NpcTables(const char* listPath) {
    static std::map<std::string, RsNpcTables> sNpcTables;
    return &sNpcTables[listPath];
}

extern "C" const char* RsBoat_AnimRestPath(const char* listPath, s32 copy) {
    return RsBoat_AnimCopy(listPath, copy) != nullptr ? sAnims[listPath][copy]->rest.c_str() : nullptr;
}

extern "C" Gfx* RsBoat_TranslucentList(const char* listPath) {
    const std::string path = std::string(listPath) + ".xlu";
    auto found = sModels.find(path);
    if (found == sModels.end()) {
        found = sModels.emplace(path, Load(path.c_str(), true)).first;
    }
    return found->second != nullptr ? (Gfx*)found->second->Instructions.data() : nullptr;
}

// A rigid archive model under an actor's matrix, drawn by the static bake (sturdy-bassoon#338 phase 1): RigidBake.h.

#include "RigidBake.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <fast/StaticMeshCache.h>
#include <spdlog/spdlog.h>

namespace {

constexpr uint8_t kOpNoop = 0x00;
constexpr uint8_t kOpPipeSync = 0xE7;
constexpr uint8_t kOpPrimColor = 0xFA;
constexpr uint8_t kOpEnvColor = 0xFB;
constexpr uint8_t kOpDl = 0xDE;
constexpr uint8_t kOpEndDl = 0xDF;
static_assert(G_DL == kOpDl && G_ENDDL == kOpEndDl, "the F3DEX2 opcodes the copies are patched by");

// A table is held only while it changes this rarely: past this many copies of one list, a table that changes every
// tick (a colour that animates) would grow without end, so that list is refused instead.
constexpr size_t kMaxVariants = 16;

uint8_t Op(const Gfx& g) {
    return (uint8_t)((g.words.w0 >> 24) & 0xFF);
}

struct Bound {
    std::string name;
    std::vector<Gfx> table;
    std::vector<Gfx> list;
    uint64_t draws = 0;
};

bool sOn = false;
std::map<const Gfx*, std::vector<std::unique_ptr<Bound>>> sBound;
// By name and reason: how many draws were kept interpreted.
std::map<std::pair<std::string, std::string>, uint64_t> sRefused;

void Refuse(const char* name, const char* why) {
    auto key = std::make_pair(std::string(name != nullptr ? name : "?"), std::string(why));
    if (sRefused[key]++ == 0) {
        SPDLOG_INFO("[rigidbake] {} kept interpreted: {}", key.first, why);
    }
}

// Why a table cannot be held, or nullptr. Only colour and no-op slots: a slot that calls another list (a sail's
// picture material, built in the frame's graph memory each tick) would be a pointer the copy outlives.
const char* TableRefusal(const Gfx* table, u32 count) {
    for (u32 i = 0; i < count; i++) {
        const uint8_t op = Op(table[i]);
        if (op == kOpDl) {
            return "its segment table calls another list (a picture material built each tick)";
        }
        if (op != kOpNoop && op != kOpPipeSync && op != kOpPrimColor && op != kOpEnvColor && op != kOpEndDl) {
            return "its segment table holds a command a held copy cannot vouch for";
        }
    }
    return nullptr;
}

std::unique_ptr<Bound> Make(const Gfx* list, u32 length, const char* name, u8 segment, const Gfx* table,
                            u32 tableCount, const char** why) {
    auto b = std::make_unique<Bound>();
    b->name = name != nullptr ? name : "?";
    b->table.assign(table, table + tableCount);
    b->list.assign(list, list + length);
    const uintptr_t tableBytes = (uintptr_t)tableCount * sizeof(Gfx);
    for (Gfx& g : b->list) {
        if (Op(g) != kOpDl || (g.words.w1 & 1) == 0 || ((g.words.w1 >> 24) & 0xFF) != segment) {
            continue;
        }
        const uintptr_t offset = g.words.w1 & 0x00FFFFFE;
        if (tableCount == 0 || offset >= tableBytes || offset % sizeof(Gfx) != 0) {
            *why = "the list calls its segment past the table given";
            return nullptr;
        }
        g.words.w1 = (uintptr_t)b->table.data() + offset;
    }
    if (b->list.empty() || Op(b->list.back()) != kOpEndDl) {
        *why = "the list does not end where its length says";
        return nullptr;
    }
    return b;
}

const char* StateName(Fast::StaticBakeEntryState s) {
    switch (s) {
        case Fast::StaticBakeEntryState::Unbaked:
            return "unbaked";
        case Fast::StaticBakeEntryState::Baked:
            return "baked";
        case Fast::StaticBakeEntryState::Rejected:
            return "rejected";
        default:
            return "not_registered";
    }
}

void Addf(std::vector<std::string>& lines, const char* fmt, ...) {
    char buf[768];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    lines.emplace_back(buf);
}

} // namespace

extern "C" s32 RigidBake_IsOn(void) {
    return sOn ? 1 : 0;
}

extern "C" void RigidBake_SetOn(s32 on) {
    sOn = on != 0;
}

extern "C" Gfx* RigidBake_List(Gfx* list, u32 length, const char* name, u8 segment, const Gfx* table, u32 tableCount) {
    if (!sOn || list == nullptr) {
        return list;
    }
    if (length == 0) {
        Refuse(name, "its length is unknown");
        return list;
    }
    auto& variants = sBound[list];
    Bound* found = nullptr;
    for (auto& v : variants) {
        if (v->table.size() == tableCount &&
            (tableCount == 0 || memcmp(v->table.data(), table, tableCount * sizeof(Gfx)) == 0)) {
            found = v.get();
            break;
        }
    }
    if (found == nullptr) {
        const char* why = TableRefusal(table, tableCount);
        if (why == nullptr && variants.size() >= kMaxVariants) {
            why = "its segment table changed more often than a held copy allows";
        }
        std::unique_ptr<Bound> b = why == nullptr ? Make(list, length, name, segment, table, tableCount, &why) : nullptr;
        if (b == nullptr) {
            Refuse(name, why);
            return list;
        }
        variants.push_back(std::move(b));
        found = variants.back().get();
    }
    // Every draw: a scene change resets the bake's registry, and registering a key it holds is a lookup.
    Fast::StaticBakeRegister(found->list.data());
    found->draws++;
    return found->list.data();
}

extern "C" void RigidBake_NoteInterpreted(const char* name, const char* why) {
    if (sOn) {
        Refuse(name, why);
    }
}

void RigidBake_Report(std::vector<std::string>& lines) {
    uint32_t held = 0, baked = 0, rejected = 0, unbaked = 0;
    std::vector<std::string> rows;
    for (const auto& kv : sBound) {
        int k = 0;
        for (const auto& v : kv.second) {
            const Fast::StaticBakeEntryInfo e = Fast::StaticBakeGetEntry(v->list.data());
            held++;
            baked += e.state == Fast::StaticBakeEntryState::Baked ? 1 : 0;
            rejected += e.state == Fast::StaticBakeEntryState::Rejected ? 1 : 0;
            unbaked += e.state == Fast::StaticBakeEntryState::Unbaked ? 1 : 0;
            Addf(rows,
                 "op=rigid list=%s variant=%d state=%s draws=%u tris=%u wind_tris=%u scroll_draws=%u wobble_tris=%u "
                 "drawn=%llu reason=\"%s\"",
                 v->name.c_str(), k++, StateName(e.state), e.draws, e.tris, e.windTris, e.scrollingDraws,
                 e.wobbleTris, (unsigned long long)v->draws, e.rejectReason != nullptr ? e.rejectReason : "-");
        }
    }
    Addf(lines, "op=rigid result=ok on=%d held=%u baked=%u rejected=%u unbaked=%u refused=%u", sOn ? 1 : 0, held, baked,
         rejected, unbaked, (uint32_t)sRefused.size());
    lines.insert(lines.end(), rows.begin(), rows.end());
    for (const auto& kv : sRefused) {
        Addf(lines, "op=rigid refused=%s draws=%llu reason=\"%s\"", kv.first.first.c_str(),
             (unsigned long long)kv.second, kv.first.second.c_str());
    }
}

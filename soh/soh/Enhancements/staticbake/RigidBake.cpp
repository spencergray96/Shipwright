// A rigid archive model under an actor's matrix, drawn by the static bake (sturdy-bassoon#338 phase 1): RigidBake.h.

#include "RigidBake.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include <fast/StaticMeshCache.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/console/ConsoleSink.h"

using ConsoleSink::Addf;

namespace {

constexpr uint8_t kOpNoop = 0x00;
constexpr uint8_t kOpPipeSync = 0xE7;
constexpr uint8_t kOpPrimColor = 0xFA;
constexpr uint8_t kOpEnvColor = 0xFB;
constexpr uint8_t kOpDl = 0xDE;
constexpr uint8_t kOpEndDl = 0xDF;
static_assert(G_DL == kOpDl && G_ENDDL == kOpEndDl, "the F3DEX2 opcodes the copies are patched by");

// A table is held only while it changes this rarely: past this many tables of one list (held or refused), a table that
// changes every tick (a colour that animates) would grow without end. So the list's next new table is interpreted for
// the rest of the session, under one catch-all entry, and the report says so.
constexpr size_t kMaxVariants = 16;

uint8_t Op(const Gfx& g) {
    return (uint8_t)((g.words.w0 >> 24) & 0xFF);
}

// One table of one list: a held copy, or a refusal remembered so a refused draw costs a compare and nothing more.
struct Bound {
    std::string name;
    std::vector<Gfx> table;
    std::vector<Gfx> list;    // empty when refused
    const char* refusal = nullptr; // a literal: why this table, or past the cap every new one, stays interpreted
    bool catchAll = false;    // matches any table: the list is past kMaxVariants
    bool retired = false;     // its table calls a retired list (RigidBake_Retire): never matched, never counted
    uint64_t draws = 0;
};

bool sOn = true;
std::map<const Gfx*, std::vector<std::unique_ptr<Bound>>> sBound;
// The lists a table slot may call (RigidBake_Hold): a sail's picture material, held by its caller (#339).
std::unordered_set<const Gfx*> sHeldCallees;
uint32_t sRetiredCopies = 0;

// Why a table cannot be held, or nullptr. Only colour and no-op slots, and calls to held lists: a slot that calls
// any other list (a picture material built in the frame's graph memory) would be a pointer the copy outlives.
const char* TableRefusal(const Gfx* table, u32 count) {
    for (u32 i = 0; i < count; i++) {
        const uint8_t op = Op(table[i]);
        if (op == kOpDl) {
            if (sHeldCallees.count((const Gfx*)table[i].words.w1) != 0) {
                continue;
            }
            return "its segment table calls a list it does not hold (a picture material built each tick)";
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

} // namespace

extern "C" s32 RigidBake_IsOn(void) {
    return sOn ? 1 : 0;
}

extern "C" void RigidBake_SetOn(s32 on) {
    sOn = on != 0;
}

extern "C" Gfx* RigidBake_List(Gfx* list, u32 length, const char* name, const char* detail, u8 segment,
                               const Gfx* table, u32 tableCount) {
    if (!sOn || list == nullptr) {
        return list;
    }
    auto& variants = sBound[list];
    Bound* found = nullptr;
    size_t live = 0;
    for (auto& v : variants) {
        if (v->retired) {
            continue;
        }
        live++;
        if (v->catchAll || (v->table.size() == tableCount &&
                            (tableCount == 0 || memcmp(v->table.data(), table, tableCount * sizeof(Gfx)) == 0))) {
            found = v.get();
            break;
        }
    }
    if (found == nullptr) {
        // A table not seen before: a copy, or a refusal remembered. Only here is anything formatted or allocated.
        const std::string full = std::string(name != nullptr ? name : "?") + (detail != nullptr ? detail : "");
        const char* why = length == 0 ? "its length is unknown" : TableRefusal(table, tableCount);
        const bool past = why == nullptr && live >= kMaxVariants;
        if (past) {
            why = "its colour table changed more often than the held copies allow: every new one is interpreted";
        }
        std::unique_ptr<Bound> b = why == nullptr ? Make(list, length, full.c_str(), segment, table, tableCount, &why)
                                                  : nullptr;
        if (b == nullptr) {
            b = std::make_unique<Bound>();
            b->name = full;
            b->refusal = why;
            b->catchAll = past;
            if (!past) {
                b->table.assign(table, table + tableCount);
            }
            SPDLOG_INFO("[rigidbake] {} kept interpreted: {}", full, why);
        }
        variants.push_back(std::move(b));
        found = variants.back().get();
    }
    found->draws++;
    if (found->refusal != nullptr) {
        return list;
    }
    // Every draw: a scene change resets the bake's registry, and registering a key it holds is a lookup.
    Fast::StaticBakeRegister(found->list.data());
    return found->list.data();
}

extern "C" void RigidBake_Hold(const Gfx* callee) {
    if (callee != nullptr) {
        sHeldCallees.insert(callee);
    }
}

extern "C" void RigidBake_Retire(const Gfx* callee) {
    if (callee == nullptr || sHeldCallees.erase(callee) == 0) {
        return;
    }
    for (auto& kv : sBound) {
        bool retiredHere = false;
        for (auto& v : kv.second) {
            if (v->retired || v->catchAll) {
                continue;
            }
            const bool calls = std::any_of(v->table.begin(), v->table.end(), [callee](const Gfx& g) {
                return Op(g) == kOpDl && (const Gfx*)g.words.w1 == callee;
            });
            if (!calls) {
                continue;
            }
            v->retired = true;
            retiredHere = true;
            sRetiredCopies++;
            if (!v->list.empty()) {
                // Its buffer and its texture (a 1024-square picture is 4 MB) go now. A tick's display list still
                // replaying the copy finds it unregistered and interprets it: the copy, its table and the material are
                // never freed, and the caller keeps the pixels past that tick (RsBoatSail's kRetireFrames). Called
                // between frames, never mid-draw, so the bake is never recording the copy when it is forgotten.
                Fast::StaticBakeForget(v->list.data());
            }
        }
        // A list that went past the cap refused every new table under one catch-all. A retire frees room under the
        // cap, so the catch-all goes too: else a reimported picture would stay interpreted for the session.
        for (auto& v : kv.second) {
            if (retiredHere && v->catchAll && !v->retired) {
                v->retired = true;
            }
        }
    }
}

void RigidBake_Report(std::vector<std::string>& lines) {
    uint32_t held = 0, baked = 0, rejected = 0, unbaked = 0;
    std::vector<std::string> rows;
    std::vector<std::string> refusals;
    for (const auto& kv : sBound) {
        int k = 0;
        for (const auto& v : kv.second) {
            if (v->retired) {
                continue;
            }
            if (v->refusal != nullptr) {
                Addf(refusals, "op=rigid refused=%s draws=%llu reason=\"%s\"", v->name.c_str(),
                     (unsigned long long)v->draws, v->refusal);
                continue;
            }
            const Fast::StaticBakeEntryInfo e = Fast::StaticBakeGetEntry(v->list.data());
            held++;
            baked += e.state == Fast::StaticBakeEntryState::Baked ? 1 : 0;
            rejected += e.state == Fast::StaticBakeEntryState::Rejected ? 1 : 0;
            unbaked += e.state == Fast::StaticBakeEntryState::Unbaked ? 1 : 0;
            Addf(rows,
                 "op=rigid list=%s key=%p variant=%d state=%s draws=%u tris=%u wind_tris=%u scroll_draws=%u "
                 "wobble_tris=%u drawn=%llu reason=\"%s\"",
                 v->name.c_str(), (const void*)v->list.data(), k++, StateName(e.state), e.draws, e.tris, e.windTris,
                 e.scrollingDraws, e.wobbleTris, (unsigned long long)v->draws,
                 e.rejectReason != nullptr ? e.rejectReason : "-");
        }
    }
    Addf(lines, "op=rigid result=ok on=%d held=%u baked=%u rejected=%u unbaked=%u refused=%u retired=%u callees=%u "
         "faded=%llu",
         sOn ? 1 : 0, held, baked, rejected, unbaked, (uint32_t)refusals.size(), sRetiredCopies,
         (uint32_t)sHeldCallees.size(),
         (unsigned long long)Fast::StaticBakeGetFadedIntercepts());
    lines.insert(lines.end(), rows.begin(), rows.end());
    lines.insert(lines.end(), refusals.begin(), refusals.end());
}

// A rigid archive model under an actor's matrix, drawn by the static bake (sturdy-bassoon#338 phase 1): RigidBake.h.

#include "RigidBake.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include <fast/StaticMeshCache.h>
#include <spdlog/spdlog.h>

#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "variables.h"
}

using ConsoleSink::Addf;

namespace {

constexpr uint8_t kOpNoop = 0x00;
constexpr uint8_t kOpPipeSync = 0xE7;
constexpr uint8_t kOpPrimColor = 0xFA;
constexpr uint8_t kOpEnvColor = 0xFB;
constexpr uint8_t kOpDl = 0xDE;
constexpr uint8_t kOpEndDl = 0xDF;
static_assert(G_DL == kOpDl && G_ENDDL == kOpEndDl, "the F3DEX2 opcodes the copies are patched by");

// Game frames a replaced copy (and a retired held list) outlives the change: a tick's display list is replayed for
// every interpolated frame after it, so it must still be there for those. RsBoatSail keeps a replaced picture's
// pixels as long (its kRetireFrames), which is what lets this free a material that loads them on the same frame.
constexpr int kFreeAfterFrames = 4;

// A list whose table changed this often (kFastChanges changes within kFastWindow game frames, 20 a second) is changing
// faster than a player changes a sail: an animation. It is interpreted until its table has held still for kFastWindow
// frames, then baked again, rather than recorded and thrown away every tick. A player clicking through colours as fast
// as they can only reaches it for that second.
constexpr size_t kFastChanges = 4;
constexpr uint64_t kFastWindow = 20;

uint8_t Op(const Gfx& g) {
    return (uint8_t)((g.words.w0 >> 24) & 0xFF);
}

// The held copy of one list for one table, or a refusal of that table (`list` empty).
struct Bound {
    std::string name;
    std::vector<Gfx> table;
    std::vector<Gfx> list;
    const char* refusal = nullptr; // a literal: why this table stays interpreted
    uint64_t draws = 0;
};

// One source list: its current copy only. A table change retires the copy it had (sturdy-bassoon#339): the old look
// is gone from every boat of the kind (a kind has one fit-out), so nothing will draw it again, and keeping it would
// put a limit on how often a player can change a sail in one session.
struct ListState {
    std::string name;
    std::vector<Gfx> table;         // the table seen last, held or not
    bool seen = false;
    std::unique_ptr<Bound> current; // null while the list is changing too fast
    std::deque<uint64_t> changes;   // the frames of its recent table changes
    uint64_t changesTotal = 0;
    uint64_t fastDraws = 0; // draws interpreted because it was changing too fast
};

struct Freeing {
    std::unique_ptr<Bound> bound; // a retired copy, or
    void* callee = nullptr;       // a retired held list (malloc'd by its holder)
    int framesLeft = kFreeAfterFrames;
};

bool sOn = true;
bool sSmoothShade = true;
uint64_t sFrame = 0;
std::map<const Gfx*, ListState> sLists;
// The lists a table slot may call (RigidBake_Hold): a sail's picture material (#339). The bake owns them.
std::unordered_set<const Gfx*> sHeldCallees;
std::vector<Freeing> sFreeing;
uint64_t sRetiredCopies = 0;
uint64_t sFreedCopies = 0;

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

std::unique_ptr<Bound> Make(const Gfx* list, u32 length, const std::string& name, u8 segment, const Gfx* table,
                            u32 tableCount) {
    auto b = std::make_unique<Bound>();
    b->name = name;
    b->table.assign(table, table + tableCount);
    b->refusal = length == 0 ? "its length is unknown" : TableRefusal(table, tableCount);
    if (b->refusal != nullptr) {
        return b;
    }
    b->list.assign(list, list + length);
    const uintptr_t tableBytes = (uintptr_t)tableCount * sizeof(Gfx);
    for (Gfx& g : b->list) {
        if (Op(g) != kOpDl || (g.words.w1 & 1) == 0 || ((g.words.w1 >> 24) & 0xFF) != segment) {
            continue;
        }
        const uintptr_t offset = g.words.w1 & 0x00FFFFFE;
        if (tableCount == 0 || offset >= tableBytes || offset % sizeof(Gfx) != 0) {
            b->refusal = "the list calls its segment past the table given";
            break;
        }
        g.words.w1 = (uintptr_t)b->table.data() + offset;
    }
    if (b->refusal == nullptr && (b->list.empty() || Op(b->list.back()) != kOpEndDl)) {
        b->refusal = "the list does not end where its length says";
    }
    if (b->refusal != nullptr) {
        b->list.clear();
    }
    return b;
}

// The copy leaves the bake now (its GPU buffer and textures go: a 1024-square picture is 4 MB) and memory a few frames
// later. Between the two, a tick's display list still replaying it finds it unregistered and interprets it. Retired
// between frames, never mid-draw, so the bake is never recording the copy when it is forgotten.
void Retire(std::unique_ptr<Bound> b) {
    if (b == nullptr) {
        return;
    }
    if (!b->list.empty()) {
        Fast::StaticBakeForget(b->list.data());
        sRetiredCopies++;
    }
    Freeing f;
    f.bound = std::move(b);
    sFreeing.push_back(std::move(f));
}

bool Calls(const Bound& b, const Gfx* callee) {
    return std::any_of(b.table.begin(), b.table.end(),
                       [callee](const Gfx& g) { return Op(g) == kOpDl && (const Gfx*)g.words.w1 == callee; });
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

// The sun and moon as Environment_Update aims them by the clock (z_kankyo.c, light1Dir and light2Dir), before the cast
// to whole numbers and without the engine's sine table. A scene lit from fixed settings has other directions, and the
// bake leaves a light that matches neither as it is.
void SetFineLights() {
    const float a = (float)(uint16_t)(gSaveContext.dayTime - 0x8000) * (float)(M_PI / 32768.0);
    const float sun[3] = { -sinf(a) * 120.0f, cosf(a) * 120.0f, cosf(a) * 20.0f };
    const float dirs[2][3] = { { sun[0], sun[1], sun[2] }, { -sun[0], -sun[1], -sun[2] } };
    Fast::StaticBakeSetFineLights(dirs, 2);
}

void OnFrameRigidBake() {
    sFrame++;
    SetFineLights();
    for (auto it = sFreeing.begin(); it != sFreeing.end();) {
        if (--it->framesLeft > 0) {
            ++it;
            continue;
        }
        if (it->bound != nullptr) {
            sFreedCopies++;
        }
        std::free(it->callee);
        it = sFreeing.erase(it);
    }
}

void RegisterRigidBake() {
    // ShipInit "*" functions re-run on preset apply and config drop.
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;
    COND_HOOK(OnGameFrameUpdate, true, OnFrameRigidBake);
}

RegisterShipInitFunc sRigidBakeInit(RegisterRigidBake);

} // namespace

extern "C" s32 RigidBake_IsOn(void) {
    return sOn ? 1 : 0;
}

extern "C" void RigidBake_SetOn(s32 on) {
    sOn = on != 0;
}

extern "C" s32 RigidBake_SmoothShadeOn(void) {
    return sSmoothShade ? 1 : 0;
}

extern "C" void RigidBake_SetSmoothShade(s32 on) {
    sSmoothShade = on != 0;
}

extern "C" Gfx* RigidBake_List(Gfx* list, u32 length, const char* name, const char* detail, u8 segment,
                               const Gfx* table, u32 tableCount) {
    if (!sOn || list == nullptr) {
        return list;
    }
    ListState& st = sLists[list];
    const bool same = st.seen && st.table.size() == tableCount &&
                      (tableCount == 0 || memcmp(st.table.data(), table, tableCount * sizeof(Gfx)) == 0);
    if (!same) {
        // A new look: the old copy goes. Only here is anything formatted or allocated.
        if (!st.seen) {
            st.name = std::string(name != nullptr ? name : "?") + (detail != nullptr ? detail : "");
        } else {
            st.changes.push_back(sFrame);
            st.changesTotal++;
        }
        st.seen = true;
        st.table.assign(table, table + tableCount);
        Retire(std::move(st.current));
    }
    while (!st.changes.empty() && sFrame - st.changes.front() >= kFastWindow) {
        st.changes.pop_front();
    }
    if (st.current == nullptr) {
        if (st.changes.size() >= kFastChanges) {
            st.fastDraws++;
            return list;
        }
        st.current = Make(list, length, st.name, segment, table, tableCount);
        if (st.current->refusal != nullptr) {
            SPDLOG_INFO("[rigidbake] {} kept interpreted: {}", st.name, st.current->refusal);
        }
    }
    Bound& b = *st.current;
    b.draws++;
    if (b.refusal != nullptr) {
        return list;
    }
    // Every draw: a scene change resets the bake's registry, and registering a key it holds is a lookup.
    Fast::StaticBakeRegister(b.list.data());
    Fast::StaticBakeSetSmoothShade(b.list.data(), sSmoothShade);
    return b.list.data();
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
    // A list's next draw has a new table anyway (the caller makes a new material), but its copy goes now, with the
    // material it calls: the two are freed on the same frame.
    for (auto& kv : sLists) {
        ListState& st = kv.second;
        if (st.current != nullptr && Calls(*st.current, callee)) {
            Retire(std::move(st.current)); // its next draw's new table counts as a change, as any other does
        }
    }
    Freeing f;
    f.callee = const_cast<Gfx*>(callee);
    sFreeing.push_back(std::move(f));
}

void RigidBake_Report(std::vector<std::string>& lines) {
    uint32_t held = 0, baked = 0, rejected = 0, unbaked = 0, fast = 0;
    uint64_t changes = 0;
    std::vector<std::string> rows;
    std::vector<std::string> refusals;
    for (const auto& kv : sLists) {
        const ListState& st = kv.second;
        changes += st.changesTotal;
        if (st.current == nullptr) {
            if (!st.seen) {
                continue; // retired with its picture, not drawn since
            }
            fast++;
            Addf(rows, "op=rigid list=%s state=fast changes=%llu fast_draws=%llu", st.name.c_str(),
                 (unsigned long long)st.changesTotal, (unsigned long long)st.fastDraws);
            continue;
        }
        const Bound& b = *st.current;
        if (b.refusal != nullptr) {
            Addf(refusals, "op=rigid refused=%s draws=%llu reason=\"%s\"", st.name.c_str(),
                 (unsigned long long)b.draws, b.refusal);
            continue;
        }
        const Fast::StaticBakeEntryInfo e = Fast::StaticBakeGetEntry(b.list.data());
        held++;
        baked += e.state == Fast::StaticBakeEntryState::Baked ? 1 : 0;
        rejected += e.state == Fast::StaticBakeEntryState::Rejected ? 1 : 0;
        unbaked += e.state == Fast::StaticBakeEntryState::Unbaked ? 1 : 0;
        Addf(rows,
             "op=rigid list=%s key=%p state=%s draws=%u tris=%u wind_tris=%u scroll_draws=%u wobble_tris=%u drawn=%llu "
             "changes=%llu fast_draws=%llu reason=\"%s\"",
             st.name.c_str(), (const void*)b.list.data(), StateName(e.state), e.draws, e.tris, e.windTris,
             e.scrollingDraws, e.wobbleTris, (unsigned long long)b.draws, (unsigned long long)st.changesTotal,
             (unsigned long long)st.fastDraws, e.rejectReason != nullptr ? e.rejectReason : "-");
    }
    Addf(lines,
         "op=rigid result=ok on=%d held=%u baked=%u rejected=%u unbaked=%u refused=%u fast=%u changes=%llu "
         "retired=%llu freed=%llu freeing=%u callees=%u faded=%llu",
         sOn ? 1 : 0, held, baked, rejected, unbaked, (uint32_t)refusals.size(), fast, (unsigned long long)changes,
         (unsigned long long)sRetiredCopies, (unsigned long long)sFreedCopies, (uint32_t)sFreeing.size(),
         (uint32_t)sHeldCallees.size(), (unsigned long long)Fast::StaticBakeGetFadedIntercepts());
    lines.insert(lines.end(), rows.begin(), rows.end());
    lines.insert(lines.end(), refusals.begin(), refusals.end());
}

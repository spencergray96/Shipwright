/*
 * LinkHands.cpp - the scroll's hands, cut from Link's own model (sturdy-bassoon#299). LinkHands.h has the design.
 *
 * What was measured to write this, so the next reader does not have to (from the extracted oot.o2r; the run
 * record in sturdy-bassoon docs/test-runs/ has the script):
 *   - LIMB FRAMES. The forearm runs along its own +x: its child, the hand, sits at (754, 0, 0) adult and
 *     (514, 0, 0) child. The upper arm is 919 adult / 581 child long (the forearm's own offset). The hand's
 *     fingers run along the HAND's +y, not +x: an adult fist spans x -308..315, y 2..679, z -302..262 (child
 *     -210..200, -2..499, -206..175), so a straight wrist is a quarter turn about z.
 *   - WELDS. The forearm list loads matrix slot 10 (upper arm) for its elbow and then 11 (itself); the upper arm
 *     loads 17 for its shoulder and then 10; the hand lists load nothing (they draw under whatever is loaded).
 *     The right arm is 13, 14, 15. The plates: Plate1 (the bracer) loads the forearm's slot, Plate2 (open) and
 *     Plate3 (fist) the hand's; the child's Goron bracelet loads the LEFT forearm's only.
 *   - COLOUR. Only the upper arm combines with ENVIRONMENT - the tunic's sleeve. The forearm and hand are
 *     TEXEL0 x SHADE then PRIMITIVE (white): skin, the white sleeve and the leather bracer, the same in every
 *     tunic. So the tunic shows on the hands only if the upper arm is on screen.
 *
 * Author: Spencer (with Claude)
 * Created: 2026-11-07
 */

#include "LinkHandsDraw.h"
#include "LinkHandsTuning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>

#include <libultraship/bridge/consolevariablebridge.h>
#include <libultraship/bridge/resourcebridge.h>

#include "PauseLink.h"
#include "soh/cvar_prefixes.h"
#include "soh/ResourceManagerHelpers.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
#include "objects/object_link_boy/object_link_boy.h"
#include "objects/object_link_child/object_link_child.h"
extern Color_RGB8 sTunicColors[];
extern Color_RGB8 sGauntletColors[];
}

using namespace RsHands;

// --- the data: hand sets and arm pieces ------------------------------------------------------------------------

// One age's arms. Index [side] is the SCREEN side, and screen left is Link's left: the POV is his.
struct RsHandSet {
    const char* id;
    const char* upper[2];
    const char* forearm[2];
    const char* hand[2][kGripCount];
};

static const RsHandSet kHandSets[2] = {
    { "adult",
      { gLinkAdultLeftShoulderNearDL, gLinkAdultRightShoulderNearDL },
      { gLinkAdultLeftArmNearDL, gLinkAdultRightArmNearDL },
      { { gLinkAdultLeftHandClosedNearDL, gLinkAdultLeftHandNearDL },
        { gLinkAdultRightHandClosedNearDL, gLinkAdultRightHandNearDL } } },
    { "child",
      { gLinkChildLeftShoulderNearDL, gLinkChildRightShoulderNearDL },
      { gLinkChildLeftForearmNearDL, gLinkChildRightForearmNearDL },
      { { gLinkChildLeftFistNearDL, gLinkChildLeftHandNearDL },
        { gLinkChildRightHandClosedNearDL, gLinkChildRightHandNearDL } } },
};

// An arm piece: what the save has Link wearing that shows on his arms. ADD A ROW HERE for a new one - nothing
// else in this file names a piece.
enum RsArmStage {
    RS_ARM_TINT,    // an environment colour set before the limbs (the tunic's sleeve)
    RS_ARM_OVERLAY, // display lists drawn over the arm after the limbs, under the hand's matrix
};
constexpr int32_t kSetAdult = 1 << 0;
constexpr int32_t kSetChild = 1 << 1;
constexpr int32_t kPieceLists = 2;

struct RsArmPiece {
    const char* id;
    int32_t sets; // kSetAdult | kSetChild
    RsArmStage stage;
    bool (*worn)();
    bool (*colour)(Color_RGB8* out); // the environment colour; null for none
    const char* dl[2][kGripCount][kPieceLists]; // [side][grip][n], null where there is nothing
};

static int32_t SaveTunic() {
    return TUNIC_EQUIP_TO_PLAYER(CUR_EQUIP_VALUE(EQUIP_TYPE_TUNIC));
}

// Player_DrawImpl's tunic colour (z_player_lib.c), cosmetics editor included, so the sleeve matches Link.
static bool TunicColour(int32_t tunic, Color_RGB8* out) {
    if (tunic < 0 || tunic >= PLAYER_TUNIC_MAX) {
        return false;
    }
    static const char* const kCosmetic[PLAYER_TUNIC_MAX] = { "Link.KokiriTunic", "Link.GoronTunic", "Link.ZoraTunic" };
    *out = sTunicColors[tunic];
    const std::string changed = std::string(CVAR_COSMETIC("")) + kCosmetic[tunic] + ".Changed";
    if (CVarGetInteger(changed.c_str(), 0)) {
        const std::string value = std::string(CVAR_COSMETIC("")) + kCosmetic[tunic] + ".Value";
        *out = CVarGetColor24(value.c_str(), sTunicColors[tunic]);
    }
    return true;
}

static bool WornKokiri() {
    return SaveTunic() == PLAYER_TUNIC_KOKIRI;
}
static bool WornGoron() {
    return SaveTunic() == PLAYER_TUNIC_GORON;
}
static bool WornZora() {
    return SaveTunic() == PLAYER_TUNIC_ZORA;
}
static bool ColourKokiri(Color_RGB8* out) {
    return TunicColour(PLAYER_TUNIC_KOKIRI, out);
}
static bool ColourGoron(Color_RGB8* out) {
    return TunicColour(PLAYER_TUNIC_GORON, out);
}
static bool ColourZora(Color_RGB8* out) {
    return TunicColour(PLAYER_TUNIC_ZORA, out);
}

// Player_DrawImpl again: silver at strength 2, gold at 3, each with its cosmetics override.
static bool GauntletColour(int32_t strength, const char* cosmetic, Color_RGB8* out) {
    *out = sGauntletColors[strength - 2];
    const std::string changed = std::string(CVAR_COSMETIC("")) + cosmetic + ".Changed";
    if (CVarGetInteger(changed.c_str(), 0)) {
        const std::string value = std::string(CVAR_COSMETIC("")) + cosmetic + ".Value";
        *out = CVarGetColor24(value.c_str(), *out);
    }
    return true;
}
static bool WornSilver() {
    return Strength() == PLAYER_STR_SILVER_G;
}
static bool WornGold() {
    return Strength() == PLAYER_STR_GOLD_G;
}
static bool ColourSilver(Color_RGB8* out) {
    return GauntletColour(PLAYER_STR_SILVER_G, "Gloves.SilverGauntlets", out);
}
static bool ColourGold(Color_RGB8* out) {
    return GauntletColour(PLAYER_STR_GOLD_G, "Gloves.GoldenGauntlets", out);
}
static bool WornBracelet() {
    return ForcedStrength() >= 0 ? ForcedStrength() > PLAYER_STR_NONE : Player_GetStrength() > PLAYER_STR_NONE;
}

#define RS_GAUNTLET_LISTS                                                                                  \
    { { { gLinkAdultLeftGauntletPlate1DL, gLinkAdultLeftGauntletPlate3DL },                                \
        { gLinkAdultLeftGauntletPlate1DL, gLinkAdultLeftGauntletPlate2DL } },                              \
      { { gLinkAdultRightGauntletPlate1DL, gLinkAdultRightGauntletPlate3DL },                              \
        { gLinkAdultRightGauntletPlate1DL, gLinkAdultRightGauntletPlate2DL } } }

static const RsArmPiece kArmPieces[] = {
    { "kokiri_tunic", kSetAdult | kSetChild, RS_ARM_TINT, WornKokiri, ColourKokiri, {} },
    { "goron_tunic", kSetAdult | kSetChild, RS_ARM_TINT, WornGoron, ColourGoron, {} },
    { "zora_tunic", kSetAdult | kSetChild, RS_ARM_TINT, WornZora, ColourZora, {} },
    { "silver_gauntlets", kSetAdult, RS_ARM_OVERLAY, WornSilver, ColourSilver, RS_GAUNTLET_LISTS },
    { "golden_gauntlets", kSetAdult, RS_ARM_OVERLAY, WornGold, ColourGold, RS_GAUNTLET_LISTS },
    // The child's bracelet is on his LEFT forearm only (it loads slot 11), so the right hand has none.
    { "goron_bracelet",
      kSetChild,
      RS_ARM_OVERLAY,
      WornBracelet,
      nullptr,
      { { { gLinkChildGoronBraceletDL, nullptr }, { gLinkChildGoronBraceletDL, nullptr } }, {} } },
};
constexpr int32_t kArmPieceCount = (int32_t)(sizeof(kArmPieces) / sizeof(kArmPieces[0]));

static const Gfx kNoCullDL[] = { gsSPClearGeometryMode(G_CULL_BACK | G_CULL_FRONT), gsSPEndDisplayList() };
// THE THUMB'S WEB (#317, owner look 4): the mesh is closed, but between the thumb and the side of the hand it has a
// notch - two silhouette edges meeting at the thumb's base. At down 13 / up 11 the left roll's edge stops 2-3 pixels
// short of the notch's point and the backdrop shows through it (a green speck on `menu backdrop green`, since #299). So
// a small web is drawn across the notch's point: three vertices of its own, loaded beside the glove's batch so it takes
// the glove's material, `apex` the base's vertex, the other two `reach` of the way along the notch's two edges. In THE
// FINGERS' copy, under their pushed-back matrix: behind the roll, the paper and the rest of the hand, so it shows only
// where nothing else drew - the notch's point below the roll's edge. (Under the hand's own matrix it came over the roll
// at the flat ticks.)
// Per set, grip and side, by the vertices' model positions (from `menu hand tris l full`); none = no web.
// `menu hand web on|off`.
struct RsHandWeb {
    int16_t apex[3];   // the notch's point, a vertex of the glove's batch
    int16_t along[3];  // the glove-side edge's far vertex, in the same batch
    int16_t across[3]; // the thumb-side edge's far vertex (any batch: only its position is used)
    float reach;       // how far along the two edges the web goes
};
static const RsHandWeb kAdultOpenLeftWeb = { { 235, 412, -34 }, { 222, 598, 51 }, { 197, 649, -50 }, 0.15f };
static const RsHandWeb* WebFor(int32_t set, int32_t grip, int32_t side) {
    if (CVarGetInteger(CVAR_RS_HAND("Web"), 1) == 0) {
        return nullptr;
    }
    return set == 0 && grip == 1 && side == 0 ? &kAdultOpenLeftWeb : nullptr;
}
static bool Trim() {
    return CVarGetInteger(CVAR_RS_HAND("Trim"), 1) != 0;
}
// --- the skeleton: which limbs own which matrix slot ------------------------------------------------------------

struct RsSkeletonInfo {
    int32_t age = -1;
    int32_t slots = 0;
    int32_t slotOf[PLAYER_LIMB_MAX] = {}; // -1 for a limb with no display list
    Vec3s jointPos[PLAYER_LIMB_MAX] = {};
};
static RsSkeletonInfo sSkel;
static int32_t sSkelLoads = 0;

// SkelAnime_DrawFlexLimbLod's order: the limb, then its child's subtree, then its sibling's. A slot goes to every
// limb whose near list is non-null, whether or not it is drawn - which is what the 0x0D offsets inside the lists
// were authored against.
static void WalkLimbs(void** skeleton, int32_t limbIndex, int32_t* next) {
    LodLimb* limb = (LodLimb*)SEGMENTED_TO_VIRTUAL(skeleton[limbIndex]);
    const int32_t id = limbIndex + 1;
    if (id < PLAYER_LIMB_MAX) {
        sSkel.slotOf[id] = limb->dLists[0] != nullptr ? (*next)++ : -1;
        sSkel.jointPos[id] = limb->jointPos;
    }
    if (limb->child != LIMB_DONE) {
        WalkLimbs(skeleton, limb->child, next);
    }
    if (limb->sibling != LIMB_DONE) {
        WalkLimbs(skeleton, limb->sibling, next);
    }
}

static bool LoadSkeleton(PlayState* play, int32_t set) {
    void** skeleton = nullptr;
    int32_t dListCount = 0;
    int32_t age = -1;
    if (set == (LINK_IS_ADULT ? 0 : 1)) {
        if (!RsPauseLink_Skeleton(play, &skeleton, &dListCount, &age)) {
            return false;
        }
    } else {
        // A forced age that is not the save's (THE VARIANT OVERRIDES): that age's skeleton straight from the archive.
        // Only its limb tree and joint offsets are read, so nothing has to be loaded into a segment.
        const FlexSkeletonHeader* header = (const FlexSkeletonHeader*)ResourceMgr_LoadSkeletonByName(
            (const char*)gPlayerSkelHeaders[set], nullptr);
        if (header == nullptr || header->sh.segment == nullptr) {
            return false;
        }
        skeleton = header->sh.segment;
        dListCount = header->dListCount;
        age = set;
    }
    if (age == sSkel.age && sSkel.slots > 0) {
        return true;
    }
    sSkel = RsSkeletonInfo();
    for (int32_t i = 0; i < PLAYER_LIMB_MAX; i++) {
        sSkel.slotOf[i] = -1;
    }
    int32_t next = 0;
    WalkLimbs(skeleton, 0, &next);
    sSkel.slots = std::max(next, dListCount);
    sSkel.age = age;
    sSkelLoads++;
    return sSkel.slots > 0;
}

// --- each list's vertices, for the drawn extents ----------------------------------------------------------------
//
// The extents are measured over the vertices the drawn lists actually load, each through the matrix it is drawn
// under (a vertex loaded after a 0x0D matrix load takes that slot's), so the cursor box and `menu dump` can be
// checked against the arm as drawn rather than against a number typed beside it. Parsed once per list.

struct RsListVerts {
    std::vector<int8_t> slot; // -1: drawn under the limb's own matrix
    std::vector<Vec3s> pos;
};
static std::unordered_map<const Gfx*, RsListVerts> sListVerts;

// The vertices a G_VTX_OTR_HASH loads. The interpreter caches the resolved pointer into w1 the first time it runs
// the command (gfx_vtx_hash_handler_custom), and tells the two apart the same way: an "offset" above 0xFFFFF is a
// pointer. A trimmed copy (below) is built with pointers in w1 from the start.
static const Vtx* HashVerts(const Gfx* g) {
    const uintptr_t offset = g->words.w1;
    if (offset > 0xFFFFF) {
        return (const Vtx*)offset;
    }
    const Gfx* h = g + 1;
    const uint64_t hash = ((uint64_t)h->words.w0 << 32) + (uint64_t)(uint32_t)h->words.w1;
    const char* base = (const char*)ResourceGetDataByCrc(hash);
    return base != nullptr ? (const Vtx*)(base + offset) : nullptr;
}

// The 128-bit forms (DisplayListFactory.cpp): the command's second word is part of it.
static bool IsWide(uint8_t op) {
    return op == (uint8_t)G_VTX_OTR_HASH || op == (uint8_t)G_SETTIMG_OTR_HASH || op == (uint8_t)G_DL_OTR_HASH ||
           op == (uint8_t)G_MARKER || op == (uint8_t)G_MTX_OTR || op == (uint8_t)G_BRANCH_Z_OTR ||
           op == (uint8_t)G_MOVEMEM_OTR;
}

static const RsListVerts& ListVerts(const Gfx* list) {
    auto it = sListVerts.find(list);
    if (it != sListVerts.end()) {
        return it->second;
    }
    RsListVerts& out = sListVerts[list];
    const Gfx* g = list;
    int8_t slot = -1;
    for (int32_t i = 0; g != nullptr && i < 4096; i++, g++) {
        const uint8_t op = (uint8_t)(g->words.w0 >> 24);
        if (op == (uint8_t)G_ENDDL) {
            break;
        }
        if (op == (uint8_t)G_MTX) {
            const uintptr_t addr = g->words.w1;
            slot = (addr >> 24) == 0x0D ? (int8_t)(((addr & 0xFFFFFF) & ~(uintptr_t)1) / sizeof(Mtx)) : -1;
        } else if (op == (uint8_t)G_VTX_OTR_HASH) {
            const int32_t n = (int32_t)((g->words.w0 >> 12) & 0xFF);
            const Vtx* v = HashVerts(g);
            for (int32_t k = 0; v != nullptr && k < n; k++) {
                out.slot.push_back(slot);
                out.pos.push_back({ v[k].v.ob[0], v[k].v.ob[1], v[k].v.ob[2] });
            }
        }
        if (IsWide(op)) {
            g++;
        }
    }
    return out;
}

// --- sleeve trims: vertices moved in a copy of a list ------------------------------------------------------------
//
// CALL 5 OF THE OWNER'S SESSION, the "rogue tunic triangle". Each upper arm's tunic sleeve has one vertex that
// flares well out from the rest, 15 model units short of the elbow: (702, 10, +-408) adult against +-220..278 for
// its neighbours, (567, 10, +-302) child against +-138..160. On Link that flap sits against his body and is never
// seen; cut out and turned a quarter (rot y -90) it sticks straight out sideways, left on the left arm and right on
// the right - exactly what the owner saw. It is NOT the shoulder's weld to the torso (slot 17): those five vertices
// are at the far, shoulder end of the upper arm, off the bottom of the screen.
//
// The trim pulls that one vertex in to its neighbours' depth, in a COPY of the list with its own vertex arrays: the
// game's own data is shared with Link in the world and is never written. A row is a set, a side, the vertex as the
// list has it and where it goes. `menu hand trim off` draws the lists untouched, for an A/B.
//
// The child's rows fold the point flat instead (#317, owner 2026-12-19: "the little slivers of green tunic that point
// out oddly" at the flat rest and the first ticks of the close). Pulled in to +-160 only, with his arms at their own
// length, the flap stood just proud of the forearm's edge at the elbow and showed as a thin green spike on each side of
// it there. Moved instead onto the middle of the sleeve's rim beside it, (476, 18, +-158), the flap lies flat in the
// rim: at the rest only the sleeve's own edge shows at the bottom, and the turn is unchanged (run record, image 37).
struct RsVertexTrim {
    int32_t set;  // 0 adult, 1 child
    int32_t side; // 0 left, 1 right
    Vec3s from;
    Vec3s to;
};
static const RsVertexTrim kSleeveTrims[] = {
    { 0, 0, { 702, 10, 408 }, { 702, 10, 250 } },
    { 0, 1, { 702, 10, -408 }, { 702, 10, -250 } },
    { 1, 0, { 567, 10, 302 }, { 476, 18, 158 } },
    { 1, 1, { 567, 10, -303 }, { 476, 18, -158 } },
};

struct RsTrimmedList {
    std::vector<Gfx> gfx;
    std::vector<std::unique_ptr<Vtx[]>> verts;
    int32_t moved = 0;
};
static std::unordered_map<const Gfx*, RsTrimmedList> sTrimmed;

// The list to draw for `source` on this set and side: a trimmed copy if a row matches one of its vertices, else the
// source itself. Built once per list; `moved` counts the vertices the rows moved.
static const Gfx* TrimmedList(const Gfx* source, int32_t set, int32_t side, int32_t* moved) {
    *moved = 0;
    if (source == nullptr || !Trim()) {
        return source;
    }
    auto it = sTrimmed.find(source);
    if (it == sTrimmed.end()) {
        RsTrimmedList& out = sTrimmed[source];
        for (const Gfx* g = source; out.gfx.size() < 4096; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            out.gfx.push_back(*g);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            if (op == (uint8_t)G_VTX_OTR_HASH) {
                const int32_t n = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const Vtx* v = HashVerts(g);
                if (v != nullptr) {
                    std::unique_ptr<Vtx[]> copy(new Vtx[n]);
                    std::memcpy(copy.get(), v, n * sizeof(Vtx));
                    for (int32_t k = 0; k < n; k++) {
                        for (const RsVertexTrim& t : kSleeveTrims) {
                            Vtx& c = copy[k];
                            if (t.set == set && t.side == side && c.v.ob[0] == t.from.x && c.v.ob[1] == t.from.y &&
                                c.v.ob[2] == t.from.z) {
                                c.v.ob[0] = t.to.x;
                                c.v.ob[1] = t.to.y;
                                c.v.ob[2] = t.to.z;
                                out.moved++;
                            }
                        }
                    }
                    // A pointer in w1 is what the interpreter's own cache leaves there, so it reads this as one.
                    out.gfx.back().words.w1 = (uintptr_t)copy.get();
                    out.verts.push_back(std::move(copy));
                }
            }
            if (IsWide(op)) {
                g++;
                out.gfx.push_back(*g);
            }
        }
        it = sTrimmed.find(source);
    }
    if (it->second.moved == 0) {
        return source;
    }
    *moved = it->second.moved;
    return it->second.gfx.data();
}

// --- the sleeve's shoulder end: the torso weld pulled onto the arm ------------------------------------------------
//
// #317, owner 2026-12-16, young Link's arm at its own length mid-turn: the tunic sleeve "looks like a weird, incomplete
// model from this angle". The upper arm list is stitched to Link's chest at its shoulder end: some of its triangles
// join the sleeve's open ring (vertices under the upper arm's own matrix) to vertices loaded under the torso's matrix
// (slot 17, `menu hand mesh`). With no chest drawn, those triangles fan out to where his body would be - the flat green
// flap. Capped, the torso's vertices are drawn under the upper arm's own matrix instead and all sit on one point on the
// arm's axis, `depth` model units past the ring's centre toward the shoulder: the same triangles close the sleeve into
// a rounded end. A copy of the list, as the trims are; the game's own data is never written. 100 is a point, 200 a
// blunt sleeve end (the default, owner 2026-12-19), 300-400 a spike. The adult has it since his own arms lost their
// stretch (2026-12-25): the same weld showed as a thin green spike off his sleeve at ticks 12-13. `menu hand sleevecap
// <depth>|off|default`, the drawn age's own.
constexpr float kDefaultSleeveCap = 200.0f;
static const char* SleeveCapKey() {
    return HandSet() == 1 ? CVAR_RS_HAND("C.SleeveCap") : CVAR_RS_HAND("SleeveCapAdult");
}
static float SleeveCapDepth() {
    return CVarGetFloat(SleeveCapKey(), kDefaultSleeveCap);
}
struct RsCappedList {
    std::vector<Gfx> gfx;
    std::vector<std::unique_ptr<Vtx[]>> verts;
    int32_t moved = 0;
};
static std::unordered_map<uint64_t, RsCappedList> sCapped;
static const Gfx* CappedList(const Gfx* source, int32_t ownSlot, float depth, int32_t* moved) {
    *moved = 0;
    if (source == nullptr || depth < 0.0f) {
        return source;
    }
    const uint64_t key =
        ((uint64_t)(uintptr_t)source << 12) ^ (uint64_t)(int32_t)(depth * 4.0f) ^ ((uint64_t)ownSlot << 56);
    auto it = sCapped.find(key);
    if (it == sCapped.end()) {
        RsCappedList& out = sCapped[key];
        auto slotOf = [](uintptr_t addr) {
            return (addr >> 24) == 0x0D ? (int32_t)(((addr & 0xFFFFFF) & ~(uintptr_t)1) / sizeof(Mtx)) : -1;
        };
        // Pass 1: the ring - own-slot vertices of every triangle that also has a foreign-slot vertex.
        int32_t vbSlot[64] = {};
        float vbPos[64][3] = {};
        float sum[3] = {};
        int32_t ringN = 0;
        std::vector<std::array<float, 3>> ring;
        int32_t slot = -1;
        auto addRing = [&](int32_t k) {
            for (const auto& r : ring) {
                if (r[0] == vbPos[k][0] && r[1] == vbPos[k][1] && r[2] == vbPos[k][2]) {
                    return;
                }
            }
            ring.push_back({ vbPos[k][0], vbPos[k][1], vbPos[k][2] });
            for (int32_t c = 0; c < 3; c++) {
                sum[c] += vbPos[k][c];
            }
            ringN++;
        };
        auto tri = [&](uint32_t w) {
            const int32_t a = (int32_t)((w >> 16) & 0xFF) / 2 & 63, b = (int32_t)((w >> 8) & 0xFF) / 2 & 63,
                          c = (int32_t)(w & 0xFF) / 2 & 63;
            const int32_t v[3] = { a, b, c };
            bool foreign = false;
            for (int32_t k : v) {
                foreign = foreign || vbSlot[k] != ownSlot;
            }
            if (foreign) {
                for (int32_t k : v) {
                    if (vbSlot[k] == ownSlot) {
                        addRing(k);
                    }
                }
            }
        };
        for (const Gfx* g = source; g != nullptr; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            if (op == (uint8_t)G_MTX) {
                slot = slotOf(g->words.w1);
            } else if (op == (uint8_t)G_VTX_OTR_HASH) {
                const int32_t nv = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const int32_t v0 = (int32_t)((g->words.w0 >> 1) & 0x7F) - nv;
                const Vtx* v = HashVerts(g);
                for (int32_t k = 0; v != nullptr && k < nv; k++) {
                    vbSlot[(v0 + k) & 63] = slot;
                    for (int32_t c = 0; c < 3; c++) {
                        vbPos[(v0 + k) & 63][c] = v[k].v.ob[c];
                    }
                }
            } else if (op == (uint8_t)G_TRI1) {
                tri((uint32_t)g->words.w0);
            } else if (op == (uint8_t)G_TRI2) {
                tri((uint32_t)g->words.w0);
                tri((uint32_t)g->words.w1);
            }
            if (IsWide(op)) {
                g++;
            }
        }
        // The cap point: the ring's centre, `depth` further toward the shoulder (the arm's -x).
        const float cap[3] = { ringN > 0 ? sum[0] / ringN - depth : 0.0f, ringN > 0 ? sum[1] / ringN : 0.0f,
                               ringN > 0 ? sum[2] / ringN : 0.0f };
        // Pass 2: the copy - every foreign matrix load retargeted to the arm's own, its vertices moved to the point.
        slot = -1;
        for (const Gfx* g = source; out.gfx.size() < 4096; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            out.gfx.push_back(*g);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            if (op == (uint8_t)G_MTX) {
                slot = slotOf(g->words.w1);
                if (ringN > 0 && slot >= 0 && slot != ownSlot) {
                    out.gfx.back().words.w1 = (uintptr_t)0x0D000000 | (uintptr_t)(ownSlot * sizeof(Mtx)) |
                                              (g->words.w1 & 1);
                }
            } else if (op == (uint8_t)G_VTX_OTR_HASH && ringN > 0 && slot >= 0 && slot != ownSlot) {
                const int32_t n = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const Vtx* v = HashVerts(g);
                if (v != nullptr) {
                    std::unique_ptr<Vtx[]> copy(new Vtx[n]);
                    std::memcpy(copy.get(), v, n * sizeof(Vtx));
                    for (int32_t k = 0; k < n; k++) {
                        for (int32_t c = 0; c < 3; c++) {
                            copy[k].v.ob[c] = (s16)std::lround(cap[c]);
                        }
                        copy[k].n.n[0] = -120; // facing the shoulder
                        copy[k].n.n[1] = 0;
                        copy[k].n.n[2] = 0;
                        out.moved++;
                    }
                    out.gfx.back().words.w1 = (uintptr_t)copy.get();
                    out.verts.push_back(std::move(copy));
                }
            }
            if (IsWide(op)) {
                g++;
                out.gfx.push_back(*g);
            }
        }
        it = sCapped.find(key);
    }
    if (it->second.moved == 0) {
        return source;
    }
    *moved = it->second.moved;
    return it->second.gfx.data();
}

// --- the gauntlets' gem: a fixed light ----------------------------------------------------------------------------
//
// #317, owner 2026-12-25: the red gem on the back of each gauntlet flickered through the turn. It is not a layering
// fault: its few facets are lit AND reflection-mapped (G_LIGHTING with G_TEXTURE_GEN), so as the hand swings each one
// ran from near black to full red within a tick or two. Here its facets get a shade that is part of the model instead:
// a copy of the plate's list with lighting and the reflection off from the gem's prim colour on, its vertices coloured
// by their normals against a light that turns with the hand. The metal keeps its moving light. The gem is the list's
// last material, found by its prim colour; the bracer has none and is drawn as it is. The game's own data is never
// written. `menu hand gem fixed|lit` (lit: the game's).
constexpr uint32_t kGemPrim = 0xFE0F0FFF;
constexpr float kGemShadeLow = 0.55f; // a facet the light does not reach; one facing it is 1
static bool GemFixed() {
    return CVarGetInteger(CVAR_RS_HAND("GemFixed"), 1) != 0;
}
struct RsGemList {
    std::vector<Gfx> gfx;
    std::vector<std::unique_ptr<Vtx[]>> verts;
    bool found = false;
};
static std::unordered_map<const Gfx*, RsGemList> sGems;
static const Gfx* GemList(const Gfx* source) {
    if (source == nullptr || !GemFixed()) {
        return source;
    }
    auto it = sGems.find(source);
    if (it == sGems.end()) {
        RsGemList& out = sGems[source];
        // Pass 1: the light, the gem's mean normal (straight out of the back of the hand) leaned toward the fingers.
        float light[3] = {};
        bool gem = false;
        int32_t words = 0;
        for (const Gfx* g = source; words < 4096; g++, words++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            if (op == (uint8_t)G_SETPRIMCOLOR) {
                gem = (uint32_t)g->words.w1 == kGemPrim;
            } else if (gem && op == (uint8_t)G_VTX_OTR_HASH) {
                const int32_t n = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const Vtx* v = HashVerts(g);
                for (int32_t k = 0; v != nullptr && k < n; k++) {
                    for (int32_t c = 0; c < 3; c++) {
                        light[c] += (float)(int8_t)v[k].n.n[c];
                    }
                }
            }
            if (IsWide(op)) {
                g++;
                words++;
            }
        }
        auto normalize = [](float v[3]) {
            const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            for (int32_t c = 0; len > 0.0f && c < 3; c++) {
                v[c] /= len;
            }
        };
        normalize(light);
        light[1] += 0.5f;
        normalize(light);
        // Pass 2: the copy.
        gem = false;
        const uint32_t reflect = G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR;
        for (const Gfx* g = source; out.gfx.size() < 4096; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                if (out.found) {
                    out.gfx.push_back(gsSPSetGeometryMode(reflect)); // as the game's list leaves it
                }
                out.gfx.push_back(*g);
                break;
            }
            out.gfx.push_back(*g);
            if (op == (uint8_t)G_SETPRIMCOLOR && (uint32_t)g->words.w1 == kGemPrim) {
                gem = true;
                out.found = true;
                out.gfx.push_back(gsSPClearGeometryMode(reflect));
                out.gfx.push_back(gsDPSetCombineLERP(PRIMITIVE, 0, SHADE, 0, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1));
            } else if (gem && op == (uint8_t)G_VTX_OTR_HASH) {
                const int32_t n = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const Vtx* v = HashVerts(g);
                if (v != nullptr) {
                    std::unique_ptr<Vtx[]> copy(new Vtx[n]);
                    std::memcpy(copy.get(), v, n * sizeof(Vtx));
                    for (int32_t k = 0; k < n; k++) {
                        float nrm[3] = { (float)(int8_t)v[k].n.n[0], (float)(int8_t)v[k].n.n[1],
                                         (float)(int8_t)v[k].n.n[2] };
                        normalize(nrm);
                        const float dot =
                            std::max(0.0f, nrm[0] * light[0] + nrm[1] * light[1] + nrm[2] * light[2]);
                        const u8 shade = (u8)std::lround(255.0f * (kGemShadeLow + (1.0f - kGemShadeLow) * dot));
                        copy[k].v.cn[0] = copy[k].v.cn[1] = copy[k].v.cn[2] = shade;
                        copy[k].v.cn[3] = 255;
                    }
                    out.gfx.back().words.w1 = (uintptr_t)copy.get();
                    out.verts.push_back(std::move(copy));
                }
            }
            if (IsWide(op)) {
                g++;
                out.gfx.push_back(*g);
            }
        }
        it = sGems.find(source);
    }
    return it->second.found ? it->second.gfx.data() : source;
}

// --- status ------------------------------------------------------------------------------------------------------

static RsLinkHandsStatus sStatus = [] {
    RsLinkHandsStatus s{};
    s.set = "none";
    s.grip = kGripNames[kDefaultGrip];
    s.variant = "none";
    return s;
}();

void RsLinkHands_DrewBoxes(int32_t side, const float extent[4]) {
    sStatus.set = "boxes";
    sStatus.dlists[side] = 0;
    sStatus.verts[side] = 0;
    for (int32_t k = 0; k < 4; k++) {
        sStatus.extent[side][k] = extent[k];
    }
}

// --- drawing -----------------------------------------------------------------------------------------------------

constexpr float kDeg = 3.14159265358979f / 180.0f;
// The hands' ortho: the menu's x and y, deep in z. Link's limbs sit within a few hundred game units of z 0 at any
// pose the knobs reach, and a near plane well in front keeps them at the near end of the depth range too.
constexpr float kHandsNear = -600.0f;
constexpr float kHandsFar = 1400.0f;

void RsLinkHands_PushDepthClear(std::vector<Gfx>& dl, GraphicsContext* gfxCtx) {
    if (!RsLinkHands_Enabled()) {
        return;
    }
    // A partial depth clear: the interpreter skips a FULL-screen fill of the depth image as redundant with its
    // own clear at frame start (Interpreter::GfxDpFillRectangle), so this is two rectangles each one column short
    // of the band, which between them cover all of it. A depth fill only ever resets to far there (it is a
    // scissored depth clear, whatever the fill colour), which is why the scroll's depth is drawn, not filled.
    dl.push_back(gsDPPipeSync());
    dl.push_back(gsDPSetColorImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, SCREEN_WIDTH, gZBuffer));
    dl.push_back(gsDPSetCycleType(G_CYC_FILL));
    dl.push_back(gsDPSetRenderMode(G_RM_NOOP, G_RM_NOOP2));
    dl.push_back(gsDPSetFillColor((GPACK_ZDZ(G_MAXFBZ, 0) << 16) | GPACK_ZDZ(G_MAXFBZ, 0)));
    dl.push_back(gsDPFillRectangle(0, 0, SCREEN_WIDTH - 2, SCREEN_HEIGHT - 1));
    dl.push_back(gsDPFillRectangle(1, 0, SCREEN_WIDTH - 1, SCREEN_HEIGHT - 1));
    dl.push_back(gsDPPipeSync());
    dl.push_back(gsDPSetColorImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, SCREEN_WIDTH, gfxCtx->curFrameBuffer));
}

// TWO DEPTH RANGES under one x and y (owner look 2, RED). The scroll's depth-only quads and the hand's BACK triangles
// are drawn in the far half of the depth range; the forearm, the sleeve, the bracer and the hand's FRONT triangles in
// the near half. Each half keeps its own order, so the arm still sorts against itself - but nothing in the near half
// can ever be hidden by the scroll, and the forearm is no longer cut by the roll it hangs past. Both are this ortho
// with its clip z squeezed into one half ([0, 1] behind, [-1, 0] in front).
static Mtx* HandsOrtho(GraphicsContext* gfxCtx, bool front) {
    MtxF mf;
    guOrthoF(mf.mf, -(f32)(SCREEN_WIDTH / 2), (f32)(SCREEN_WIDTH / 2), -(f32)(SCREEN_HEIGHT / 2),
             (f32)(SCREEN_HEIGHT / 2), kHandsNear, kHandsFar, 1.0f);
    // Row vectors: clip z is the third column; an ortho's w is 1, so the offset goes on the last row.
    for (int32_t i = 0; i < 4; i++) {
        mf.mf[i][2] *= 0.5f;
    }
    mf.mf[3][2] += front ? -0.5f : 0.5f;
    Mtx* m = (Mtx*)Graph_Alloc(gfxCtx, sizeof(Mtx));
    guMtxF2L(mf.mf, m);
    return m;
}

void RsLinkHands_PushProjection(GraphicsContext* gfxCtx, std::vector<Gfx>& dl) {
    dl.push_back(gsSPMatrix(HandsOrtho(gfxCtx, false), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION));
}

// Depth, and no colour. The interpreter draws a surface INVISIBLE (alpha forced to 0, blended) when the second
// cycle's blender is CLR_IN x 0 + CLR_MEM x 1-A (Interpreter's `invisible` and `use_alpha` tests read exactly these
// bits); Z_UPD still writes its depth. The art is cut to its own alpha by the threshold, which runs before the
// alpha is forced to 0, so the hands go behind the paper's torn edge and not behind the empty corners round it.
// POINT sampled (owner look 2, BLUE): bilinear, the threshold kept the faint alpha fringe half a texel past the art's
// edge - about 5 px at a 1808-wide window - and cut the fingertips short of the roll they poke past.
#define RS_RM_HAND_OCCLUDER(clk)     Z_CMP | Z_UPD | IM_RD | CVG_DST_FULL | ZMODE_OPA | FORCE_BL | GBL_c##clk(G_BL_CLR_IN, G_BL_0, G_BL_CLR_MEM, G_BL_1MA)

bool RsLinkHands_PushOccluderState(std::vector<Gfx>& dl, bool textured) {
    if (!RsLinkHands_Enabled() || !Occlude()) {
        return false;
    }
    dl.push_back(gsDPPipeSync());
    if (textured) {
        // THE CUT'S ALPHA (owner look 7, a green sliver between the right roll's outer edge and the hand): the
        // interpreter's alpha threshold is fixed in the shader at 8/256 and ignores the blend colour, so the occluders
        // wrote depth across the art's soft alpha fringe, which the visible draw (bilinear, blended) shows as almost
        // transparent - hiding hand pixels just outside the visible roll and paper. So the combiner subtracts the
        // wanted cut first: alpha = (TEXEL0 - PRIM) * SHADE (vertex alpha 1), and the fixed test then discards
        // everything below CutAlpha. 8 is the old cut (see kDefaultCutAlpha for the sweep). The art's own alpha is
        // all-or-nothing, so what made the sliver was FILTERING: the visible draw is bilinear, which fades the last
        // texel's outer half toward the backdrop, while the point-sampled occluder covered that whole texel. So above
        // the old cut the occluder samples bilinear too, and its cut at half alpha lands on the visible edge's
        // half-alpha contour. (Point sampling was look 2's BLUE fix, when the cut was the fixed 3%: bilinear then kept
        // the faint fringe and cut fingertips short.)
        const int32_t cut = std::clamp(CutAlpha(), 0, 255);
        dl.push_back(gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON));
        dl.push_back(gsDPSetCombineLERP(0, 0, 0, TEXEL0, TEXEL0, PRIMITIVE, SHADE, 0, 0, 0, 0, TEXEL0, TEXEL0,
                                        PRIMITIVE, SHADE, 0));
        dl.push_back(gsDPSetPrimColor(0, 0, 255, 255, 255, (u8)std::max(0, cut - 8)));
    } else {
        dl.push_back(gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_OFF));
        dl.push_back(gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE));
    }
    const bool bilerp = textured && CutAlpha() > 8;
    dl.push_back(gsDPSetOtherMode(G_AD_NOTPATTERN | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT |
                                      (bilerp ? G_TF_BILERP : G_TF_POINT) | G_TT_NONE |
                                      G_TL_TILE | G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                                  (textured ? G_AC_THRESHOLD : G_AC_NONE) | G_ZS_PIXEL | RS_RM_HAND_OCCLUDER(1) |
                                      RS_RM_HAND_OCCLUDER(2)));
    dl.push_back(gsSPLoadGeometryMode(G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH));
    return true;
}

// THE PER-TRIANGLE SPLIT (owner look 2, GREEN). A copy of a hand list, made each frame in frame memory, keeping only
// the triangles of one pass: BACK keeps those whose centre is behind z 0 (screen space, after the paper knob's step
// back), FRONT the rest. So the cut runs along the model's own edges - no depth-aliased staircase across a finger - and
// is picked again from the pose every frame, so no table goes stale when the owner turns a hand. Link's hand lists draw
// with G_TRI2 only (21 in the adult open hand); a TRI2 whose two halves fall on different sides becomes the one TRI1
// that stays.
// MIXED (owner look 5): FRONT only when all three vertices are at or in front of `frontZ`, the rolls' bulge, and BACK
// - the depth-tested pass, cut per pixel against the paper and the round rolls - otherwise; a back triangle that is not
// wholly behind the plane STRADDLES it. Look 2's rule (by the vertices' sum against z 0) without `mixed`.
// Two steps since #317: ClassifyList decides each triangle's pass once a frame and records where it sits in the hand
// bone's own space - what THE REGIONS and THE OVERLAYS read - and SplitList copies out one pass.
struct RsTriClass {
    float c[3];    // the centroid in the hand limb's model space
    int8_t pass;   // kSplitFront, kSplitBack, kSplitFingers or kSplitSkip
    bool straddle; // a back triangle not wholly behind the paper's plane
    float v[3][3]; // its vertices in the hand limb's model space
    float s[3][3]; // ...and on screen: x right, y up, z toward the viewer (game units, before the depth halves)
};

// `forced(index, centroid)` returns the pass a rule gives a triangle, or kSplitFree to leave it to the cut.
template <typename SlotMf, typename Forced>
static void ClassifyList(const Gfx* src, const MtxF* own, const SlotMf& mfForSlot, bool mixed, float frontZ,
                         const Forced& forced, std::vector<RsTriClass>& out) {
    out.clear();
    float z[64] = {};
    float ob[64][3] = {};
    float sc[64][3] = {};
    int8_t slot = -1;
    int32_t triIndex = 0;
    auto classOf = [&](uint32_t w) {
        const int32_t a = (int32_t)((w >> 16) & 0xFF) / 2 & 63, b = (int32_t)((w >> 8) & 0xFF) / 2 & 63,
                      c = (int32_t)(w & 0xFF) / 2 & 63;
        RsTriClass r;
        for (int32_t k = 0; k < 3; k++) {
            r.c[k] = (ob[a][k] + ob[b][k] + ob[c][k]) / 3.0f;
            r.v[0][k] = ob[a][k];
            r.v[1][k] = ob[b][k];
            r.v[2][k] = ob[c][k];
            r.s[0][k] = sc[a][k];
            r.s[1][k] = sc[b][k];
            r.s[2][k] = sc[c][k];
        }
        r.straddle = false;
        const int32_t f = forced(triIndex++, r.c);
        const float za = z[a], zb = z[b], zc = z[c];
        if (f != kSplitFree) {
            r.pass = (int8_t)f;
        } else if (!mixed) {
            r.pass = za + zb + zc < 0.0f ? kSplitBack : kSplitFront;
        } else {
            const bool isBack = !(za >= frontZ && zb >= frontZ && zc >= frontZ);
            r.pass = isBack ? kSplitBack : kSplitFront;
            r.straddle = isBack && std::max(za, std::max(zb, zc)) >= 0.0f;
        }
        out.push_back(r);
    };
    int32_t words = 0;
    for (const Gfx* g = src; words < 4096; g++, words++) {
        const uint8_t op = (uint8_t)(g->words.w0 >> 24);
        if (op == (uint8_t)G_ENDDL) {
            break;
        }
        if (op == (uint8_t)G_MTX) {
            const uintptr_t addr = g->words.w1;
            slot = (addr >> 24) == 0x0D ? (int8_t)(((addr & 0xFFFFFF) & ~(uintptr_t)1) / sizeof(Mtx)) : -1;
        } else if (op == (uint8_t)G_VTX_OTR_HASH) {
            const int32_t nv = (int32_t)((g->words.w0 >> 12) & 0xFF);
            const int32_t v0 = (int32_t)((g->words.w0 >> 1) & 0x7F) - nv;
            const Vtx* v = HashVerts(g);
            const MtxF* mf = mfForSlot(slot, own);
            for (int32_t k = 0; v != nullptr && k < nv; k++) {
                Vec3f p = { (float)v[k].v.ob[0], (float)v[k].v.ob[1], (float)v[k].v.ob[2] };
                Vec3f d;
                SkinMatrix_Vec3fMtxFMultXYZ((MtxF*)mf, &p, &d);
                z[(v0 + k) & 63] = d.z;
                ob[(v0 + k) & 63][0] = p.x;
                ob[(v0 + k) & 63][1] = p.y;
                ob[(v0 + k) & 63][2] = p.z;
                sc[(v0 + k) & 63][0] = d.x;
                sc[(v0 + k) & 63][1] = d.y;
                sc[(v0 + k) & 63][2] = d.z;
            }
        } else if (op == (uint8_t)G_TRI1) {
            classOf((uint32_t)g->words.w0);
        } else if (op == (uint8_t)G_TRI2) {
            classOf((uint32_t)g->words.w0);
            classOf((uint32_t)g->words.w1);
        }
        if (IsWide(op)) {
            g++;
            words++;
        }
    }
}

// The copy of `src` keeping the triangles ClassifyList put in pass `want`: `count` gains them, `straddle` the kept ones
// that straddle. With `toMtx`, a load of matrix slot `fromSlot` in the list becomes `toMtx` - how an overlay that loads
// the hand's matrix itself is drawn under the fingers' pushed-back matrix. With `depthOnly`, every render mode the list
// sets keeps its own flags - the depth compare and write, and a texture edge's alpha cut - but gets the scroll
// occluders' invisible blender (RS_RM_HAND_OCCLUDER): the copy writes depth and no colour, and only where its own
// coloured draw would. (Not gSPFade's depth pass: that drops the alpha cut, so the plate's transparent rim texels wrote
// depth too.) Null when none are kept.
static const Gfx* SplitList(GraphicsContext* gfxCtx, const Gfx* src, int32_t want, const std::vector<RsTriClass>& cls,
                            int32_t* count, int32_t* straddle, int32_t fromSlot = -1, Mtx* toMtx = nullptr,
                            bool depthOnly = false, const RsHandWeb* web = nullptr) {
    size_t words = 0;
    for (const Gfx* g = src; words < 4096; g++) {
        words++;
        const uint8_t op = (uint8_t)(g->words.w0 >> 24);
        if (op == (uint8_t)G_ENDDL) {
            break;
        }
        if (IsWide(op)) {
            g++;
            words++;
        }
    }
    Gfx* out = (Gfx*)Graph_Alloc(gfxCtx, (words + 2) * sizeof(Gfx));
    size_t n = 0;
    int32_t kept = 0;
    bool webDrawn = false;
    // THE THUMB'S WEB, after the vertex load holding both its apex and its glove-side vertex: its own three vertices in
    // slots the hand's loads never reach (they use up to 32 of the interpreter's 64), both windings so one survives the
    // cull.
    auto addWeb = [&](const Gfx* load) {
        const Vtx* v = HashVerts(load);
        const int32_t nv = (int32_t)((load->words.w0 >> 12) & 0xFF);
        int32_t ia = -1;
        int32_t ib = -1;
        for (int32_t k = 0; v != nullptr && k < nv; k++) {
            const short* ob = v[k].v.ob;
            if (ob[0] == web->apex[0] && ob[1] == web->apex[1] && ob[2] == web->apex[2]) {
                ia = k;
            } else if (ob[0] == web->along[0] && ob[1] == web->along[1] && ob[2] == web->along[2]) {
                ib = k;
            }
        }
        if (ia < 0 || ib < 0) {
            return false;
        }
        Vtx* w = (Vtx*)Graph_Alloc(gfxCtx, 3 * sizeof(Vtx));
        for (int32_t k = 0; k < 3; k++) {
            w[k] = v[ia];
        }
        for (int32_t c = 0; c < 3; c++) {
            w[1].v.ob[c] = (short)std::lround(web->apex[c] + web->reach * (web->along[c] - web->apex[c]));
            w[2].v.ob[c] = (short)std::lround(web->apex[c] + web->reach * (web->across[c] - web->apex[c]));
        }
        out[n++] = gsSPVertex(w, 3, 60);
        out[n++] = gsSP2Triangles(60, 61, 62, 0, 60, 62, 61, 0);
        return true;
    };
    size_t triIndex = 0;
    auto keep = [&]() {
        const size_t index = triIndex++;
        if (index >= cls.size() || cls[index].pass != want) {
            return false;
        }
        if (straddle != nullptr && cls[index].straddle) {
            (*straddle)++;
        }
        return true;
    };
    for (const Gfx* g = src; g < src + words; g++) {
        const uint8_t op = (uint8_t)(g->words.w0 >> 24);
        Gfx copy = *g;
        if (depthOnly && op == (uint8_t)G_SETOTHERMODE_L && ((g->words.w0 >> 8) & 0xFF) == 32 - G_MDSFT_RENDERMODE - 29 &&
            (g->words.w0 & 0xFF) == 29 - 1) {
            // gsDPSetRenderMode: the flags below the blender kept, the blender replaced (both cycles).
            copy.words.w1 = (g->words.w1 & 0xFFFF & ~(uintptr_t)FORCE_BL) | FORCE_BL |
                            GBL_c1(G_BL_CLR_IN, G_BL_0, G_BL_CLR_MEM, G_BL_1MA) |
                            GBL_c2(G_BL_CLR_IN, G_BL_0, G_BL_CLR_MEM, G_BL_1MA);
        } else if (op == (uint8_t)G_MTX) {
            const uintptr_t addr = g->words.w1;
            if (toMtx != nullptr && (addr >> 24) == 0x0D &&
                (int32_t)(((addr & 0xFFFFFF) & ~(uintptr_t)1) / sizeof(Mtx)) == fromSlot) {
                copy.words.w1 = (uintptr_t)toMtx;
            }
        } else if (op == (uint8_t)G_TRI1) {
            if (!keep()) {
                copy = gsSPNoOp();
            } else {
                kept++;
            }
        } else if (op == (uint8_t)G_TRI2) {
            const bool keepA = keep();
            const bool keepB = keep();
            if (keepA && !keepB) {
                copy.words.w0 = ((uintptr_t)G_TRI1 << 24) | (g->words.w0 & 0xFFFFFF);
                copy.words.w1 = 0;
            } else if (!keepA && keepB) {
                copy.words.w0 = ((uintptr_t)G_TRI1 << 24) | (g->words.w1 & 0xFFFFFF);
                copy.words.w1 = 0;
            } else if (!keepA && !keepB) {
                copy = gsSPNoOp();
            }
            kept += (keepA ? 1 : 0) + (keepB ? 1 : 0);
        }
        out[n++] = copy;
        if (op == (uint8_t)G_ENDDL) {
            break;
        }
        if (IsWide(op) && g + 1 < src + words) {
            g++;
            out[n++] = *g;
        }
        if (web != nullptr && !webDrawn && op == (uint8_t)G_VTX_OTR_HASH) {
            webDrawn = addWeb(g - 1);
        }
    }
    *count += kept;
    return kept > 0 || webDrawn ? out : nullptr;
}

// THE TRIANGLE MAP (#317): last frame's classes per side and item - the hand first, then each overlay under its
// matrix. `menu hand tris <l|r>` prints them; it is what THE REGIONS were read off.
static std::vector<std::vector<RsTriClass>> sTriMap[2];
static std::vector<std::string> sTriItems[2];

static void ToScreen(const MtxF* mf, const Vec3s& p, float ext[4]) {
    Vec3f src = { (float)p.x, (float)p.y, (float)p.z };
    Vec3f dst;
    SkinMatrix_Vec3fMtxFMultXYZ((MtxF*)mf, &src, &dst);
    const float sx = dst.x + (float)(SCREEN_WIDTH / 2);
    const float sy = (float)(SCREEN_HEIGHT / 2) - dst.y;
    ext[0] = std::min(ext[0], sx);
    ext[1] = std::min(ext[1], sy);
    ext[2] = std::max(ext[2], sx);
    ext[3] = std::max(ext[3], sy);
}

// The grip offset (x right, y down, in the hand's swivelled frame) that puts the grip on roll-frame point `at`
// (x, y up) given the slide and swivel there - the inverse of what RsMenu and the hand's first translate apply.
static void OffsetForRollPoint(const float at[2], const float slide[2], float swivel, float out[2]) {
    const float dx = at[0] - slide[0];
    const float dy = at[1] - slide[1];
    const float c = std::cos(swivel);
    const float s = std::sin(swivel);
    out[0] = dx * c + dy * s;
    out[1] = -(-dx * s + dy * c);
}
static void RollPointForOffset(const float off[2], const float slide[2], float swivel, float out[2]) {
    const float c = std::cos(swivel);
    const float s = std::sin(swivel);
    const float vx = off[0];
    const float vy = -off[1];
    out[0] = slide[0] + vx * c - vy * s;
    out[1] = slide[1] + vx * s + vy * c;
}
// along/in <-> the roll's frame: along is up the roll (+y); in is toward the page, +x on the left roll, -x on the
// right.
static void AnchorPoint(int32_t side, const char* which, const float derived[2], float out[2]) {
    char fa[24];
    char fi[24];
    std::snprintf(fa, sizeof(fa), "Anchor%sAlong", which);
    std::snprintf(fi, sizeof(fi), "Anchor%sIn", which);
    const float sx = side == 0 ? 1.0f : -1.0f;
    const float along = SideFloat(side, fa, derived[1]);
    const float in = SideFloat(side, fi, derived[0] * sx);
    out[0] = in * sx;
    out[1] = along;
}

void RsLinkHands_Draw(PlayState* play, GraphicsContext* gfxCtx, std::vector<Gfx>& dl, int32_t side, float gripX,
                      float gripY, float levelBlend, int32_t keyTick, bool keyUp, const RsLinkHandsRollFrame& frame) {
    const int32_t set = HandSet();
    const RsHandSet& hs = kHandSets[set];
    const int32_t grip = Grip();
    const RsLinkHandPose pose = ReadPose(side);
    const float scale = SetScale(set);
    const float* gripPoint = Variant(set).gripPoint[grip];
    const bool loaded = LoadSkeleton(play, set);

    // The limbs on this side: Link's left on the screen's left.
    const int32_t limbUpper = side == 0 ? PLAYER_LIMB_L_SHOULDER : PLAYER_LIMB_R_SHOULDER;
    const int32_t limbFore = side == 0 ? PLAYER_LIMB_L_FOREARM : PLAYER_LIMB_R_FOREARM;
    const int32_t limbHand = side == 0 ? PLAYER_LIMB_L_HAND : PLAYER_LIMB_R_HAND;
    const Vec3s zero = { 0, 0, 0 };
    const Vec3s& jpHand = loaded ? sSkel.jointPos[limbHand] : zero;
    const Vec3s& jpFore = loaded ? sSkel.jointPos[limbFore] : zero;
    const Vec3s& jpUpper = loaded ? sSkel.jointPos[limbUpper] : zero;
    const int32_t slots = loaded ? sSkel.slots : 1;
    // One more than the skeleton's slots: the last is where a limb with no slot (a skeleton that did not load) has
    // its ToMtx written, so the op is still emitted and the interpolator replays into memory that outlives the call.
    // ...and two more after that: the hand's matrix pushed kFingerBias back, for THE FINGERS, and brought PlateCuff()
    // nearer, for THE PLATE'S CUFF.
    Mtx* mtx = (Mtx*)Graph_Alloc(gfxCtx, (slots + 3) * sizeof(Mtx));
    Mtx* mtxFingers = &mtx[slots + 1];
    Mtx* mtxCuff = &mtx[slots + 2];

    // THE CHAIN, the same ops on every call: grip -> hand -> forearm -> upper arm -> every other slot.
    MtxF mfHand, mfFore, mfUpper, mfRest;
    const int32_t slotHand = loaded ? sSkel.slotOf[limbHand] : -1;
    const int32_t slotFore = loaded ? sSkel.slotOf[limbFore] : -1;
    const int32_t slotUpper = loaded ? sSkel.slotOf[limbUpper] : -1;
    auto toMtx = [&](int32_t slot) {
        Matrix_ToMtx(slot >= 0 && slot < slots ? &mtx[slot] : &mtx[slots], (char*)__FILE__, __LINE__);
    };

    Matrix_Push();
    // The paper knob moves the hand, not the paper: the scroll's depth is z 0 wherever it is drawn, so a hand set
    // back by `paper` puts that much more of itself behind it. Always emitted, 0 or not.
    // The offset and paper for this tick of the level gesture, from the side's key tables.
    float key[4];
    KeyAt(side, keyUp, keyTick, pose, key);
    // ANCHOR MODE: the key table keeps the paper and roll depth; the offset comes from the anchors.
    sStatus.anchored[side] = AnchorMode(side);
    if (sStatus.anchored[side]) {
        float endKey[4];
        float derivedFlat[2];
        float derivedUp[2];
        KeyAt(side, false, 0, pose, endKey);
        RollPointForOffset(endKey, frame.slideFlat, 0.0f, derivedFlat);
        KeyAt(side, false, kKeyTicks - 1, pose, endKey);
        RollPointForOffset(endKey, frame.slideUpright, frame.swivelUpright, derivedUp);
        float flat[2];
        float up[2];
        AnchorPoint(side, "Flat", derivedFlat, flat);
        AnchorPoint(side, "Up", derivedUp, up);
        const float b = std::pow(std::clamp(frame.blend, 0.0f, 1.0f), AnchorCurve(side));
        const float at[2] = { flat[0] + (up[0] - flat[0]) * b, flat[1] + (up[1] - flat[1]) * b };
        OffsetForRollPoint(at, frame.slide, frame.swivel, key);
        const float sx = side == 0 ? 1.0f : -1.0f;
        sStatus.anchor[side][0] = at[1];
        sStatus.anchor[side][1] = at[0] * sx;
    }
    // THE NUDGE, on top of the anchor's offset (anchor mode only).
    float nudge[2] = { 0.0f, 0.0f };
    if (sStatus.anchored[side]) {
        NudgeAt(side, keyUp, keyTick, nudge);
        key[0] += nudge[0];
        key[1] += nudge[1];
    }
    sStatus.nudge[side][0] = nudge[0];
    sStatus.nudge[side][1] = nudge[1];
    // THE OVERLAY'S PAPER: is a hand overlay worn - a worn piece with a list wholly under the hand's matrix slot?
    bool handOverlay = false;
    for (int32_t i = 0; i < kArmPieceCount && loaded && slotHand >= 0 && PartsByRegion(); i++) {
        const RsArmPiece& piece = kArmPieces[i];
        if (piece.stage != RS_ARM_OVERLAY || (piece.sets & (1 << set)) == 0 || !piece.worn()) {
            continue;
        }
        for (int32_t n = 0; n < kPieceLists; n++) {
            const Gfx* list = piece.dl[side][grip][n] != nullptr
                                  ? (const Gfx*)ResourceGetDataByName(piece.dl[side][grip][n])
                                  : nullptr;
            if (list == nullptr) {
                continue;
            }
            const RsListVerts& lv = ListVerts(list);
            bool under = !lv.slot.empty();
            for (int8_t sl : lv.slot) {
                under = under && sl == slotHand;
            }
            handOverlay = handOverlay || under;
        }
    }
    const int32_t downTick = keyUp ? kKeyTicks - 1 - keyTick : keyTick;
    if (handOverlay && downTick >= kOverlayPaperTick) {
        key[2] += OverlayPaper();
    }
    const float paper = key[2];
    auto handChain = [&](float back) {
        Matrix_Translate(gripX - (float)(SCREEN_WIDTH / 2) + key[0], (float)(SCREEN_HEIGHT / 2) - gripY - key[1],
                         -paper - back, MTXMODE_APPLY);
        Matrix_RotateZ((pose.rot[2] + pose.vturn * levelBlend) * kDeg, MTXMODE_APPLY);
        Matrix_RotateY(pose.rot[1] * kDeg, MTXMODE_APPLY);
        Matrix_RotateX(pose.rot[0] * kDeg, MTXMODE_APPLY);
        Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
        Matrix_Translate(-gripPoint[0], -gripPoint[1], -gripPoint[2], MTXMODE_APPLY);
    };
    // THE FINGERS' matrix first: the same chain kFingerBias further back. The side matrix under it turns only about
    // the screen's z, so this is a pure depth shift - the fingers land on the same pixels. Always emitted.
    Matrix_Push();
    handChain(kFingerBias);
    Matrix_ToMtx(mtxFingers, (char*)__FILE__, __LINE__);
    Matrix_Pop();
    // THE PLATE'S CUFF, the same way. Always emitted.
    const float plateCuff = PlateCuff();
    Matrix_Push();
    handChain(-plateCuff);
    Matrix_ToMtx(mtxCuff, (char*)__FILE__, __LINE__);
    Matrix_Pop();
    handChain(0.0f);
    toMtx(slotHand);
    Matrix_Get(&mfHand);
    // THE ARM BEHIND THE HAND: the arm's chain rebuilt from the hand pushed `armBack` further back. Skipped at 0.
    const float armBack = ArmBack();
    if (armBack != 0.0f) {
        Matrix_Pop();
        Matrix_Push();
        handChain(armBack);
    }
    const float foreReach = SideReach(side, "ForeReach", ForeReach(), 0.5f, 4.0f);
    // The forearm, turned at the wrist and stepped back so its wrist point lands on the hand's origin. First the
    // turn's bend: sin(pi * blend) is 0 at both ends of the level turn and 1 at its middle.
    const float turnBend = std::sin(3.14159265f * std::clamp(levelBlend, 0.0f, 1.0f));
    Matrix_RotateX(pose.turnBend * turnBend * kDeg, MTXMODE_APPLY);
    Matrix_RotateZ(pose.wrist[2] * kDeg, MTXMODE_APPLY);
    Matrix_RotateY(pose.wrist[1] * kDeg, MTXMODE_APPLY);
    Matrix_RotateX(pose.wrist[0] * kDeg, MTXMODE_APPLY);
    // The wrist seam's overlap: the forearm slid along its own x (elbow to wrist) into the hand. Always emitted.
    // And its girth: the forearm thickened about its own axis, so the bracer's end covers the hand's open wrist.
    const float girth = Girth();
    Matrix_Translate(Overlap(), 0.0f, 0.0f, MTXMODE_APPLY);
    Matrix_Scale(1.0f, girth, girth, MTXMODE_APPLY);
    if (foreReach != 1.0f) {
        Matrix_Scale(foreReach, 1.0f, 1.0f, MTXMODE_APPLY); // about the wrist (this point)
    }
    Matrix_Translate(-(float)jpHand.x, -(float)jpHand.y, -(float)jpHand.z, MTXMODE_APPLY);
    toMtx(slotFore);
    Matrix_Get(&mfFore);
    // The girth undone for the upper arm and the rest, about the elbow (this point) - and the forearm's reach.
    Matrix_Scale(1.0f, 1.0f / girth, 1.0f / girth, MTXMODE_APPLY);
    if (foreReach != 1.0f) {
        Matrix_Scale(1.0f / foreReach, 1.0f, 1.0f, MTXMODE_APPLY);
    }
    // The upper arm, bent at the elbow (the forearm's origin) and stepped back the same way.
    Matrix_RotateZ(pose.elbow * kDeg, MTXMODE_APPLY);
    // Reach: the upper arm stretched along its own x about the elbow (this point), before stepping back to its origin.
    const float reach = SideReach(side, "Reach", Reach(), 0.1f, 10.0f);
    Matrix_Scale(reach, 1.0f, 1.0f, MTXMODE_APPLY);
    Matrix_Translate(-(float)jpFore.x, -(float)jpFore.y, -(float)jpFore.z, MTXMODE_APPLY);
    toMtx(slotUpper);
    Matrix_Get(&mfUpper);
    // Everything else - the torso the shoulder welds to - one step further back, unrotated.
    Matrix_Translate(-(float)jpUpper.x, -(float)jpUpper.y, -(float)jpUpper.z, MTXMODE_APPLY);
    Matrix_Get(&mfRest);
    for (int32_t s = 0; s < slots; s++) {
        if (!loaded || (s != slotHand && s != slotFore && s != slotUpper)) {
            Matrix_ToMtx(&mtx[s], (char*)__FILE__, __LINE__);
        }
    }
    Matrix_Pop();

    sStatus.set = hs.id;
    sStatus.grip = kGripNames[grip];
    sStatus.upper = Upper();
    sStatus.scale = scale;
    sStatus.pose[side] = pose;
    sStatus.keyTick = keyTick;
    sStatus.keyUp = keyUp;
    for (int32_t i = 0; i < 4; i++) {
        sStatus.key[side][i] = key[i];
    }
    sStatus.slots = loaded ? sSkel.slots : 0;
    sStatus.limbSlot[side][0] = slotUpper;
    sStatus.limbSlot[side][1] = slotFore;
    sStatus.limbSlot[side][2] = slotHand;
    sStatus.loads = sSkelLoads;
    ReadLight(sStatus.light, &sStatus.ambient);
    sStatus.occlude = Occlude();
    sStatus.paper = paper;
    sStatus.reach = reach;
    sStatus.trim = Trim();
    sStatus.trimmed[side] = 0;
    if (!loaded || slotHand < 0 || slotFore < 0 || slotUpper < 0) {
        sStatus.dlists[side] = 0;
        sStatus.verts[side] = 0;
        return;
    }

    // --- the state: Link's own (setup 25 - two-cycle, fog, z, lit, culled - as Player_DrawPauseImpl has it) ---
    Gfx setup[4];
    Gfx* setupEnd = Gfx_SetupDL(setup, SETUPDL_25);
    dl.push_back(gsDPPipeSync());
    for (Gfx* g = setup; g < setupEnd; g++) {
        dl.push_back(*g);
    }
    dl.push_back(gsSPSegment(0x0C, gCullBackDList));
    dl.push_back(gsSPSegment(0x0D, mtx));
    // Fog pushed to the far plane: the lists turn fog on themselves (G_FOG and a FOG_SHADE_A blender), so it has
    // to be made to read zero. NOT the pause portrait's 997-1000 (Gfx_SetFog2): 128000/3 overflows the s16
    // multiplier gsSPFogPosition packs, and under this ortho the wrapped pair fogged every vertex fully to the fog
    // colour - the first build drew both arms solid black. 990-1000 packs as 12800 and -12544, which is at or
    // below zero for every depth the ortho can produce (post-divide z up to +1).
    dl.push_back(gsDPSetFogColor(0, 0, 0, 0));
    dl.push_back(gsSPFogPosition(990, 1000));
    // One directional light, fixed to the screen (light directions are in view space), and an ambient.
    Lights1* lights = (Lights1*)Graph_Alloc(gfxCtx, sizeof(Lights1));
    std::memset(lights, 0, sizeof(Lights1));
    {
        const float* d = sStatus.light;
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const float k = len > 0.0f ? 120.0f / len : 0.0f;
        const u8 amb = (u8)sStatus.ambient;
        for (int32_t c = 0; c < 3; c++) {
            lights->a.l.col[c] = lights->a.l.colc[c] = amb;
            lights->l[0].l.col[c] = lights->l[0].l.colc[c] = 255;
            lights->l[0].l.dir[c] = (s8)(d[c] * k);
        }
    }
    dl.push_back(gsSPNumLights(NUMLIGHTS_1));
    dl.push_back(gsSPLight(&lights->l[0], 1));
    dl.push_back(gsSPLight(&lights->a, 2));

    // Which pieces are worn, in table order, for the variant string and the draw.
    std::string variant;
    bool worn[kArmPieceCount] = {};
    for (int32_t i = 0; i < kArmPieceCount; i++) {
        const RsArmPiece& piece = kArmPieces[i];
        worn[i] = (piece.sets & (1 << set)) != 0 && piece.worn();
        if (worn[i]) {
            variant += (variant.empty() ? "" : "+") + std::string(piece.id);
        }
    }
    sStatus.variant = variant.empty() ? "none" : variant;

    // The draw, as a list of items in two passes (owner look 2). A HAND item is a list under the hand's own matrix
    // - the hand and its gauntlet plate - and is split by triangle; every other item (sleeve, forearm, bracer,
    // bracelet) is drawn whole in front. Items carry their environment colour (the tunic for the sleeve, the metal
    // for a plate) because the two passes draw them in a different order from the table.
    struct Item {
        const char* name;
        int32_t slot;
        const MtxF* own;
        bool trim;
        bool hasColour;
        Color_RGB8 colour;
        bool hand;
    };
    std::vector<Item> items;
    Color_RGB8 tunic{};
    bool hasTunic = false;
    for (int32_t i = 0; i < kArmPieceCount; i++) {
        if (worn[i] && kArmPieces[i].stage == RS_ARM_TINT && kArmPieces[i].colour != nullptr &&
            kArmPieces[i].colour(&tunic)) {
            hasTunic = true;
        }
    }
    if (Upper()) {
        items.push_back({ hs.upper[side], slotUpper, &mfUpper, true, hasTunic, tunic, false });
    }
    items.push_back({ hs.forearm[side], slotFore, &mfFore, false, false, {}, false });
    const size_t handItem = items.size();
    items.push_back({ hs.hand[side][grip], slotHand, &mfHand, false, false, {}, true });
    for (int32_t i = 0; i < kArmPieceCount; i++) {
        const RsArmPiece& piece = kArmPieces[i];
        if (!worn[i] || piece.stage != RS_ARM_OVERLAY) {
            continue;
        }
        Color_RGB8 c{};
        const bool hasColour = piece.colour != nullptr && piece.colour(&c);
        for (int32_t n = 0; n < kPieceLists; n++) {
            if (piece.dl[side][grip][n] != nullptr) {
                items.push_back({ piece.dl[side][grip][n], slotHand, &mfHand, false, hasColour, c, false });
            }
        }
    }

    auto mfForSlot = [&](int8_t slot, const MtxF* own) -> const MtxF* {
        if (slot < 0) {
            return own;
        }
        if (slot == slotHand) {
            return &mfHand;
        }
        if (slot == slotFore) {
            return &mfFore;
        }
        if (slot == slotUpper) {
            return &mfUpper;
        }
        return &mfRest;
    };
    // Resolve each item once: a resource name is a string, which only the OPEN_DISPS gSPDisplayList turns into a
    // by-name load; pushed raw into this heap list, the interpreter would run the path's bytes as commands. A plate
    // is a HAND item when every vertex it loads is under the hand's slot (Plate2 and Plate3; Plate1, the bracer, is
    // under the forearm's).
    std::vector<const Gfx*> resolved(items.size(), nullptr);
    float ext[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
    int32_t lists = 0;
    int32_t verts = 0;
    for (size_t i = 0; i < items.size(); i++) {
        const Gfx* list = (const Gfx*)ResourceGetDataByName(items[i].name);
        if (list == nullptr) {
            continue;
        }
        if (items[i].trim) {
            int32_t moved = 0;
            list = TrimmedList(list, set, side, &moved);
            sStatus.trimmed[side] += moved;
            list = CappedList(list, items[i].slot, SleeveCapDepth(), &moved);
        } else if (i > handItem) {
            list = GemList(list);
        }
        resolved[i] = list;
        const RsListVerts& lv = ListVerts(list);
        bool underHand = !lv.slot.empty();
        for (size_t k = 0; k < lv.pos.size(); k++) {
            ToScreen(mfForSlot(lv.slot[k], items[i].own), lv.pos[k], ext);
            if (lv.slot[k] != slotHand && !(lv.slot[k] < 0 && items[i].own == &mfHand)) {
                underHand = false;
            }
        }
        items[i].hand = items[i].hand || underHand;
        lists++;
        verts += (int32_t)lv.pos.size();
    }

    const bool occlude = Occlude();
    const int32_t cut = Cut();
    const bool byTris = occlude && cut != kCutPixel;
    const bool mixed = cut == kCutMixed;
    const float frontZ = std::max(0.0f, key[3]);
    const bool regions = PartsByRegion();
    const int32_t knuckle = KnuckleClass(side);
    const int32_t skip = SkipTri();
    // Each triangle's PART - 0 none, 1 thumb, 2 fingers, 3 knuckle, 4 the thumb's root - by THE REGIONS or, with
    // `parts tris`, by the
    // per-triangle tables (which only the adult open hand has).
    const RsHandRegion& rg = Variant(set).regions;
    const float palmSign = side == 0 ? -1.0f : 1.0f;
    const uint64_t thumbTable = kThumbTris[set][grip][side];
    const uint64_t fingerTable = kFingerTris[set][grip];
    auto partOf = [&](int32_t index, const float c[3]) -> int32_t {
        if (regions) {
            if (c[0] > rg.thumbX && c[1] > rg.thumbY && c[2] * palmSign > rg.thumbPalm) {
                return c[1] < rg.thumbTipY && c[2] * palmSign < rg.rootPalm ? 4 : 1;
            }
            if (c[1] > rg.fingerY) {
                return c[0] > rg.thumbX ? 3 : 2;
            }
            return c[1] < HeelY(set) ? 5 : 0;
        }
        if (index < 64 && ((thumbTable >> index) & 1)) {
            return 1;
        }
        if (index < 64 && ((fingerTable >> index) & 1)) {
            return 2;
        }
        return fingerTable != 0 && index == kKnuckleTri[side] ? 3 : 0;
    };
    bool overlayWorn = false;
    for (size_t i = 0; i < items.size(); i++) {
        overlayWorn = overlayWorn || (i != handItem && items[i].hand && resolved[i] != nullptr);
    }
    auto handForced = [&](int32_t index, const float c[3]) -> int32_t {
        if (index == skip) {
            return kSplitSkip;
        }
        const int32_t over = TriOverride(set, grip, side, index, downTick);
        if (over != kTriNone) {
            return over;
        }
        switch (partOf(index, c)) {
            case 1:
                return ThumbFront() ? kSplitFront : kSplitFree;
            case 4:
                return ThumbFront() && (!overlayWorn || PlateDepth()) ? kSplitFront : kSplitFree;
            case 5:
                return kSplitFront;
            case 2:
                return FingersBack() ? kSplitFingers : kSplitFree;
            case 3:
                return knuckle == kKnuckleFront ? kSplitFront : knuckle == kKnuckleBack ? kSplitFingers : kSplitFree;
            default:
                return kSplitFree;
        }
    };
    sStatus.thumb[side] = !regions && thumbTable == 0 ? "none" : ThumbFront() ? "front" : "split";
    sStatus.fingers[side] = !regions && fingerTable == 0 ? "none" : FingersBack() ? "back" : "split";
    // Every hand-slot item classified once: the hand, then THE OVERLAYS.
    sTriMap[side].clear();
    sTriItems[side].clear();
    std::vector<int32_t> mapOf(items.size(), -1);
    if (occlude && byTris) {
        mapOf[handItem] = 0;
        sTriItems[side].push_back(items[handItem].name);
        sTriMap[side].emplace_back();
        if (resolved[handItem] != nullptr) {
            ClassifyList(resolved[handItem], items[handItem].own, mfForSlot, mixed, frontZ, handForced,
                         sTriMap[side][0]);
        }
        for (size_t i = 0; i < items.size(); i++) {
            if (i == handItem || resolved[i] == nullptr || !items[i].hand) {
                continue;
            }
            auto overlayForced = [&](int32_t, const float c[3]) -> int32_t {
                if (!regions) {
                    return kSplitFree;
                }
                if (c[1] > rg.fingerY) {
                    return FingersBack() ? kSplitFingers : kSplitFree;
                }
                return kSplitFree;
            };
            mapOf[i] = (int32_t)sTriMap[side].size();
            sTriItems[side].push_back(items[i].name);
            sTriMap[side].emplace_back();
            ClassifyList(resolved[i], items[i].own, mfForSlot, mixed, frontZ, overlayForced, sTriMap[side].back());
        }
    }
    int32_t fingerTris = 0;
    int32_t front = 0;
    int32_t back = 0;
    int32_t straddle = 0;
    const bool twoSided = set == 1 && UpperTwoSided();
    auto emit = [&](size_t i, const Gfx* list, Mtx* m) {
        dl.push_back(gsDPPipeSync());
        if (items[i].hasColour) {
            dl.push_back(gsDPSetEnvColor(items[i].colour.r, items[i].colour.g, items[i].colour.b, 0));
        }
        dl.push_back(gsSPMatrix(m, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
        const bool noCull = twoSided && items[i].slot == slotUpper && items[i].trim;
        if (noCull) {
            dl.push_back(gsSPSegment(0x0C, kNoCullDL));
            dl.push_back(gsSPClearGeometryMode(G_CULL_BACK | G_CULL_FRONT));
        }
        dl.push_back(gsSPDisplayList((Gfx*)list));
        if (noCull) {
            dl.push_back(gsSPSegment(0x0C, gCullBackDList));
            dl.push_back(gsSPSetGeometryMode(G_CULL_BACK));
        }
    };
    // PASS 1, behind (the far half, tested against the scroll): the hand-slot items' back triangles; with `cut pixel`
    // the whole hand, cut by depth per pixel as the first holding build did.
    if (occlude) {
        for (size_t i = 0; i < items.size(); i++) {
            if (resolved[i] == nullptr || !items[i].hand) {
                continue;
            }
            if (!byTris) {
                emit(i, resolved[i], &mtx[items[i].slot]);
                continue;
            }
            const std::vector<RsTriClass>& cls = sTriMap[side][mapOf[i]];
            const Gfx* half = SplitList(gfxCtx, resolved[i], kSplitBack, cls, &back, &straddle);
            if (half != nullptr) {
                emit(i, half, &mtx[items[i].slot]);
            }
            // THE FINGERS, under their pushed-back matrix, in this same depth-tested pass - an overlay's own load of
            // the hand's matrix swapped for it too.
            const Gfx* fingers = SplitList(gfxCtx, resolved[i], kSplitFingers, cls, &fingerTris, nullptr, slotHand,
                                           mtxFingers, false, i == handItem ? WebFor(set, grip, side) : nullptr);
            if (fingers != nullptr) {
                emit(i, fingers, mtxFingers);
            }
        }
    }
    // PASS 2, in front (the near half): the arm whole, and the hand-slot items' front triangles - or the whole hand
    // when the scroll hides nothing.
    dl.push_back(gsSPMatrix(HandsOrtho(gfxCtx, true), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION));
    // THE ARM BEHIND THE HAND: the hand's back triangles as depth only, first, so the pushed-back arm loses to them.
    if (occlude && byTris && ArmBack() != 0.0f && mapOf[handItem] >= 0 && resolved[handItem] != nullptr) {
        int32_t unused = 0;
        const Gfx* back = SplitList(gfxCtx, resolved[handItem], kSplitBack, sTriMap[side][mapOf[handItem]], &unused,
                                    nullptr, -1, nullptr, true);
        if (back != nullptr) {
            emit(handItem, back, &mtx[items[handItem].slot]);
        }
    }
    // THE PLATE'S CUFF: each overlay's wrist triangles, before the arm. The front ones are taken out of the map copy
    // the front pass below draws from.
    std::vector<std::vector<RsTriClass>> frontMap = sTriMap[side];
    if (occlude && byTris && plateCuff > 0.0f) {
        for (size_t k = 0; k < items.size(); k++) {
            if (k == handItem || resolved[k] == nullptr || !items[k].hand || mapOf[k] < 0) {
                continue;
            }
            std::vector<RsTriClass> cuff = sTriMap[side][mapOf[k]];
            for (size_t t = 0; t < cuff.size(); t++) {
                if (cuff[t].c[1] >= kPlateCuffY) {
                    cuff[t].pass = kSplitSkip;
                } else if (cuff[t].pass == kSplitFront) {
                    frontMap[mapOf[k]][t].pass = kSplitSkip;
                }
            }
            int32_t unused = 0;
            const Gfx* cuffFront =
                SplitList(gfxCtx, resolved[k], kSplitFront, cuff, &front, nullptr, slotHand, mtxCuff);
            if (cuffFront != nullptr) {
                emit(k, cuffFront, mtxCuff);
            }
            const Gfx* cuffBack =
                SplitList(gfxCtx, resolved[k], kSplitBack, cuff, &unused, nullptr, slotHand, mtxCuff, true);
            if (cuffBack != nullptr) {
                emit(k, cuffBack, mtxCuff);
            }
        }
    }
    for (size_t i = 0; i < items.size(); i++) {
        if (resolved[i] == nullptr) {
            continue;
        }
        if (!items[i].hand || !occlude) {
            emit(i, resolved[i], &mtx[items[i].slot]);
            continue;
        }
        if (byTris && i == handItem && overlayWorn && PlateDepth()) {
            // THE PLATE'S DEPTH: each overlay's back triangles, depth only, before the hand's front triangles test
            // against them.
            for (size_t k = 0; k < items.size(); k++) {
                if (k == handItem || resolved[k] == nullptr || !items[k].hand || mapOf[k] < 0) {
                    continue;
                }
                int32_t unused = 0;
                const Gfx* plate = SplitList(gfxCtx, resolved[k], kSplitBack, sTriMap[side][mapOf[k]], &unused, nullptr,
                                             -1, nullptr, true);
                if (plate != nullptr) {
                    emit(k, plate, &mtx[items[k].slot]);
                }
            }
        }
        if (byTris) {
            const Gfx* half = SplitList(gfxCtx, resolved[i], kSplitFront, frontMap[mapOf[i]], &front, nullptr);
            if (half != nullptr) {
                emit(i, half, &mtx[items[i].slot]);
            }
        }
    }
    // The far half back, for whatever comes next under this projection: the next side's roll and its depth.
    dl.push_back(gsSPMatrix(HandsOrtho(gfxCtx, false), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION));

    sStatus.tris[side][0] = front;
    sStatus.tris[side][1] = back;
    sStatus.straddle[side] = straddle;
    sStatus.fingerTris[side] = fingerTris;
    sStatus.dlists[side] = lists;
    sStatus.verts[side] = verts;
    for (int32_t k = 0; k < 4; k++) {
        sStatus.extent[side][k] = ext[k];
    }
}

RsLinkHandsStatus RsLinkHands_Status() {
    return sStatus;
}

static const char* const kCutNames[3] = { "tris", "pixel", "mixed" };
static const char* const kKnuckleNames[3] = { "auto", "front", "back" };
static const char* const kTriModeNames[5] = { "default", "front", "back", "fingers", "auto" };

// --- the console: `menu hand ...` -------------------------------------------------------------------------------

static const char* const kStrengthNames[4] = { "none", "bracelet", "silver", "golden" };

std::string RsLinkHands_Describe() {
    const RsLinkHandsStatus& s = sStatus;
    char buf[2048];
    int32_t n = std::snprintf(buf, sizeof(buf),
                              "set=%s drawn=%s grip=%s variant=%s upper=%d scale=%.4f slots=%d loads=%d "
                              "light=%.0f,%.0f,%.0f ambient=%d occlude=%d cut=%s roll=%.1f paper=%.1f reach=%.2f overlap=%.1f girth=%.2f "
                              "trim=%d trimmed=%d,%d tris_front=%d,%d tris_back=%d,%d straddle=%d,%d tris_fingers=%d,%d skip=%d cutalpha=%d scrollfilter=%s rollinset=%.2f "
                              "key_tick=%d key_dir=%s age=%s strength=%s parts=%s platedepth=%d web=%d forereach=%.2f heel=%.0f armback=%.1f "
                              "sleevecap=%.0f gem=%s platecuff=%.1f",
                              UseBoxes() ? "boxes" : kHandSets[HandSet()].id, s.set, kGripNames[Grip()],
                              s.variant.c_str(), Upper() ? 1 : 0,
                              s.scale, s.slots, s.loads, s.light[0], s.light[1], s.light[2], s.ambient,
                              Occlude() ? 1 : 0, kCutNames[Cut()], RollRadius(), Paper(), Reach(), Overlap(), Girth(),
                              Trim() ? 1 : 0, s.trimmed[0], s.trimmed[1], s.tris[0][0], s.tris[1][0], s.tris[0][1],
                              s.tris[1][1], s.straddle[0], s.straddle[1], s.fingerTris[0], s.fingerTris[1], SkipTri(),
                              CutAlpha(),
                              RsLinkHands_ScrollPoint() ? "point" : "bilinear", RsLinkHands_RollInset(), s.keyTick,
                              s.keyUp ? "up" : "down", ForcedAge() < 0 ? "save" : kHandSets[ForcedAge()].id,
                              ForcedStrength() < 0 ? "save" : kStrengthNames[ForcedStrength()],
                              PartsByRegion() ? "region" : "tris", PlateDepth() ? 1 : 0, CVarGetInteger(CVAR_RS_HAND("Web"), 1) != 0 ? 1 : 0,
                              ForeReach(), HeelY(HandSet()), ArmBack(), SleeveCapDepth(), GemFixed() ? "fixed" : "lit", PlateCuff());
    for (int32_t side = 0; side < 2 && n > 0 && n < (int32_t)sizeof(buf); side++) {
        const RsLinkHandPose p = ReadPose(side);
        const char* k = side == 0 ? "l" : "r";
        n += std::snprintf(buf + n, sizeof(buf) - n,
                           " %s_rot=%.1f,%.1f,%.1f %s_offset=%.1f,%.1f %s_wrist=%.1f,%.1f,%.1f %s_elbow=%.1f "
                           "%s_vturn=%.1f %s_turnbend=%.1f %s_key=%.1f,%.1f %s_keypaper=%.1f %s_keyroll=%.1f %s_thumb=%s %s_fingers=%s %s_knuckle=%s %s_mode=%s %s_anchor=%.1f,%.1f %s_nudge=%.1f,%.1f %s_lists=%d %s_verts=%d %s_extent=%.1f,%.1f,%.1f,%.1f %s_slots=%d,%d,%d",
                           k, p.rot[0], p.rot[1], p.rot[2], k, p.offset[0], p.offset[1], k, p.wrist[0], p.wrist[1],
                           p.wrist[2], k, p.elbow, k, p.vturn, k, p.turnBend, k, s.key[side][0], s.key[side][1], k,
                           s.key[side][2], k, s.key[side][3], k, s.thumb[side] ? s.thumb[side] : "none", k,
                           s.fingers[side] ? s.fingers[side] : "none", k, kKnuckleNames[KnuckleClass(side)], k,
                           AnchorMode(side) ? (RsLinkHands_Rigid(side) ? "anchor-rigid" : "anchor") : "keys", k,
                           s.anchor[side][0], s.anchor[side][1], k, s.nudge[side][0], s.nudge[side][1], k,
                           s.dlists[side], k, s.verts[side], k,
                           s.extent[side][0], s.extent[side][1], s.extent[side][2], s.extent[side][3], k,
                           s.limbSlot[side][0], s.limbSlot[side][1], s.limbSlot[side][2]);
    }
    return buf;
}

namespace {

void Addl(std::vector<std::string>& lines, const char* op, int32_t rc, const char* error) {
    char head[96];
    if (error != nullptr) {
        std::snprintf(head, sizeof(head), "op=hand %s result=error error=%s ", op, error);
    } else {
        std::snprintf(head, sizeof(head), "op=hand %s rc=%d ", op, rc);
    }
    lines.push_back(std::string(head) + RsLinkHands_Describe());
}

bool ParseFloat(const std::string& word, float* out) {
    if (word.empty()) {
        return false;
    }
    char* end = nullptr;
    const float v = std::strtof(word.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(v)) {
        return false;
    }
    *out = v;
    return true;
}

// `l`, `r` or `both` -> a side mask.
bool ParseSides(const std::string& word, int32_t* mask) {
    if (word == "l" || word == "left") {
        *mask = 1;
    } else if (word == "r" || word == "right") {
        *mask = 2;
    } else if (word == "both") {
        *mask = 3;
    } else {
        return false;
    }
    return true;
}

// `<sides> <v>...` into fields, e.g. rot both 0 0 10.
int32_t SetSideFields(const std::vector<std::string>& args, const char* op, const char* const* fields, int32_t count,
                      std::vector<std::string>& lines) {
    int32_t mask = 0;
    if (args.size() != (size_t)(2 + count) || !ParseSides(args[1], &mask)) {
        Addl(lines, op, 1, "usage");
        return 1;
    }
    float v[3] = {};
    for (int32_t i = 0; i < count; i++) {
        if (!ParseFloat(args[2 + i], &v[i])) {
            Addl(lines, op, 1, "not_a_number");
            return 1;
        }
    }
    for (int32_t side = 0; side < 2; side++) {
        if (mask & (1 << side)) {
            for (int32_t i = 0; i < count; i++) {
                SetSideFloat(side, fields[i], v[i]);
            }
        }
    }
    Addl(lines, op, 0, nullptr);
    return 0;
}

} // namespace

int32_t RsLinkHands_Console(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    // args[0] is the verb after `menu hand`; empty prints the state.
    if (args.empty()) {
        Addl(lines, "show", 0, nullptr);
        return 0;
    }
    const std::string& verb = args[0];
    if (verb == "set" && args.size() == 2 && (args[1] == "link" || args[1] == "boxes")) {
        CVarSetInteger(CVAR_RS_HAND("Boxes"), args[1] == "boxes" ? 1 : 0);
        Addl(lines, "set", 0, nullptr);
        return 0;
    }
    if (verb == "tris" && (args.size() == 2 || (args.size() == 3 && args[2] == "full")) &&
        (args[1] == "l" || args[1] == "r")) {
        const bool full = args.size() == 3;
        const int32_t side = args[1] == "l" ? 0 : 1;
        static const char* const kPassNames[3] = { "front", "back", "fingers" };
        for (size_t k = 0; k < sTriItems[side].size(); k++) {
            char line[256];
            std::snprintf(line, sizeof(line), "op=hand item side=%s item=%d name=%s", args[1].c_str(), (int32_t)k,
                          sTriItems[side][k].c_str());
            lines.push_back(line);
        }
        for (size_t k = 0; k < sTriMap[side].size(); k++) {
            const std::vector<RsTriClass>& cls = sTriMap[side][k];
            for (size_t t = 0; t < cls.size(); t++) {
                const RsTriClass& r = cls[t];
                char line[512];
                int32_t n = std::snprintf(line, sizeof(line), "op=hand tri side=%s item=%d i=%d c=%.0f,%.0f,%.0f pass=%s",
                                          args[1].c_str(), (int32_t)k, (int32_t)t, r.c[0], r.c[1], r.c[2],
                                          r.pass < 0 ? "skip" : kPassNames[r.pass]);
                if (full) {
                    std::snprintf(line + n, sizeof(line) - n,
                                  " v=%.0f,%.0f,%.0f;%.0f,%.0f,%.0f;%.0f,%.0f,%.0f s=%.2f,%.2f,%.2f;%.2f,%.2f,%.2f;%.2f,%.2f,%.2f",
                                  r.v[0][0], r.v[0][1], r.v[0][2], r.v[1][0], r.v[1][1], r.v[1][2], r.v[2][0], r.v[2][1],
                                  r.v[2][2], r.s[0][0], r.s[0][1], r.s[0][2], r.s[1][0], r.s[1][1], r.s[1][2], r.s[2][0],
                                  r.s[2][1], r.s[2][2]);
                }
                lines.push_back(line);
            }
        }
        Addl(lines, "tris", 0, nullptr);
        return 0;
    }
    if (verb == "overlaypaper" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v)) {
            Addl(lines, "overlaypaper", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("OverlayPaper"), v);
        Addl(lines, "overlaypaper", 0, nullptr);
        return 0;
    }
    if (verb == "platecuff" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 100.0f) {
            Addl(lines, "platecuff", 1, "not_a_depth");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("PlateCuff"), v);
        Addl(lines, "platecuff", 0, nullptr);
        return 0;
    }
    if (verb == "web" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("Web"), args[1] == "on" ? 1 : 0);
        Addl(lines, "web", 0, nullptr);
        return 0;
    }
    if (verb == "platedepth" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("PlateDepth"), args[1] == "on" ? 1 : 0);
        Addl(lines, "platedepth", 0, nullptr);
        return 0;
    }
    if (verb == "gem" && args.size() == 2 && (args[1] == "fixed" || args[1] == "lit")) {
        CVarSetInteger(CVAR_RS_HAND("GemFixed"), args[1] == "fixed" ? 1 : 0);
        Addl(lines, "gem", 0, nullptr);
        return 0;
    }
    if (verb == "parts" && args.size() == 2 && (args[1] == "region" || args[1] == "tris")) {
        CVarSetInteger(CVAR_RS_HAND("Parts"), args[1] == "region" ? 1 : 0);
        Addl(lines, "parts", 0, nullptr);
        return 0;
    }
    if (verb == "age" && args.size() == 2 && (args[1] == "adult" || args[1] == "child" || args[1] == "save")) {
        CVarSetInteger(CVAR_RS_HAND("Age"), args[1] == "adult" ? 0 : args[1] == "child" ? 1 : -1);
        Addl(lines, "age", 0, nullptr);
        return 0;
    }
    if (verb == "strength" && args.size() == 2) {
        int32_t v = -2;
        for (int32_t i = 0; i < 4; i++) {
            if (args[1] == kStrengthNames[i]) {
                v = i;
            }
        }
        if (args[1] == "save") {
            v = -1;
        }
        if (v == -2) {
            Addl(lines, "strength", 1, "usage");
            return 1;
        }
        CVarSetInteger(CVAR_RS_HAND("Strength"), v);
        Addl(lines, "strength", 0, nullptr);
        return 0;
    }
    if (verb == "grip" && args.size() == 2 && (args[1] == "fist" || args[1] == "open")) {
        CVarSetInteger(CVAR_RS_HAND("Grip"), args[1] == "open" ? 1 : 0);
        Addl(lines, "grip", 0, nullptr);
        return 0;
    }
    if (verb == "sleevecap" && args.size() == 2) {
        float v = 0.0f;
        if (args[1] == "off") {
            CVarSetFloat(SleeveCapKey(), -1.0f);
        } else if (args[1] == "default") {
            CVarClear(SleeveCapKey());
        } else if (!ParseFloat(args[1], &v) || v < 0.0f || v > 2000.0f) {
            Addl(lines, "sleevecap", 1, "not_a_depth");
            return 1;
        } else {
            CVarSetFloat(SleeveCapKey(), v);
        }
        Addl(lines, "sleevecap", 0, nullptr);
        return 0;
    }
    if (verb == "upper" && args.size() == 3 && args[1] == "twosided" && (args[2] == "on" || args[2] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("C.UpperTwoSided"), args[2] == "on" ? 1 : 0);
        Addl(lines, "upper", 0, nullptr);
        return 0;
    }
    // mesh <l|r> <upper|fore|hand>: the list's vertices (model space, the matrix slot each loads under) and its
    // triangles in draw order, with a block number that steps at every other command - a material change - so the
    // skin and the tunic can be told apart. The drawn set, the open grip. A diagnostic, for #317's arm touch-ups.
    if (verb == "mesh" && args.size() == 3 && (args[1] == "l" || args[1] == "r")) {
        const int32_t side = args[1] == "l" ? 0 : 1;
        const RsHandSet& hs = kHandSets[HandSet()];
        const char* name = args[2] == "upper" ? hs.upper[side] : args[2] == "fore" ? hs.forearm[side]
                           : args[2] == "hand" ? hs.hand[side][1] : nullptr;
        const Gfx* list = name != nullptr ? (const Gfx*)ResourceGetDataByName(name) : nullptr;
        if (list == nullptr) {
            Addl(lines, "mesh", 1, "no_list");
            return 1;
        }
        char buf[160];
        int32_t vb[64] = {};
        int8_t slot = -1;
        int32_t nverts = 0, ntris = 0, block = 0;
        bool inGeo = false;
        std::snprintf(buf, sizeof(buf), "op=hand mesh list=%s", name);
        lines.push_back(buf);
        auto tri = [&](uint32_t w) {
            const int32_t a = (int32_t)((w >> 16) & 0xFF) / 2 & 63, b = (int32_t)((w >> 8) & 0xFF) / 2 & 63,
                          c = (int32_t)(w & 0xFF) / 2 & 63;
            std::snprintf(buf, sizeof(buf), "t %d %d %d %d blk=%d", ntris++, vb[a], vb[b], vb[c], block);
            lines.push_back(buf);
        };
        for (const Gfx* g = list; ntris < 2000; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            const bool geo = op == (uint8_t)G_VTX_OTR_HASH || op == (uint8_t)G_TRI1 || op == (uint8_t)G_TRI2 ||
                             op == (uint8_t)G_MTX;
            if (!geo && inGeo) {
                block++;
            }
            inGeo = geo;
            if (op == (uint8_t)G_MTX) {
                const uintptr_t addr = g->words.w1;
                slot = (addr >> 24) == 0x0D ? (int8_t)(((addr & 0xFFFFFF) & ~(uintptr_t)1) / sizeof(Mtx)) : -1;
            } else if (op == (uint8_t)G_VTX_OTR_HASH) {
                const int32_t nv = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const int32_t v0 = (int32_t)((g->words.w0 >> 1) & 0x7F) - nv;
                const Vtx* v = HashVerts(g);
                for (int32_t k = 0; v != nullptr && k < nv; k++) {
                    vb[(v0 + k) & 63] = nverts;
                    std::snprintf(buf, sizeof(buf), "v %d slot=%d %d %d %d n=%d,%d,%d", nverts++, slot, v[k].v.ob[0],
                                  v[k].v.ob[1], v[k].v.ob[2], (int8_t)v[k].n.n[0], (int8_t)v[k].n.n[1],
                                  (int8_t)v[k].n.n[2]);
                    lines.push_back(buf);
                }
            } else if (op == (uint8_t)G_TRI1) {
                tri((uint32_t)g->words.w0);
            } else if (op == (uint8_t)G_TRI2) {
                tri((uint32_t)g->words.w0);
                tri((uint32_t)g->words.w1);
            }
            if (IsWide(op)) {
                g++;
            }
        }
        return 0;
    }
    if (verb == "upper" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("Upper"), args[1] == "on" ? 1 : 0);
        Addl(lines, "upper", 0, nullptr);
        return 0;
    }
    if (verb == "occlude" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("Occlude"), args[1] == "on" ? 1 : 0);
        Addl(lines, "occlude", 0, nullptr);
        return 0;
    }
    if (verb == "cut" && args.size() == 2 && (args[1] == "tris" || args[1] == "pixel" || args[1] == "mixed")) {
        CVarSetInteger(CVAR_RS_HAND("Cut"), args[1] == "tris" ? kCutTris : args[1] == "pixel" ? kCutPixel : kCutMixed);
        Addl(lines, "cut", 0, nullptr);
        return 0;
    }
    if (verb == "trim" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("Trim"), args[1] == "on" ? 1 : 0);
        Addl(lines, "trim", 0, nullptr);
        return 0;
    }
    if (verb == "paper" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v)) {
            Addl(lines, "paper", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("Paper"), v);
        Addl(lines, "paper", 0, nullptr);
        return 0;
    }
    if (verb == "scale" && args.size() == 3 && (args[1] == "adult" || args[1] == "child")) {
        float v = 0.0f;
        if (!ParseFloat(args[2], &v) || v <= 0.0f) {
            Addl(lines, "scale", 1, "not_a_scale");
            return 1;
        }
        CVarSetFloat(Variant(args[1] == "adult" ? 0 : 1).scale.key, v);
        Addl(lines, "scale", 0, nullptr);
        return 0;
    }
    if (verb == "rot") {
        static const char* const f[] = { "RotX", "RotY", "RotZ" };
        return SetSideFields(args, "rot", f, 3, lines);
    }
    if (verb == "wrist") {
        static const char* const f[] = { "WristX", "WristY", "WristZ" };
        return SetSideFields(args, "wrist", f, 3, lines);
    }
    if (verb == "offset") {
        static const char* const f[] = { "OffsetX", "OffsetY" };
        return SetSideFields(args, "offset", f, 2, lines);
    }
    if (verb == "elbow") {
        static const char* const f[] = { "Elbow" };
        return SetSideFields(args, "elbow", f, 1, lines);
    }
    if (verb == "turnbend") {
        static const char* const f[] = { "TurnBend" };
        return SetSideFields(args, "turnbend", f, 1, lines);
    }
    // forereach|reach <l|r|both> <k>|default: one of the child's arms at its own length (ONE ARM AT ITS OWN LENGTH).
    if ((verb == "reach" || verb == "forereach") && args.size() == 3) {
        int32_t mask = 0;
        float v = 0.0f;
        const bool clear = args[2] == "default";
        if (!ParseSides(args[1], &mask) || (!clear && (!ParseFloat(args[2], &v) || v < 0.1f || v > 10.0f))) {
            Addl(lines, verb.c_str(), 1, "not_a_reach");
            return 1;
        }
        if (HandSet() != 1) {
            Addl(lines, verb.c_str(), 1, "child_only");
            return 1;
        }
        for (int32_t s = 0; s < 2; s++) {
            if (mask & (1 << s)) {
                char name[96];
                std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[s],
                              verb == "reach" ? "Reach" : "ForeReach");
                if (clear) {
                    CVarClear(name);
                } else {
                    CVarSetFloat(name, v);
                }
            }
        }
        Addl(lines, verb.c_str(), 0, nullptr);
        return 0;
    }
    if (verb == "reach" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.1f) {
            Addl(lines, "reach", 1, "not_a_reach");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).reach.key, v); // the drawn age's own
        Addl(lines, "reach", 0, nullptr);
        return 0;
    }
    // key|nudge <l|r|both> <tick> <dx> <dy> [down|up] / keypaper|keyroll <l|r|both> <tick> <z> [down|up]
    if (verb == "key" || verb == "keypaper" || verb == "keyroll" || verb == "nudge") {
        const bool isPaper = verb == "keypaper" || verb == "keyroll";
        const char one = verb == "keyroll" ? 'R' : 'P';
        const size_t nv = isPaper ? 1 : 2;
        int32_t mask = 0;
        float tick = 0.0f;
        float v[2] = {};
        bool up = false;
        bool ok = (args.size() == 3 + nv || args.size() == 4 + nv) && ParseSides(args[1], &mask) &&
                  ParseFloat(args[2], &tick) && tick >= 0.0f && tick <= (float)(kKeyTicks - 1) &&
                  tick == std::floor(tick);
        for (size_t i = 0; ok && i < nv; i++) {
            ok = ParseFloat(args[3 + i], &v[i]);
        }
        if (ok && args.size() == 4 + nv) {
            ok = args[3 + nv] == "down" || args[3 + nv] == "up";
            up = ok && args[3 + nv] == "up";
        }
        if (!ok) {
            Addl(lines, verb.c_str(), 1, "usage");
            return 1;
        }
        for (int32_t side = 0; side < 2; side++) {
            if (mask & (1 << side)) {
                if (isPaper) {
                    SetKeyCVar(side, up, (int32_t)tick, one, v[0]);
                } else if (verb == "nudge") {
                    SetNudgeCVar(side, up, (int32_t)tick, 'X', v[0]);
                    SetNudgeCVar(side, up, (int32_t)tick, 'Y', v[1]);
                } else {
                    SetKeyCVar(side, up, (int32_t)tick, 'X', v[0]);
                    SetKeyCVar(side, up, (int32_t)tick, 'Y', v[1]);
                }
            }
        }
        Addl(lines, verb.c_str(), 0, nullptr);
        return 0;
    }
    // keys: every entry in force, one line per side and direction, `t<tick>=dx,dy/paper`.
    if (verb == "keys" && args.size() == 1) {
        for (int32_t side = 0; side < 2; side++) {
            const RsLinkHandPose pose = ReadPose(side);
            for (int32_t up = 0; up < 2; up++) {
                std::string line = std::string("op=hand keys side=") + (side == 0 ? "l" : "r") +
                                   " dir=" + (up ? "up" : "down");
                for (int32_t t = 0; t < kKeyTicks; t++) {
                    float k[4];
                    KeyAt(side, up != 0, t, pose, k);
                    char cell[64];
                    std::snprintf(cell, sizeof(cell), " t%d=%g,%g/%g/%g", t, k[0], k[1], k[2], k[3]);
                    line += cell;
                }
                lines.push_back(line);
                // The nudges in force (anchor mode adds them), only the ticks that have one.
                std::string nudges = std::string("op=hand nudges side=") + (side == 0 ? "l" : "r") +
                                     " dir=" + (up ? "up" : "down");
                for (int32_t t = 0; t < kKeyTicks; t++) {
                    float d[2];
                    NudgeAt(side, up != 0, t, d);
                    if (d[0] != 0.0f || d[1] != 0.0f) {
                        char cell[48];
                        std::snprintf(cell, sizeof(cell), " t%d=%g,%g", t, d[0], d[1]);
                        nudges += cell;
                    }
                }
                lines.push_back(nudges);
            }
        }
        return 0;
    }
    if (verb == "fingers" && args.size() == 2 && (args[1] == "back" || args[1] == "split")) {
        CVarSetInteger(CVAR_RS_HAND("Fingers"), args[1] == "back" ? 1 : 0);
        Addl(lines, "fingers", 0, nullptr);
        return 0;
    }
    // mode <l|r|both> anchor|keys
    if (verb == "mode" && args.size() == 3 && (args[2] == "anchor" || args[2] == "keys")) {
        int32_t mask = 0;
        if (!ParseSides(args[1], &mask)) {
            Addl(lines, "mode", 1, "usage");
            return 1;
        }
        for (int32_t side = 0; side < 2; side++) {
            if (mask & (1 << side)) {
                SetSideFloat(side, "Anchor", args[2] == "anchor" ? 1.0f : 0.0f);
            }
        }
        Addl(lines, "mode", 0, nullptr);
        return 0;
    }
    // anchor <l|r|both> flat|upright <along> <in> / curve <k> / rigid on|off / derive
    if (verb == "anchor" && args.size() >= 3) {
        int32_t mask = 0;
        bool ok = ParseSides(args[1], &mask);
        const std::string& what = args[2];
        float v[2] = {};
        if (ok && (what == "flat" || what == "upright")) {
            ok = args.size() == 5 && ParseFloat(args[3], &v[0]) && ParseFloat(args[4], &v[1]);
        } else if (ok && what == "curve") {
            ok = args.size() == 4 && ParseFloat(args[3], &v[0]) && v[0] > 0.0f;
        } else if (ok && what == "rigid") {
            ok = args.size() == 4 && (args[3] == "on" || args[3] == "off");
        } else if (ok && what == "derive") {
            ok = args.size() == 3;
        } else {
            ok = false;
        }
        if (!ok) {
            Addl(lines, "anchor", 1, "usage");
            return 1;
        }
        for (int32_t side = 0; side < 2; side++) {
            if (!(mask & (1 << side))) {
                continue;
            }
            const char* w = what == "flat" ? "Flat" : "Up";
            if (what == "flat" || what == "upright") {
                char fa[24];
                char fi[24];
                std::snprintf(fa, sizeof(fa), "Anchor%sAlong", w);
                std::snprintf(fi, sizeof(fi), "Anchor%sIn", w);
                SetSideFloat(side, fa, v[0]);
                SetSideFloat(side, fi, v[1]);
            } else if (what == "curve") {
                SetSideFloat(side, "AnchorCurve", v[0]);
            } else if (what == "rigid") {
                SetSideFloat(side, "AnchorRigid", args[3] == "on" ? 1.0f : 0.0f);
            } else {
                for (const char* f : { "AnchorFlatAlong", "AnchorFlatIn", "AnchorUpAlong", "AnchorUpIn" }) {
                    char name[96];
                    std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.%s"), kSideKey[side], f);
                    CVarClear(name);
                }
            }
        }
        Addl(lines, "anchor", 0, nullptr);
        return 0;
    }
    // knuckle <l|r|both> auto|front|back
    if (verb == "knuckle" && args.size() == 3 && (args[2] == "auto" || args[2] == "front" || args[2] == "back")) {
        int32_t mask = 0;
        if (!ParseSides(args[1], &mask)) {
            Addl(lines, "knuckle", 1, "usage");
            return 1;
        }
        const float v = args[2] == "front" ? (float)kKnuckleFront : args[2] == "back" ? (float)kKnuckleBack : 0.0f;
        for (int32_t side = 0; side < 2; side++) {
            if (mask & (1 << side)) {
                SetSideFloat(side, "Knuckle", v);
            }
        }
        Addl(lines, "knuckle", 0, nullptr);
        return 0;
    }
    if (verb == "scrollfilter" && args.size() == 2 && (args[1] == "point" || args[1] == "bilinear")) {
        CVarSetInteger(CVAR_RS_HAND("ScrollPoint"), args[1] == "point" ? 1 : 0);
        Addl(lines, "scrollfilter", 0, nullptr);
        return 0;
    }
    if (verb == "rollinset" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 5.0f) {
            Addl(lines, "rollinset", 1, "not_an_inset");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("RollInset"), v);
        Addl(lines, "rollinset", 0, nullptr);
        return 0;
    }
    if (verb == "cutalpha" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 255.0f) {
            Addl(lines, "cutalpha", 1, "not_an_alpha");
            return 1;
        }
        CVarSetInteger(CVAR_RS_HAND("CutAlpha"), (int32_t)v);
        Addl(lines, "cutalpha", 0, nullptr);
        return 0;
    }
    if (verb == "tri" && (args.size() == 4 || args.size() == 6) && (args[1] == "l" || args[1] == "r")) {
        float idx = 0.0f;
        int32_t mode = -1;
        for (int32_t m = 0; m < 5; m++) {
            mode = args[3] == kTriModeNames[m] ? m : mode;
        }
        float from = 0.0f;
        float to = 24.0f;
        if (!ParseFloat(args[2], &idx) || idx < 0.0f || idx > 63.0f || mode < 0 ||
            (args.size() == 6 && (!ParseFloat(args[4], &from) || !ParseFloat(args[5], &to)))) {
            Addl(lines, "tri", 1, "arg");
            return 1;
        }
        if (HandSet() != 1) {
            Addl(lines, "tri", 1, "child_only");
            return 1;
        }
        const char* sk = kSideKey[args[1] == "l" ? 0 : 1];
        char name[96];
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02d"), sk, (int32_t)idx);
        CVarSetInteger(name, mode);
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02dFrom"), sk, (int32_t)idx);
        CVarSetInteger(name, (int32_t)from);
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02dTo"), sk, (int32_t)idx);
        CVarSetInteger(name, (int32_t)to);
        Addl(lines, "tri", 0, nullptr);
        return 0;
    }
    if (verb == "skip" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < -1.0f || v > 63.0f || v != std::floor(v)) {
            Addl(lines, "skip", 1, "not_a_triangle");
            return 1;
        }
        CVarSetInteger(CVAR_RS_HAND("Skip"), (int32_t)v);
        Addl(lines, "skip", 0, nullptr);
        return 0;
    }
    if (verb == "thumb" && args.size() == 2 && (args[1] == "front" || args[1] == "split")) {
        CVarSetInteger(CVAR_RS_HAND("Thumb"), args[1] == "front" ? 1 : 0);
        Addl(lines, "thumb", 0, nullptr);
        return 0;
    }
    if (verb == "roll" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f) {
            Addl(lines, "roll", 1, "not_a_radius");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("Roll"), v);
        Addl(lines, "roll", 0, nullptr);
        return 0;
    }
    if (verb == "girth" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.5f || v > 2.0f) {
            Addl(lines, "girth", 1, "not_a_girth");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).girth.key, v); // the drawn age's own
        Addl(lines, "girth", 0, nullptr);
        return 0;
    }
    if (verb == "heel" && args.size() == 2) {
        float v = -1.0e9f;
        if (args[1] != "off" && !ParseFloat(args[1], &v)) {
            Addl(lines, "heel", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(Variant(1).heel.key, v);
        Addl(lines, "heel", 0, nullptr);
        return 0;
    }
    if (verb == "armback" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 200.0f) {
            Addl(lines, "armback", 1, "not_a_depth");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).armBack.key, v);
        Addl(lines, "armback", 0, nullptr);
        return 0;
    }
    if (verb == "forereach" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.5f || v > 4.0f) {
            Addl(lines, "forereach", 1, "not_a_reach");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).foreReach.key, v);
        Addl(lines, "forereach", 0, nullptr);
        return 0;
    }
    if (verb == "overlap" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v)) {
            Addl(lines, "overlap", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).overlap.key, v); // the drawn age's own
        Addl(lines, "overlap", 0, nullptr);
        return 0;
    }
    if (verb == "vturn") {
        static const char* const f[] = { "VTurn" };
        return SetSideFields(args, "vturn", f, 1, lines);
    }
    if (verb == "light" && (args.size() == 4 || args.size() == 5)) {
        float v[4] = {};
        for (size_t i = 1; i < args.size(); i++) {
            if (!ParseFloat(args[i], &v[i - 1])) {
                Addl(lines, "light", 1, "not_a_number");
                return 1;
            }
        }
        CVarSetFloat(CVAR_RS_HAND("LightX"), v[0]);
        CVarSetFloat(CVAR_RS_HAND("LightY"), v[1]);
        CVarSetFloat(CVAR_RS_HAND("LightZ"), v[2]);
        if (args.size() == 5) {
            CVarSetInteger(CVAR_RS_HAND("Ambient"), std::clamp((int32_t)v[3], 0, 255));
        }
        Addl(lines, "light", 0, nullptr);
        return 0;
    }
    if (verb == "reset" && args.size() == 1) {
        ClearTuning();
        Addl(lines, "reset", 0, nullptr);
        return 0;
    }
    Addl(lines, verb.c_str(), 1, "usage");
    return 1;
}

/*
 * LinkHandsPatches.cpp - the mesh patches for the vanilla lists the scroll's hands draw (sturdy-bassoon#334).
 *
 * LinkHandsPatches.h says what a mesh patch is and how a caller uses one. This file is the rows, then the operations,
 * each written once. ADD A ROW for a new instance of an operation; add an operation only for a new kind of fix. A row
 * says what is wrong with the mesh, where it was seen and how the feature's own layering was ruled out. Run records:
 *   #299 = sturdy-bassoon docs/test-runs/2026-11-07-issue-299-link-hands/README.md
 *   #317 = sturdy-bassoon docs/test-runs/2026-11-11-issue-317-hand-regions/README.md
 *
 * The game's own data is shared with Link in the world, so a patched list is always a copy with its own vertices.
 */

#include "LinkHandsPatches.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>

#include "LinkHandsLists.h"
#include "LinkHandsTuning.h"
#include "soh/ResourceManagerHelpers.h"

extern "C" {
#include "functions.h"
#include "objects/object_link_boy/object_link_boy.h"
#include "objects/object_link_child/object_link_child.h"
}

namespace RsHands {

// --- the rows --------------------------------------------------------------------------------------------------------

enum RsPatchOp {
    RS_PATCH_FILL,        // a small triangle of its own (`fill`), in a batch's material
    RS_PATCH_MOVE,        // the vertex at `from` moved to `to`
    RS_PATCH_CAP_WELD,    // the vertices welded to a limb that is not drawn, gathered `depth` past the open ring
    RS_PATCH_FIXED_SHADE, // the material set at command `primAt`: light and reflection off, a shade per facet instead
};
struct RsMeshPatch {
    const char* mesh; // the vanilla list it fixes
    const char* name; // its switch; the mirrored lists share one
    RsPatchOp op;
    RsMeshFill fill = {};
    Vec3s from = {};
    Vec3s to = {};
    float depth = 0.0f;
    int32_t primAt = -1; // the material's G_SETPRIMCOLOR, by its place in the vanilla list: a cosmetic can recolour it
    float shadeLow = 0.0f; // a facet the light does not reach; one facing it is 1
};

// The sleeve cap's depth, model units: 100 is a point, 200 a blunt sleeve end, 300 and up a spike. #317 Young Link's
// arms at their own length.
constexpr float kSleeveCapDepth = 200.0f;
constexpr int32_t kGemPrimAt = 42; // the command CosmeticsEditor.cpp recolours for "Gauntlets Gem", in all four lists
constexpr float kGemShadeLow = 0.55f;

static const RsMeshPatch kPatches[] = {
    // web: the open hand is a closed mesh, but between the thumb and the side of the hand it has a notch, two
    // silhouette edges meeting at the thumb's base, and what is behind the hand shows through its point. #317 Owner
    // look 4; there with `occlude off`, and in no triangle front or back (tjunc.py, owners.py), so not the layering.
    { .mesh = gLinkAdultLeftHandNearDL,
      .name = "web",
      .op = RS_PATCH_FILL,
      .fill = { { 235, 412, -34 }, { 222, 598, 51 }, { 197, 649, -50 }, 0.15f } },

    // trim: one vertex of the tunic sleeve, at the elbow, flares far out from its neighbours. On Link it lies against
    // his body; with the arm alone it sticks out as a green spike. The adult's is pulled in to its neighbours' depth,
    // the child's folded flat onto the sleeve's rim. #299 Owner session 1 (call 5) and #317 Young Link's arms at their
    // own length: baked. The arm is never cut by the scroll, so there is no layering to rule out.
    { .mesh = gLinkAdultLeftShoulderNearDL,
      .name = "trim",
      .op = RS_PATCH_MOVE,
      .from = { 702, 10, 408 },
      .to = { 702, 10, 250 } },
    { .mesh = gLinkAdultRightShoulderNearDL,
      .name = "trim",
      .op = RS_PATCH_MOVE,
      .from = { 702, 10, -408 },
      .to = { 702, 10, -250 } },
    { .mesh = gLinkChildLeftShoulderNearDL,
      .name = "trim",
      .op = RS_PATCH_MOVE,
      .from = { 567, 10, 302 },
      .to = { 476, 18, 158 } },
    { .mesh = gLinkChildRightShoulderNearDL,
      .name = "trim",
      .op = RS_PATCH_MOVE,
      .from = { 567, 10, -303 },
      .to = { 476, 18, -158 } },

    // sleevecap: the sleeve's shoulder end is stitched to Link's chest (vertices loaded under the torso's slot). With
    // no chest drawn those triangles fan out to where his body would be, a flat green flap. #317 Young Link's arms at
    // their own length (the child) and Adult Link unstretched (the adult); found with `menu hand mesh`, and not a
    // culled face: drawing the arm two-sided changed almost nothing.
    { .mesh = gLinkAdultLeftShoulderNearDL, .name = "sleevecap", .op = RS_PATCH_CAP_WELD, .depth = kSleeveCapDepth },
    { .mesh = gLinkAdultRightShoulderNearDL, .name = "sleevecap", .op = RS_PATCH_CAP_WELD, .depth = kSleeveCapDepth },
    { .mesh = gLinkChildLeftShoulderNearDL, .name = "sleevecap", .op = RS_PATCH_CAP_WELD, .depth = kSleeveCapDepth },
    { .mesh = gLinkChildRightShoulderNearDL, .name = "sleevecap", .op = RS_PATCH_CAP_WELD, .depth = kSleeveCapDepth },

    // gem: the red gem on the back of the gauntlet is lit AND reflection-mapped, and has only a few facets, so each
    // runs from near black to full red within a tick or two as the hand turns. The metal keeps its moving light. #317
    // Adult Link unstretched (the gem's flicker); the owner read it as lighting, and no pass or depth touches it.
    // Plate2 is worn with the open hand, Plate3 with the fist.
    { .mesh = gLinkAdultLeftGauntletPlate2DL,
      .name = "gem",
      .op = RS_PATCH_FIXED_SHADE,
      .primAt = kGemPrimAt,
      .shadeLow = kGemShadeLow },
    { .mesh = gLinkAdultRightGauntletPlate2DL,
      .name = "gem",
      .op = RS_PATCH_FIXED_SHADE,
      .primAt = kGemPrimAt,
      .shadeLow = kGemShadeLow },
    { .mesh = gLinkAdultLeftGauntletPlate3DL,
      .name = "gem",
      .op = RS_PATCH_FIXED_SHADE,
      .primAt = kGemPrimAt,
      .shadeLow = kGemShadeLow },
    { .mesh = gLinkAdultRightGauntletPlate3DL,
      .name = "gem",
      .op = RS_PATCH_FIXED_SHADE,
      .primAt = kGemPrimAt,
      .shadeLow = kGemShadeLow },
};

// --- the switches ----------------------------------------------------------------------------------------------------
// One per patch name: a row whose name is not here is never applied. The CVars are older than the rows, and saved
// settings hold them.

struct RsPatchSwitch {
    const char* name;
    const char* key; // 0 is off; null for the sleeve cap, whose CVar is its depth
};
static const RsPatchSwitch kSwitches[] = {
    { "web", CVAR_RS_HAND("Web") },
    { "trim", CVAR_RS_HAND("Trim") },
    { "gem", CVAR_RS_HAND("GemFixed") },
    { "sleevecap", nullptr },
};

const char* SleeveCapKey() {
    return HandSet() == 1 ? CVAR_RS_HAND("C.SleeveCap") : CVAR_RS_HAND("SleeveCapAdult");
}
float SleeveCapDepth() {
    return CVarGetFloat(SleeveCapKey(), kSleeveCapDepth);
}

bool PatchOn(const char* name) {
    for (const RsPatchSwitch& s : kSwitches) {
        if (std::strcmp(s.name, name) == 0) {
            return s.key != nullptr ? CVarGetInteger(s.key, 1) != 0 : SleeveCapDepth() >= 0.0f;
        }
    }
    return false;
}

bool SetPatch(const char* name, bool on) {
    for (const RsPatchSwitch& s : kSwitches) {
        if (std::strcmp(s.name, name) != 0) {
            continue;
        }
        if (s.key != nullptr) {
            CVarSetInteger(s.key, on ? 1 : 0);
        } else if (on) {
            CVarClear(SleeveCapKey());
        } else {
            CVarSetFloat(SleeveCapKey(), -1.0f);
        }
        return true;
    }
    return false;
}

void ResetPatches() {
    for (const RsPatchSwitch& s : kSwitches) {
        if (s.key != nullptr) {
            CVarClear(s.key);
        }
    }
    CVarClear(CVAR_RS_HAND("SleeveCapAdult"));
    CVarClear(CVAR_RS_HAND("C.SleeveCap"));
}

// --- the operations: a copy of a list with its own vertices ---------------------------------------------------------

struct RsPatchedCopy {
    std::vector<Gfx> gfx;
    std::vector<std::unique_ptr<Vtx[]>> verts;
    int32_t changed = 0; // vertices the operation changed; 0 leaves the source drawn
    std::vector<std::pair<size_t, size_t>> colours; // each prim or env colour command: its place here, in the source
};

// The cosmetics editor recolours a vanilla list by rewriting its colour commands in place, at any time and every frame
// for a rainbow, so a kept copy takes them from its source again on every draw. Written in place: last tick's display
// list still points at the copy.
static void NoteColour(RsPatchedCopy& copy, const Gfx* source, const Gfx* g) {
    const uint8_t op = (uint8_t)(g->words.w0 >> 24);
    if (op == (uint8_t)G_SETPRIMCOLOR || op == (uint8_t)G_SETENVCOLOR) {
        copy.colours.emplace_back(copy.gfx.size() - 1, (size_t)(g - source));
    }
}
static const Gfx* DrawnCopy(RsPatchedCopy& copy, const Gfx* source) {
    if (copy.changed == 0) {
        return source;
    }
    for (const auto& [at, from] : copy.colours) {
        copy.gfx[at] = source[from];
    }
    return copy.gfx.data();
}

// MOVE. Built once per row and list.
static const Gfx* MovedList(const RsMeshPatch& row, const Gfx* source, int32_t* moved) {
    static std::map<std::pair<const RsMeshPatch*, const Gfx*>, RsPatchedCopy> sMoved;
    const auto key = std::make_pair(&row, source);
    auto it = sMoved.find(key);
    if (it == sMoved.end()) {
        RsPatchedCopy& out = sMoved[key];
        for (const Gfx* g = source; out.gfx.size() < 4096; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            out.gfx.push_back(*g);
            NoteColour(out, source, g);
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
                        Vtx& c = copy[k];
                        if (c.v.ob[0] == row.from.x && c.v.ob[1] == row.from.y && c.v.ob[2] == row.from.z) {
                            c.v.ob[0] = row.to.x;
                            c.v.ob[1] = row.to.y;
                            c.v.ob[2] = row.to.z;
                            out.changed++;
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
        it = sMoved.find(key);
    }
    *moved += it->second.changed;
    return DrawnCopy(it->second, source);
}

// CAP A WELD: every load under another slot is retargeted to the list's own, and its vertices all sit on one point on
// the arm's axis, `depth` past the open ring's centre toward the shoulder. The same triangles then close the end.
static const Gfx* CappedList(const Gfx* source, int32_t ownSlot, float depth) {
    static std::unordered_map<uint64_t, RsPatchedCopy> sCapped;
    const uint64_t key =
        ((uint64_t)(uintptr_t)source << 12) ^ (uint64_t)(int32_t)(depth * 4.0f) ^ ((uint64_t)ownSlot << 56);
    auto it = sCapped.find(key);
    if (it == sCapped.end()) {
        RsPatchedCopy& out = sCapped[key];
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
                slot = SlotOf(g->words.w1);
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
            NoteColour(out, source, g);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            if (op == (uint8_t)G_MTX) {
                slot = SlotOf(g->words.w1);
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
                        out.changed++;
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
    return DrawnCopy(it->second, source);
}

// FIXED SHADE: from the row's prim colour command on, lighting and the reflection are off and the vertices are coloured
// by their normals against a light that turns with the model. The material has to be the list's last. A model mod's own
// list is left alone: `primAt` is a place in the vanilla one.
static const Gfx* ShadedList(const RsMeshPatch& row, const Gfx* source) {
    static std::map<std::pair<const RsMeshPatch*, const Gfx*>, RsPatchedCopy> sShaded;
    const auto key = std::make_pair(&row, source);
    auto it = sShaded.find(key);
    if (it == sShaded.end()) {
        RsPatchedCopy& out = sShaded[key];
        const bool custom = ResourceMgr_FileIsCustomByName(row.mesh) != 0;
        auto isRowPrim = [&](const Gfx* g) {
            return !custom && g - source == row.primAt && (uint8_t)(g->words.w0 >> 24) == (uint8_t)G_SETPRIMCOLOR;
        };
        // Pass 1: the light, the material's mean normal leaned toward the fingers.
        float light[3] = {};
        bool in = false;
        int32_t words = 0;
        for (const Gfx* g = source; words < 4096; g++, words++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            if (op == (uint8_t)G_SETPRIMCOLOR) {
                in = isRowPrim(g);
            } else if (in && op == (uint8_t)G_VTX_OTR_HASH) {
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
        bool found = false;
        in = false;
        const uint32_t reflect = G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR;
        for (const Gfx* g = source; out.gfx.size() < 4096; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                if (found) {
                    out.gfx.push_back(gsSPSetGeometryMode(reflect)); // as the game's list leaves it
                }
                out.gfx.push_back(*g);
                break;
            }
            out.gfx.push_back(*g);
            NoteColour(out, source, g);
            if (isRowPrim(g)) {
                in = true;
                found = true;
                out.gfx.push_back(gsSPClearGeometryMode(reflect));
                out.gfx.push_back(gsDPSetCombineLERP(PRIMITIVE, 0, SHADE, 0, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, 1));
            } else if (in && op == (uint8_t)G_VTX_OTR_HASH) {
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
                        const u8 shade = (u8)std::lround(255.0f * (row.shadeLow + (1.0f - row.shadeLow) * dot));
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
        out.changed = found ? 1 : 0;
        it = sShaded.find(key);
    }
    return DrawnCopy(it->second, source);
}

// FILL: its own three vertices in slots the hands' loads never reach (they use up to 32 of the interpreter's 64), both
// windings so one survives the cull.
int32_t EmitFill(GraphicsContext* gfxCtx, const RsMeshFill& fill, const Gfx* load, Gfx* out) {
    const Vtx* v = HashVerts(load);
    const int32_t nv = (int32_t)((load->words.w0 >> 12) & 0xFF);
    int32_t ia = -1;
    int32_t ib = -1;
    for (int32_t k = 0; v != nullptr && k < nv; k++) {
        const short* ob = v[k].v.ob;
        if (ob[0] == fill.apex[0] && ob[1] == fill.apex[1] && ob[2] == fill.apex[2]) {
            ia = k;
        } else if (ob[0] == fill.along[0] && ob[1] == fill.along[1] && ob[2] == fill.along[2]) {
            ib = k;
        }
    }
    if (ia < 0 || ib < 0) {
        return 0;
    }
    Vtx* w = (Vtx*)Graph_Alloc(gfxCtx, 3 * sizeof(Vtx));
    for (int32_t k = 0; k < 3; k++) {
        w[k] = v[ia];
    }
    for (int32_t c = 0; c < 3; c++) {
        w[1].v.ob[c] = (short)std::lround(fill.apex[c] + fill.reach * (fill.along[c] - fill.apex[c]));
        w[2].v.ob[c] = (short)std::lround(fill.apex[c] + fill.reach * (fill.across[c] - fill.apex[c]));
    }
    out[0] = gsSPVertex(w, 3, 60);
    out[1] = gsSP2Triangles(60, 61, 62, 0, 60, 62, 61, 0);
    return kFillWords;
}

const RsMeshFill* FillFor(const char* mesh) {
    for (const RsMeshPatch& row : kPatches) {
        if (row.op == RS_PATCH_FILL && std::strcmp(row.mesh, mesh) == 0 && PatchOn(row.name)) {
            return &row.fill;
        }
    }
    return nullptr;
}

const Gfx* PatchedList(const char* mesh, const Gfx* source, int32_t ownSlot, int32_t* moved) {
    const Gfx* list = source;
    for (const RsMeshPatch& row : kPatches) {
        if (list == nullptr || std::strcmp(row.mesh, mesh) != 0 || !PatchOn(row.name)) {
            continue;
        }
        switch (row.op) {
            case RS_PATCH_FILL:
                break; // the caller's, through FillFor
            case RS_PATCH_MOVE:
                list = MovedList(row, list, moved);
                break;
            case RS_PATCH_CAP_WELD:
                list = CappedList(list, ownSlot, CVarGetFloat(SleeveCapKey(), row.depth)); // the only cap so far
                break;
            case RS_PATCH_FIXED_SHADE:
                list = ShadedList(row, list);
                break;
        }
    }
    return list;
}

} // namespace RsHands

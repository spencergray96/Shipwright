#ifndef SOH_RS_MENU_LINK_HANDS_LISTS_H
#define SOH_RS_MENU_LINK_HANDS_LISTS_H
// The display lists the scroll's hands are cut from (sturdy-bassoon#334), for the LinkHands*.cpp files only: which
// lists they are, how one is read, and how last frame's hand triangles were classed.
#include <stdint.h>
#include <string>
#include <vector>

#include <libultraship/bridge/resourcebridge.h>

#include "LinkHandsTuning.h"

extern "C" {
#include <z64.h>
}

namespace RsHands {

// One age's arms. Index [side] is the SCREEN side, and screen left is Link's left: the POV is his.
struct RsHandSet {
    const char* id;
    const char* upper[2];
    const char* forearm[2];
    const char* hand[2][kGripCount];
};
extern const RsHandSet kHandSets[2]; // adult, child

// The vertices a G_VTX_OTR_HASH loads. The interpreter caches the resolved pointer into w1 the first time it runs
// the command (gfx_vtx_hash_handler_custom), and tells the two apart the same way: an "offset" above 0xFFFFF is a
// pointer. A patched copy (LinkHandsPatches.cpp) is built with pointers in w1 from the start.
inline const Vtx* HashVerts(const Gfx* g) {
    const uintptr_t offset = g->words.w1;
    if (offset > 0xFFFFF) {
        return (const Vtx*)offset;
    }
    const Gfx* h = g + 1;
    const uint64_t hash = ((uint64_t)h->words.w0 << 32) + (uint64_t)(uint32_t)h->words.w1;
    const char* base = (const char*)ResourceGetDataByCrc(hash);
    return base != nullptr ? (const Vtx*)(base + offset) : nullptr;
}

// A vertex load: its vertices, and the vertex buffer slot each lands in. `count` is 0 when they did not resolve.
struct RsVtxLoad {
    const Vtx* verts;
    int32_t count;
    int32_t first;
    int32_t Slot(int32_t k) const {
        return (first + k) & 63;
    }
};
inline RsVtxLoad ReadVtxLoad(const Gfx* g) {
    const int32_t count = (int32_t)((g->words.w0 >> 12) & 0xFF);
    const Vtx* verts = HashVerts(g);
    return { verts, verts != nullptr ? count : 0, (int32_t)((g->words.w0 >> 1) & 0x7F) - count };
}

// The vertex buffer slots of a triangle's corners, from the word that holds it: a G_TRI1's w0, or either of a G_TRI2's.
struct RsTriSlots {
    int32_t a, b, c;
};
inline RsTriSlots ReadTri(uintptr_t w) {
    return { (int32_t)((w >> 16) & 0xFF) / 2 & 63, (int32_t)((w >> 8) & 0xFF) / 2 & 63, (int32_t)(w & 0xFF) / 2 & 63 };
}

// The 128-bit forms (DisplayListFactory.cpp): the command's second word is part of it.
inline bool IsWide(uint8_t op) {
    return op == (uint8_t)G_VTX_OTR_HASH || op == (uint8_t)G_SETTIMG_OTR_HASH || op == (uint8_t)G_DL_OTR_HASH ||
           op == (uint8_t)G_MARKER || op == (uint8_t)G_MTX_OTR || op == (uint8_t)G_BRANCH_Z_OTR ||
           op == (uint8_t)G_MOVEMEM_OTR;
}

// The skeleton slot a G_MTX's address names (segment 0x0D), or -1.
inline int32_t SlotOf(uintptr_t addr) {
    return (addr >> 24) == 0x0D ? (int32_t)(((addr & 0xFFFFFF) & ~(uintptr_t)1) / sizeof(Mtx)) : -1;
}

// One hand triangle as the split classed it.
struct RsTriClass {
    float c[3];    // the centroid in the hand limb's model space
    int8_t pass;   // kSplitFront, kSplitBack, kSplitFingers or kSplitSkip
    bool straddle; // a back triangle not wholly behind the paper's plane
    float v[3][3]; // its vertices in the hand limb's model space
    float s[3][3]; // ...and on screen: x right, y up, z toward the viewer (game units, before the depth halves)
};

// THE TRIANGLE MAP (#317): last frame's classes per side and item - the hand first, then each overlay under its
// matrix - and the items' names. `menu hand tris <l|r>` prints them; it is what THE REGIONS were read off.
const std::vector<std::vector<RsTriClass>>& TriMap(int32_t side);
const std::vector<std::string>& TriItems(int32_t side);

} // namespace RsHands

#endif // SOH_RS_MENU_LINK_HANDS_LISTS_H

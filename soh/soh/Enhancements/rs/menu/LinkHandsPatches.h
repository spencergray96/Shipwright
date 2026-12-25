#ifndef SOH_RS_MENU_LINK_HANDS_PATCHES_H
#define SOH_RS_MENU_LINK_HANDS_PATCHES_H
// MESH PATCHES (sturdy-bassoon#334): fixes to vanilla display lists, applied when they are drawn and never written into
// the assets. The rows are in LinkHandsPatches.cpp, filed by the list they fix; the rules, and what is NOT a mesh
// patch, are in sturdy-bassoon docs/decisions/2026-12-10-vanilla-mesh-patches.md, and the patches in force are listed
// in docs/reference/ASSET_PIPELINE.md, "Mesh patches in force".
//
// A caller that draws a vanilla list asks for its patches by the list's resource name:
//   - PatchedList gives the list to draw in its place;
//   - FillFor gives the triangle to add to it, which the caller emits with EmitFill in whichever pass and under
//     whichever matrix suits its own layering.
#include <stdint.h>

extern "C" {
#include <z64.h>
}

namespace RsHands {

// The list to draw for `source`, the resolved list named `mesh`: a patched copy, or `source` where no patch in force
// changes it. `ownSlot` is the skeleton slot the list is drawn under. `moved` gains the vertices the move rows moved.
const Gfx* PatchedList(const char* mesh, const Gfx* source, int32_t ownSlot, int32_t* moved);

// A FILL: one small triangle across a notch, `apex` at the notch's point and the other two corners `reach` of the way
// along its two edges, given by the model positions of the list's own vertices.
struct RsMeshFill {
    int16_t apex[3];   // the notch's point
    int16_t along[3];  // one edge's far vertex, in the same vertex load as the apex: the fill takes that load's material
    int16_t across[3]; // the other edge's far vertex, in any load: only its position is used
    float reach;
};
const RsMeshFill* FillFor(const char* mesh); // null for none, or switched off
// Writes the fill's commands to `out` if `load` (a G_VTX_OTR_HASH) is the load that holds its apex and `along` vertex.
// Returns the commands written, kFillWords or 0.
constexpr int32_t kFillWords = 2;
int32_t EmitFill(GraphicsContext* gfxCtx, const RsMeshFill& fill, const Gfx* load, Gfx* out);

// The patches' switches, by the name in their rows: `web`, `trim`, `sleevecap`, `gem` (`menu hand patch <name>
// on|off`). SetPatch returns false for a name no row has.
bool PatchOn(const char* name);
bool SetPatch(const char* name, bool on);
// The sleeve cap's depth, the drawn age's own; negative is off (`menu hand sleevecap`).
const char* SleeveCapKey();
float SleeveCapDepth();
// Every patch back on, at its row's values.
void ResetPatches();

} // namespace RsHands

#endif // SOH_RS_MENU_LINK_HANDS_PATCHES_H

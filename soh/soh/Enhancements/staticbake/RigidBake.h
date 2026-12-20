#ifndef SOH_STATIC_BAKE_RIGID_BAKE_H
#define SOH_STATIC_BAKE_RIGID_BAKE_H

// A rigid archive model under an actor's matrix, drawn by the static bake (sturdy-bassoon#338).
//
// The bake replays a registered list under whatever modelview is current at the G_DL that calls it (libultraship's
// fast/StaticMeshCache.h: the record pass makes it object space, the replay takes MP_matrix, the lights and the wind
// from the frame). So an actor whose model is one archive list, or a few rigid lists each under a matrix of its own,
// needs no new bake machinery: only a key the bake can hold.
//
// What it cannot hold is a list that reaches something per-frame through a segment: the recorder refuses any G_DL,
// G_VTX or G_SETTIMG through a segment, since a recording would freeze one frame of it. A boat's list calls its
// fit-out's colours that way (RS_BOAT_LOOK_SEGMENT, one slot a material, or a call to a held picture material:
// RigidBake_Hold). RigidBake_List takes that segment's table
// as well and hands back a copy of the list with every call through the segment pointed at a held copy of the table.
// The copy is keyed by the table's bytes, so the same colours find the same baked copy every tick, and a fit-out
// change is a new copy and one interpreted recording, never a stale picture.
//
// The source list itself is never registered: only the held copy is, so a caller that wants a draw interpreted can
// still call the source. A faded draw needs no such care: the bake interprets any list drawn under an active gSPFade
// (libultraship's StaticBakeIntercept, sturdy-bassoon#338), and records nothing from it.
//
// On by default; `staticbake rigid on|off` switches it for the session (the comparison and the escape hatch, as `rsnpc
// skin off` is for skinned NPCs).
//
// The copies are held for the life of the process and never freed. A tick's display list is replayed for every
// interpolated frame after it, so a copy freed between ticks (on a bake reset, say) would still be called: that was a
// crash in testing. They are small (the list, about 70 Gfx for a sloop, and its 64-Gfx table: about 2 KB) and bounded
// at kMaxVariants colour tables a list. After a bake reset (a bake-group change, `staticbake reset`) the bake has
// dropped their registrations; the next draw registers each again and it records once more.
//
// What the bake still leaves interpreted for boats, and what each would take: sturdy-bassoon
// docs/reference/ENGINE_BUDGETS.md, "Boats through the static bake".

#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

s32 RigidBake_IsOn(void);
void RigidBake_SetOn(s32 on);

// The list to draw for `list` (an archive list of `length` Gfx, its G_ENDDL included), under the matrix the caller has
// set. Switch off, or a table the bake cannot hold: `list` itself, interpreted (the refusal counted under `name`).
// Otherwise a held copy, registered with the bake, with each G_DL through `segment` pointed into a held copy of
// `table` (`tableCount` Gfx; NULL and 0 for a list that calls no segment). `name` and `detail` (NULL, or a literal such
// as ".xlu") are for the report only, joined when a copy is made: nothing is formatted on a draw that finds its copy.
Gfx* RigidBake_List(Gfx* list, u32 length, const char* name, const char* detail, u8 segment, const Gfx* table,
                    u32 tableCount);

// A list a table slot may call (sturdy-bassoon#339): a boat's sail picture material. A table is otherwise refused
// when a slot calls a list, since a list built in the frame's graph memory is gone next tick. Holding one is the
// caller's promise that its address stays that list, unchanged, until RigidBake_Retire: the caller must never free
// it or write into it, as a tick's display list is replayed for frames after it. The table's bytes carry the
// pointer, so a different material is a different held copy, recorded once.
void RigidBake_Hold(const Gfx* callee);
// The held list will not be called again (its picture was reimported). Every held copy whose table calls it is
// retired: dropped from the bake, which frees its GPU buffer and its texture, never matched again, and no longer
// counted against the cap on copies a list. Its memory is kept, as every copy's is.
void RigidBake_Retire(const Gfx* callee);

#ifdef __cplusplus
}

#include <string>
#include <vector>

// `staticbake rigid` (StaticBakeConsole.cpp): the switch line, then one line a held copy and one a refusal.
void RigidBake_Report(std::vector<std::string>& lines);
#endif

#endif

#ifndef SOH_STATIC_BAKE_RIGID_BAKE_H
#define SOH_STATIC_BAKE_RIGID_BAKE_H

// A rigid archive model under an actor's matrix, drawn by the static bake (sturdy-bassoon#338, phase 1 spike).
//
// The bake replays a registered list under whatever modelview is current at the G_DL that calls it (libultraship's
// fast/StaticMeshCache.h: the record pass makes it object space, the replay takes MP_matrix, the lights and the wind
// from the frame). So an actor whose model is one archive list, or a few rigid lists each under a matrix of its own,
// needs no new bake machinery: only a key the bake can hold.
//
// What it cannot hold is a list that reaches something per-frame through a segment: the recorder refuses any G_DL,
// G_VTX or G_SETTIMG through a segment, since a recording would freeze one frame of it. A boat's list calls its
// fit-out's colours that way (RS_BOAT_LOOK_SEGMENT, one slot a material). RigidBake_List takes that segment's table
// as well and hands back a copy of the list with every call through the segment pointed at a held copy of the table.
// The copy is keyed by the table's bytes, so the same colours find the same baked copy every tick, and a fit-out
// change is a new copy and one interpreted recording, never a stale picture.
//
// The source list itself is never registered: a draw of it the bake must not take (a fade, which the replay does not
// model) stays interpreted by calling it instead.
//
// A spike: off by default (`staticbake rigid on|off`, session only), copies held for the session, nothing evicted.

#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

s32 RigidBake_IsOn(void);
void RigidBake_SetOn(s32 on);

// The list to draw for `list` (an archive list of `length` Gfx, its G_ENDDL included), under the matrix the caller has
// set. Switch off, or a table the bake cannot hold: `list` itself, interpreted (the refusal counted under `name`).
// Otherwise a held copy, registered with the bake, with each G_DL through `segment` pointed into a held copy of
// `table` (`tableCount` Gfx; NULL and 0 for a list that calls no segment). `name` is for the report only.
Gfx* RigidBake_List(Gfx* list, u32 length, const char* name, u8 segment, const Gfx* table, u32 tableCount);

// A draw the caller kept interpreted on purpose (`why`, a literal: "faded"), for the report.
void RigidBake_NoteInterpreted(const char* name, const char* why);

#ifdef __cplusplus
}

#include <string>
#include <vector>

// `staticbake rigid` (StaticBakeConsole.cpp): the switch line, then one line a held copy and one a refusal.
void RigidBake_Report(std::vector<std::string>& lines);
#endif

#endif

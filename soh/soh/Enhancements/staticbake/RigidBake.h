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
// RigidBake_Hold). RigidBake_List takes that segment's table as well and hands back a copy of the list with every
// call through the segment pointed at a held copy of the table. The same colours find the same baked copy every tick,
// and a fit-out change is a new copy and one interpreted recording, never a stale picture.
//
// The source list itself is never registered: only the held copy is, so a caller that wants a draw interpreted can
// still call the source. A faded draw needs no such care: the bake interprets any list drawn under an active gSPFade
// (libultraship's StaticBakeIntercept, sturdy-bassoon#338), and records nothing from it.
//
// On by default; `staticbake rigid on|off` switches it for the session (the comparison and the escape hatch, as `rsnpc
// skin off` is for skinned NPCs).
//
// ONE COPY A LIST, THE CURRENT ONE (sturdy-bassoon#339). A table change retires the list's copy: every boat of a kind
// shares one fit-out, so the old look is drawn nowhere any more. So there is no limit on how often a player changes a
// boat's look in a session. A retired copy leaves the bake at once (its GPU buffer and textures) and memory
// kFreeAfterFrames game frames later: a tick's display list is replayed for every interpolated frame after it, so a
// copy freed at once would still be called (that was a crash in testing). Going back to an earlier look records again.
// A list whose table changes faster than a player could (kFastChanges in kFastWindow frames: an animation) is
// interpreted until it holds still, then baked again: `staticbake rigid` lists it as `state=fast`. A list drawn with two
// different tables in one frame would look like that too; no boat does. After a bake reset (a bake-group change,
// `staticbake reset`) the bake has dropped the registrations; the next draw registers each copy again and it records
// once more.
//
// What the bake still leaves interpreted for boats, and what each would take: sturdy-bassoon
// docs/reference/ENGINE_BUDGETS.md, "Boats through the static bake".

#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

s32 RigidBake_IsOn(void);
void RigidBake_SetOn(s32 on);

// Smooth shade (sturdy-bassoon#360): the held copies keep their light's fractions and dither them, and take the sun's
// direction before the N64 light rounds it, so a slowly rocking hull's flat faces do not step in shade. On by default;
// `staticbake shade on|off` switches it for the session. Nothing drawn outside these copies changes.
s32 RigidBake_SmoothShadeOn(void);
void RigidBake_SetSmoothShade(s32 on);

// The list to draw for `list` (an archive list of `length` Gfx, its G_ENDDL included), under the matrix the caller has
// set. Switch off, or a table the bake cannot hold: `list` itself, interpreted (the refusal counted under `name`).
// Otherwise a held copy, registered with the bake, with each G_DL through `segment` pointed into a held copy of
// `table` (`tableCount` Gfx; NULL and 0 for a list that calls no segment). `name` and `detail` (NULL, or a literal such
// as ".xlu") are for the report only, joined when a copy is made: nothing is formatted on a draw that finds its copy.
Gfx* RigidBake_List(Gfx* list, u32 length, const char* name, const char* detail, u8 segment, const Gfx* table,
                    u32 tableCount);

// A list a table slot may call (sturdy-bassoon#339): a boat's sail picture material. A table is otherwise refused
// when a slot calls a list, since a list built in the frame's graph memory is gone next tick. `callee` must come from
// malloc, and the bake owns it from here: the caller never frees it or writes into it.
void RigidBake_Hold(const Gfx* callee);
// The held list will not be called again (the colour under its picture changed, or the picture was replaced). Every
// copy whose table calls it is retired, and the list is freed with them, kFreeAfterFrames game frames from now. Call
// it between frames, never mid-draw.
void RigidBake_Retire(const Gfx* callee);

#ifdef __cplusplus
}

#include <string>
#include <vector>

// `staticbake rigid` (StaticBakeConsole.cpp): the switch line, then one line a list (its copy, or `state=fast`) and one
// a refusal.
void RigidBake_Report(std::vector<std::string>& lines);
#endif

#endif

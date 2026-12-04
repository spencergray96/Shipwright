#ifndef SOH_RS_NPC_MODEL_ACTOR_H
#define SOH_RS_NPC_MODEL_ACTOR_H

// Rs_NpcModel (sturdy-bassoon#314, a discovery spike): one RS NPC still, drawn from its own archive under the
// actor's matrix. Nothing else: no dialogue, no collision, no animation. The quest-giver (Rs_Npc) still draws
// its signpost; whether it should draw this instead is the owner's call, not this spike's.
//
// WHY AN ACTOR AND NOT THE ROOM'S BAKE: a baked prop's vertices are whole OoT units in the room, and an NPC's face
// detail is 1 to 3 RS units deep (3.2 RS units to one OoT unit), so the nose, the mouth and the eyes round flat.
// The kind is built SCALE times over (its manifest row's unitsPerTile, 160 for 40 a tile) and drawn at 1/SCALE, so
// it keeps RS's own detail (docs/test-runs/2026-11-10-issue-314-rs-npc, "The missing face detail").
//
// THE ARCHIVE: `rs-props-rs_npc_<id>.o2r` in mods/, generate_props.py's output for the one-placement list
// soh/soh/custom/rs_npcs/rs_npc_<id>_props.json (the kind at the origin, turn 0), as a boat's is. Its list is
// objects/rs_props/rs_npc_<id>/props, loaded once by exact path through RsBoat_ModelList. No archive: nothing is
// drawn and the engine log says why.
//
// THE ID: none in z64actor_enum.h. ActorDB gives it one at registration (RsActors.cpp), and a scene that places it
// looks it up by name, ActorDB_RetrieveId("Rs_NpcModel"), when it fills its setup actor rows.
//
// The ActorEntry row: params the RS NPC id (3106 the Man); rot.y its yaw (0x8000 faces -z). The row's position
// is where its feet stand.
//
// THE LIGHTS: ACTOR_FLAG_IGNORE_POINTLIGHTS, Rs_AnimProp's, so it is lit as the room's baked copy beside it is.
//
// THE IDLE (#314 slice 3): when the list's kind is a flipbook (its row's stand sequence, every frame), the
// generator wrote its pose lists and `<list>.anim` as it does for a boat's facility. The actor draws the list (what
// is the same in every pose) and then copy 0's pose, in the list's own space under the actor's matrix, picked by
// RsAnimProp_PoseAt on the bake's clock: a boat facility's way (RsBoat.c, RsBoat_FacilityPose), so `animprop pose`
// forces it too. The pose is picked once a 20 Hz tick, in Draw, not per rendered frame.

#include "z64actor.h"

// The kind's scale over the room's: rs-props.json's unitsPerTile for an npc row (160) over 40.
#define RS_NPC_MODEL_SCALE 4.0f

typedef struct RsNpcModel {
    /* 0x0000 */ Actor actor;
    /* */ char list[64]; // the archive list's path
    /* */ s16 pose;      // the idle pose last drawn, -1 none (a still kind, or nothing drawn yet)
} RsNpcModel;

#endif // SOH_RS_NPC_MODEL_ACTOR_H

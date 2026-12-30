#ifndef SOH_RS_NPC_MODEL_ACTOR_H
#define SOH_RS_NPC_MODEL_ACTOR_H

// Rs_NpcModel (sturdy-bassoon#314): one RS NPC, drawn and animated from its own archive under the actor's matrix
// (sturdy-bassoon docs/reference/RS_NPCS.md). It has no dialogue and no collision: a quest-giver (Rs_Npc) whose
// definition names an rsModel spawns one as its child and keeps the talk, the collider and the shadow (RsNpc.c).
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
//
// THE WALK (#314 slice 3): a row whose rot.x is N (1..) patrols: it walks N tiles along its yaw, stands, turns
// round, walks back, stands, and so on. Walking it draws a second archive, `rs_npc_<id>_walk` (the kind's walk
// sequence as a flipbook, a row of its own: rs-props.json's npc-<name>-<id>-walk), and standing the idle. Each
// sequence plays from its own start, counted from the switch, as the client restarts an NPC's movement sequence.
// It moves at RS's walking speed, one tile an RS game tick (600 ms), and turns while it walks, as RS's NPCs do.
// The pose is still picked once a tick: the bake clock's flip heads (RsAnimProp.h, WHERE THE POSE IS PICKED) run
// from the scene's start, not from a switch. A walk frame is 120 ms, so a tick pick holds it 100 or 150 ms.
//
// THE LIMBS (#314 slice 3, the limb route; sturdy-bassoon docs/notes/2026-12-04-rs-npc-limb-route.md): a row whose
// rot.z is 1 draws `rs_npc_<id>_limbs` instead, one rest mesh for every sequence, each vertex loaded under its RS
// label's matrix from segment 0x0D (one Mtx a slot, 0x40 apart). The archive carries a table of those matrices a
// sequence, `<list>.stand.limbs` and `<list>.walk.limbs` (limb_pack.py's format, read by RsBoat_Limbs). Draw blends
// the two RS frames either side of now, so the motion is continuous at 20 Hz, and frame interpolation lerps the
// matrices between ticks above it. `animprop pose <k>` forces frame k, unblended, as it forces a flipbook's pose.
// rot.z 2 is the same without the blend (the owner's comparison, 2026-12-05): each RS frame held for its length, as
// the client shows it, so the only smoothing is frame interpolation's lerp across the tick where the frame changes.
//
// WHETHER IT BLENDS (sturdy-bassoon#321): the NPC's own choice, written in its limb list (`"blend": false` sets the
// table's LIMB_FLAG_STEPS; absent, it blends), or RS's steps for a rot.z 2 copy. The console's `rsnpc blend on|off`
// overrides every NPC's, and `default` hands each its own back; it is not saved and not in any menu, by the owner's
// decision: a player-facing switch would blur which NPCs were left out of the default on purpose.

//
// THE OTHER SEQUENCES (#314, after #321): an NPC plays more than stand and walk - an attack, a defend, a death, and
// for a monster whatever else its skeleton carries. Each is a NAME, the same on both routes: on limbs a table in the
// limb archive (`<list>.<name>.limbs`, the limb list's `sequences` key), on the flipbook an archive of its own
// (`rs_npc_<id>_<name>`; the stand's is `rs_npc_<id>`). The names, in RsNpcModel.c's kSeqNames: stand and walk loop;
// death plays once and holds its last frame; every other plays once and goes back to stand (or walk, walking).
// `rsnpc play <idx|all> <name>` starts one.
//
// THE SHOWCASE: a placement whose rot.z carries RS_NPC_MODEL_SHOWCASE (on top of its route) plays every sequence it
// has in turn - stand, attack, stand, defend, stand, death, ... - one RS_NPC_MODEL_SHOWCASE_SLOT a step on the bake's
// clock from the scene's start. The clock is shared, so the flipbook, blending and stepped copies of one NPC switch
// together, for the owner's side-by-side look.
//
// THE LOOP (the owner's ask, 2026-12-07, a second Duke Sucellus on one attack): rot.z's top four bits, when not 0,
// name a sequence by its index in kSeqNames (1 walk, 2 attack, 3 defend, 4 death, 5 emerge, 6-9 extra1-4) that the
// copy plays from its first tick and starts over each time it ends, in place of the stand: RS_NPC_MODEL_LOOP(i).
// A death loops too, rather than holding. A copy without that sequence stands as usual.
//
// THE CROSS-FADE (the owner's ask, 2026-12-05): on a blending limb copy a switch of sequence does not jump - the old
// sequence's matrices, still running on their own clock, are blended into the new one's over gRsNpcCrossFade
// seconds (0.25 by default; `rsnpc fade <s>|default`, 0 is off), eased in and out. A stepped copy (rot.z 2, or the
// console's `blend off`) switches as RS does, at once; the flipbook cannot blend two meshes and switches at once too.

#include "z64actor.h"

// The kind's scale over the room's: rs-props.json's unitsPerTile for an npc row (160) over 40.
#define RS_NPC_MODEL_SCALE 4.0f

// RS's walk: one 128-unit tile a 600 ms game tick, in OoT units (40 a tile) a 20 Hz tick.
#define RS_NPC_MODEL_WALK_SPEED (40.0f * 0.05f / 0.6f)
// How long a patroller stands at each end: four RS game ticks.
#define RS_NPC_MODEL_STAND_SECONDS 2.4
// Its turn, a 20 Hz tick: a half turn in about 0.4 s.
#define RS_NPC_MODEL_TURN_STEP 0x1000

// One sequence's label matrices (THE LIMBS): frames x slots matrices, each 12 floats, 3x4 row-major in the kind's
// space (rows x, y, z; columns x, y, z, translation), the label's rest-to-posed map. cycles: each frame's length in
// 20 ms client cycles.
typedef struct RsNpcLimbs {
    u16 slots;
    u16 frames;
    s16 frameStep;
    u16 sequence;
    u16 flags; // RS_NPC_LIMB_FLAG_*
    const u16* labels;
    const u16* cycles;
    const f32* m;
    u32 totalCycles;
} RsNpcLimbs;

#define RS_NPC_LIMB_FLAG_STEPS 1 // the NPC draws RS's own frame steps, not a blend (limb_pack.py's LIMB_FLAG_STEPS)

// The console's override of every NPC's blend (WHETHER IT BLENDS): -1 each its own, 0 none blends, 1 every one does.
extern s32 gRsNpcLimbBlendOverride;

// THE CROSS-FADE's length in seconds, 0 off; the console's `rsnpc fade`. Not saved.
#define RS_NPC_MODEL_CROSS_FADE_DEFAULT 0.25f
extern f32 gRsNpcCrossFade;

// THE PALETTE (sturdy-bassoon#331): a limb NPC hands frame interpolation its label matrices as one item (this
// tick's 3x4 a slot, FrameInterpolation_RecordPalette) instead of four recorded ops a slot, and the interpreter
// blends a slot between the two ticks when the display list loads it. 0 is the old route, one recorded matrix a
// slot: the console's `rsnpc palette on|off`, for comparing the two. Not saved.
extern s32 gRsNpcPalette;

// THE SKIN (sturdy-bassoon#335; the ADR "limb NPCs are skinned on the GPU", 2026-12-10): the static bake records a
// limb list once and replays it with the palette in the vertex stage (libultraship StaticMeshCache.h,
// StaticBakeRegisterSkinned). On by default for every limb NPC; `rsnpc skin off|all|<text>` picks none, all, or the
// lists whose path holds <text>, for comparing. A frame the skin cannot draw exactly is interpreted (20 fps, a backend
// that cannot bake, a list the recorder refuses). RsNpcModel_SkinOffer is called for each limb draw and registers the
// lists it wants; RsNpcModel_SkinOn is 1 while the setting is not off. Both: RsNpcModelConsole.cpp. Needs the
// palette route. Not saved.
void RsNpcModel_SkinOffer(const char* listPath, const void* opa, const void* xlu);
s32 RsNpcModel_SkinOn(void);

// THE UNWRITTEN MATRICES (sturdy-bassoon#342): on the palette route a limb NPC's Mtxs are not written, nor given room
// in POLY_OPA, where 64 bytes a slot stopped a crowd at about 120 bodies. Segment 0x0D points at an address that only
// names them (FrameInterpolation_PaletteRoom); the skin never reads a matrix, and the interpreter works out the ones it
// loads from the recorded palette, bit for bit what was written before. A tick that runs out of addresses goes back to
// the arena for the rest. OFF writes them all to the arena again; VERIFY leaves the arena alone, writes them behind the
// address, and compares each matrix the interpreter works out with the written one. The console's `rsnpc mtx`. Not saved.
#define RS_NPC_MTX_OFF 0
#define RS_NPC_MTX_ON 1
#define RS_NPC_MTX_VERIFY 2
extern s32 gRsNpcMtx;
s32 RsNpcModel_MtxVerifyOn(void); // whether the frames now drawn are of a tick that did

// THE CULL (sturdy-bassoon#314 perf): the actor's cull volume is sized from its own model, not vanilla's 350-unit
// default, so an NPC out of view is not drawn - a line-up of 36 spent ~1.5 ms a frame on NPCs behind the camera. The
// radius is the farthest rest-pose vertex from the origin (RsVehicleDeck_ArchiveReach, at the drawn scale) times this
// margin, for the poses that reach past the rest: across the #314 NPCs the farthest frame is 1.0-1.3x the rest's, the
// flying axe's 1.64x. Too tight and a limb at the screen's edge drops out; too loose only culls less.
// Only the draw is culled: the actor registers ACTOR_FLAG_UPDATE_CULLING_DISABLED (RsActors.cpp), so out of view it
// still updates - a patroller keeps walking - where vanilla's volume would pause its Update too.
#define RS_NPC_MODEL_CULL_MARGIN 2.0f

// THE SHOWCASE: the rot.z bit, and one step's length in seconds.
#define RS_NPC_MODEL_SHOWCASE 0x100
#define RS_NPC_MODEL_SHOWCASE_SLOT 5.0
#define RS_NPC_MODEL_SEQ_NAME 16

// THE LOOP: the rot.z bits that name the looped sequence.
#define RS_NPC_MODEL_LOOP_SHIFT 12
#define RS_NPC_MODEL_LOOP(i) ((i) << RS_NPC_MODEL_LOOP_SHIFT)

// THE HELD ANSWERS (sturdy-bassoon#349). What an NPC's archive holds is kept in RsBoatModel.cpp's stores, by path;
// asking builds the path and searches a map, about six times a tick for each drawn NPC. So the answers are kept as
// pointers, in one RsNpcTables per list path, which every copy of that NPC shares. A sequence is looked up the first
// time a copy asks for it, and never again: the stores read a path once and hold it for the life of the process, so
// there is no later answer to miss (an archive changed on disk, or alt assets switched, reaches neither). A store that
// starts to drop or re-read entries has to clear these too; verify asks the stores, so it would not see an archive
// that they had missed.
struct ArchivePropsAnimCopy;
#define RS_NPC_SEQ_COUNT 10 // kSeqNames
typedef struct RsNpcSeqTables {
    s32 known;                                // 0 until the first ask
    const RsNpcLimbs* limbs;                  // limb route: its label matrices, NULL none
    Gfx* flip;                                // flipbook: its own archive's list, NULL none
    const struct ArchivePropsAnimCopy* poses; // and that list's poses, NULL a still
} RsNpcSeqTables;
typedef struct RsNpcTables {
    s32 known; // of the two below: the limb route's one mesh for every sequence
    Gfx* model;
    Gfx* xlu; // its translucent faces, NULL none
    RsNpcSeqTables seqs[RS_NPC_SEQ_COUNT];
} RsNpcTables;

// Both on in every launch; `agenttest tickup npc|model` switches them for a session. Under `verify` every held answer
// is also looked up afresh, the ones that differ are counted, and the fresh one is used.
extern s32 gRsNpcHoldTables; // THE HELD ANSWERS
extern s32 gRsNpcHoldModel;  // an Rs_Npc's pointer to its model (RsNpc.c)
typedef struct RsNpcHeldStats {
    u64 tableHits;  // answered from RsNpcTables
    u64 tableFills; // looked up and kept
    u64 tableStale; // verify only
    u64 modelHits;  // answered from the pointer, NULL included
    u64 modelStale; // verify only
} RsNpcHeldStats;
extern RsNpcHeldStats gRsNpcHeldStats;

typedef struct RsNpcModel {
    /* 0x0000 */ Actor actor;
    /* */ char list[64];     // the archive list's path (the stand's, on the flipbook)
    /* */ s16 pose;          // the pose last drawn, -1 none (a still kind, or nothing drawn yet)
    /* */ s16 walking;       // 1 while it walks (the walk list draws), 0 standing
    /* */ s16 tiles;         // rot.x: the patrol's length in tiles, 0 none
    /* */ s16 leg;           // 0 out along the home yaw, 1 back
    /* */ s16 targetYaw;     // the yaw it turns to as it walks
    /* */ f32 travelled;     // along this leg, OoT units
    /* */ f64 seqStart;      // the bake clock when the drawn sequence began
    /* */ s16 limbs;         // the limb route (THE LIMBS): 0 off, 1 blending RS frames, 2 RS's own steps
    /* */ s16 showcase;      // 1: THE SHOWCASE
    /* */ s16 showStep;      // the showcase step last applied, -1 none
    /* */ s16 trial;         // a brightness trial's rot.z low byte (3..255; 6 draws rs_npc_<id>_b06), 0 none: its stand only
    /* */ char seq[RS_NPC_MODEL_SEQ_NAME];     // the sequence it plays (THE OTHER SEQUENCES)
    /* */ char prevSeq[RS_NPC_MODEL_SEQ_NAME]; // the one it is fading from, "" none (THE CROSS-FADE)
    /* */ f64 prevStart;     // prevSeq's own start
    /* */ s16 loopSeq;       // THE LOOP: a kSeqNames index played in place of the stand, 0 none
    /* */ s16 seqIndex;      // seq's and prevSeq's places in kSeqNames, -1 not there: written with them
    /* */ s16 prevSeqIndex;
    /* */ RsNpcTables* tables; // THE HELD ANSWERS for `list`, set at Init
    /* */ Actor** heldBy;    // the Rs_Npc field that points at this actor, cleared when it goes; NULL none (RsNpc.c)
} RsNpcModel;

// THE OTHER SEQUENCES: switch to `name` now (1), or 0 when this copy has no such sequence. From the console.
s32 RsNpcModel_Play(RsNpcModel* npc, const char* name);
// Whether this copy has sequence `name`: a limb table, or a flipbook archive.
s32 RsNpcModel_Has(const RsNpcModel* npc, const char* name);
// Its sequences, in kSeqNames' order, joined with ',' into `out` (the console's status).
void RsNpcModel_ListSeqs(const RsNpcModel* npc, char* out, size_t size);

// WHETHER IT BLENDS, for a limb copy: its own choice (OwnBlends) and what it draws now, the console's override over
// it. 0 for a copy not on limbs or with no table.
s32 RsNpcModel_OwnBlends(const RsNpcModel* npc);
s32 RsNpcModel_Blends(const RsNpcModel* npc);

#endif // SOH_RS_NPC_MODEL_ACTOR_H

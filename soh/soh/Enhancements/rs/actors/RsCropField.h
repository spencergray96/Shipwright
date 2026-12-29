#ifndef SOH_RS_CROP_FIELD_ACTOR_H
#define SOH_RS_CROP_FIELD_ACTOR_H

// Rs_CropField (sturdy-bassoon#320, a prototype): a field of wheat Link can cut. ONE ACTOR A FIELD, never one a tile:
// it knows its tiles from the archive's table (ArchiveProps_CropField), holds one byte each for "cut", and draws them.
//
// The scene's ActorEntry row (the grid tool's src/shared/crops.ts writes it):
//   params  the field's number in its list's `.crops` table (RS_CROPFIELD_PARAMS)
//   rot.x   which of the room's declared prop lists
//   rot.z   the check: a row and an archive from two exports draw nothing, and the spawn marker says `check`
//   pos     the middle of the field
//
// THE DRAW: world-space baked lists under gMtxClear, as the room draws its own. A block (4 x 4 tiles) with nothing cut
// is one list, and so is one wholly cut; only a block partly cut is drawn a tile at a time. So a field at rest costs
// its blocks, and the cost of cutting stays where Link has been.
//
// THE CUT: not a collider. The field's draw reads the player side of the engine's attack list, which by then holds this
// tick's blades (Link puts them on it as he is drawn, just before this actor) and whatever the updates put there: a
// charged spin's ring, a bomb's blast. The next update tests those shapes against a cylinder on each standing tile, and
// EVERY tile they cross is cut. En_Kusa's way, an AC collider each, would cut one tile a blade a tick (a sword's quad
// keeps only its nearest hit) and freeze Link a frame at each. What cuts is what cuts a bush, by damage flag. The
// boomerang goes on the list as it is drawn, after this actor is, so its sweep is taken from it at the next update,
// before it moves again. Nothing here tells it that it hit, so it flies on through the wheat; a bush turns it back.
// Nor does an item it cuts loose on the way; his next throw can fetch that one (RsCropField_FreeItems).
//
// A cut tile shows its stub, which nothing cuts, and rolls the bushes' own drop table (gRsCropDropPercent of the time).
// It stays cut until the actor is made again: a new visit to the area. Nothing is saved, and nothing grows back.

#include "z64actor.h"
#include "soh/Enhancements/staticbake/ArchivePropLists.h"

#define RS_CROPFIELD_TILES_MAX 256 // crops.ts CROP_FIELD_MAX_TILES splits a bigger field
#define RS_CROPFIELD_DRAW_DISTANCE 16000 // the far clip of a grid-tool scene: baked wheat has no nearer limit either

typedef enum RsCropStub {
    RS_CROP_STUB_SWAY,  // the clipped wheat with its own wind weights: a faint shiver
    RS_CROP_STUB_STILL, // the same, still
    RS_CROP_STUB_NONE,  // bare ground
} RsCropStub;

#define RS_CROPFIELD_ATTACKS_MAX 4

typedef struct RsCropRound {
    Vec3f pos; // its foot
    f32 radius;
    f32 height;
} RsCropRound;

typedef struct RsCropField {
    /* 0x0000 */ Actor actor;
    const ArchivePropsCropField* field; // NULL until fetched, or when there is none (`miss` says why)
    u32 generation;                     // ArchiveProps_Generation when `field` was fetched
    s16 miss;                           // ArchivePropsAnimMiss of the last fetch
    s16 cutCount;
    s16 lists;                          // submitted by the last draw
    s16 sweepCount;                     // attacks the draw found, for the next update: swept quads...
    s16 roundCount;                     // ... and round ones
    Vec3f sweeps[RS_CROPFIELD_ATTACKS_MAX][4];
    RsCropRound rounds[RS_CROPFIELD_ATTACKS_MAX];
    u8 cut[RS_CROPFIELD_TILES_MAX];
} RsCropField;

#ifdef __cplusplus
extern "C" {
#endif

// For this session only, set by the `cropfield` console.
extern s32 gRsCropStub;        // RsCropStub
extern s32 gRsCropDropPercent; // how often a cut tile rolls the drop table, 0-100
extern s32 gRsCropHitHeight;   // how high above the ground a blade still cuts a tile
extern s32 gRsCropBlocks;      // 0: every tile drawn alone, to measure what the blocks save

// Its field, fetched again if the bake group has let it go; NULL when there is none.
const ArchivePropsCropField* RsCropField_Get(RsCropField* crop, PlayState* play);
// Cut `count` tiles that are standing, as a swing does: stubs, clippings, sound, drops, one marker.
void RsCropField_Cut(RsCropField* crop, PlayState* play, const s16* tiles, s32 count, const char* by);

#ifdef __cplusplus
}
#endif

#endif // SOH_RS_CROP_FIELD_ACTOR_H

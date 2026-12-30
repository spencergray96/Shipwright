/*
 * RsBoat.c - a crude steerable boat (sturdy-bassoon#256). RsBoat.h has the design: the platform, the helm,
 * the water and the shore.
 *
 * Same /W3 /WX rules as the other rs/ actors: explicit casts, no `s32 pad`, no ICHAIN.
 */

#include <math.h>
#include <stdio.h> // snprintf, for the agent-loop markers
#include <stdlib.h> // malloc, for the held picture materials (#339)
#include <string.h> // strcmp, for the kinds' names; memset

#include "RsBoat.h"
#include "RsActors.h"
#include "global.h"
#include "overlays/effects/ovl_Effect_Ss_G_Ripple/z_eff_ss_g_ripple.h" // the wake's rings and splash, spawned at
#include "overlays/effects/ovl_Effect_Ss_G_Splash/z_eff_ss_g_splash.h" // its own priority
#include "soh/Enhancements/lights/LightsBudget.h"
#include "soh/frame_interpolation.h"
#include "soh/frame_interpolation_watch.h" // `boat sway`
#include "soh/Enhancements/rs/boats/RsBoatDock.h"
#include "soh/Enhancements/rs/boats/RsBoatFit.h"
#include "soh/Enhancements/rs/boats/RsBoatHealth.h"
#include "soh/Enhancements/rs/boats/RsBoatSail.h"
#include "soh/Enhancements/rs/swim/SwimStamina.h"
#include "soh/OTRGlobals.h" // OTRGetAspectRatio: the draw cull's sides (#293)
#include "RsAnimProp.h" // the flipbook clock a facility's poses are picked by (#291)
#include "soh/Enhancements/staticbake/RigidBake.h" // boats through the static bake (#338)

void RsBoat_Init(Actor* thisx, PlayState* play);
void RsBoat_Destroy(Actor* thisx, PlayState* play);
void RsBoat_Update(Actor* thisx, PlayState* play);
void RsBoat_Draw(Actor* thisx, PlayState* play);

RsBoatDrive gRsBoatDrive = { 0, 0.0f, 0.0f };
RsBoatTestWater gRsBoatTestWater = { 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };

// --- tuning -------------------------------------------------------------------------------------
//
// The handling is live (`boat tune`, RsBoat.h): per 20 Hz tick, Link's run being ~6 units a tick as adult. Top speed is
// the kind's own (sRsBoatKinds: the owner's first pass, 2026-10-25, sturdy-bassoon#263); `fwd` overrides it for every
// kind while it is above 0. Reverse is a share of the top speed in use, so an upgrade backs up faster too: the kind's
// own (sRsBoatKinds), and `rev` overrides it for every kind while above 0. 25% for all at first (the raft's 2.5 at 10);
// the owner then doubled the raft's and raised the others' by half (2026-10-28). Accel and drag were tuned and kept; brake is
// the rate when the stick opposes the way the boat moves (pulling back while going ahead took 4.7 s at the drag
// rate before the skiff began to back up; 0.6 then felt too strong, and 0.4 takes half as long again: ~1.75 s from
// the skiff's 14). Turn rates are the kind's own too (sRsBoatKinds), and turnstill / turnmove override them for every
// kind while above 0. The fwd, rev and turn CVars are new names: the old ones held one value for every kind.
const RsBoatTuneInfo gRsBoatTune[RS_BOAT_TUNE_COUNT] = {
    { "fwd", CVAR_ENHANCEMENT("RsBoatTuneTopSpeed"), 0.0f, 0.0f, 40.0f },
    { "rev", CVAR_ENHANCEMENT("RsBoatTuneReverseShare"), 0.0f, 0.0f, 1.0f },
    { "accel", CVAR_ENHANCEMENT("RsBoatTuneAccel"), 0.25f, 0.01f, 5.0f },
    { "drag", CVAR_ENHANCEMENT("RsBoatTuneDrag"), 0.15f, 0.01f, 5.0f },
    { "brake", CVAR_ENHANCEMENT("RsBoatTuneBrake"), 0.4f, 0.01f, 5.0f },
    { "turnstill", CVAR_ENHANCEMENT("RsBoatTuneTurnAtRest"), 0.0f, 0.0f, 1000.0f },
    { "turnmove", CVAR_ENHANCEMENT("RsBoatTuneTurnAtSpeed"), 0.0f, 0.0f, 2000.0f },
    { "steps", CVAR_ENHANCEMENT("RsBoatTuneSteps"), 0.0f, 0.0f, 10.0f },
};

// A saved knob's live value, clamped to its range: the handling's and the wake's.
static f32 RsBoat_KnobValue(const RsBoatTuneInfo* info) {
    return CLAMP(CVarGetFloat(info->cvar, info->def), info->min, info->max);
}

f32 RsBoat_Tune(s32 knob) {
    return RsBoat_KnobValue(&gRsBoatTune[knob]);
}

// The wake (#268, RsBoat.h). A first pass for the owner's look in game: Link's ring half as big again behind the
// skiff, one every 24 units (the skiff's 14 a tick drops ~0.6 a tick, a bow ring with each: ~25 alive at once), both
// lines and the bow wave on, foam at 90% of top speed, and 20 of the pool's slots kept for everything else.
const RsBoatTuneInfo gRsBoatWake[RS_BOAT_WAKE_COUNT] = {
    { "on", CVAR_ENHANCEMENT("RsBoatWake"), 1.0f, 0.0f, 1.0f },
    { "spacing", CVAR_ENHANCEMENT("RsBoatWakeSpacing"), 24.0f, 5.0f, 200.0f },
    { "size", CVAR_ENHANCEMENT("RsBoatWakeSize"), 1.0f, 0.2f, 4.0f },
    { "grow", CVAR_ENHANCEMENT("RsBoatWakeGrow"), 5.0f, 1.0f, 10.0f },
    { "lines", CVAR_ENHANCEMENT("RsBoatWakeLines"), 2.0f, 1.0f, 2.0f },
    { "bow", CVAR_ENHANCEMENT("RsBoatWakeBow"), 1.0f, 0.0f, 1.0f },
    { "foam", CVAR_ENHANCEMENT("RsBoatWakeFoam"), 0.9f, 0.0f, 1.0f },
    { "reserve", CVAR_ENHANCEMENT("RsBoatWakeReserve"), 20.0f, 0.0f, 80.0f },
};

f32 RsBoat_WakeTune(s32 knob) {
    return RsBoat_KnobValue(&gRsBoatWake[knob]);
}

#define RS_BOAT_TILLER_EASE 0.25f // of the way to the stick's target, each tick: turning has some weight
// The stick reads -85..85 a side. Inside the dead zone it is centred; at RS_BOAT_STICK_FULL from the centre it
// is full throttle and full tiller, so the rim is reached a little before the gate.
#define RS_BOAT_STICK_DEAD 8.0f
#define RS_BOAT_STICK_FULL 70.0f
// Which way the stick points scales the throttle: in full within the first angle of straight ahead (so a diagonal
// drives at full speed), fading to nothing at the second; the same astern with its own pair, and between them
// (hard left or right) it only turns. Radians: 45 and 70 degrees ahead, 30 and 55 astern.
#define RS_BOAT_ARC_AHEAD_FULL 0.7854f
#define RS_BOAT_ARC_AHEAD_END 1.2217f
#define RS_BOAT_ARC_ASTERN_FULL 0.5236f
#define RS_BOAT_ARC_ASTERN_END 0.9599f

// The bob and the rock (tier 1 of the issue's waves): a slow sine on the height, a slower one on the tilt. The
// rock is a dip at the hull's edge rather than an angle (#262 point 6): the roll lowers the widest point of the
// gunwale this far and the pitch the stern and the bow, so a bigger hull rocks through a smaller angle. The
// skiff's are the angles it had (2.5 and 1.2 degrees); the sloop's come out at 1.7 and 0.8.
#define RS_BOAT_BOB_AMP 1.8f
#define RS_BOAT_BOB_PERIOD 64.0f   // ticks: ~3.2 s
#define RS_BOAT_ROCK_PERIOD 101.0f // ticks: ~5 s, out of step with the bob on purpose
#define RS_BOAT_ROLL_DIP 2.2f
#define RS_BOAT_PITCH_DIP 2.35f
// The floor's lowest drawn point is kept this far over the water: when the bob and both rocks line up past the
// deck's height (the skiff's stern corners went ~1.2 under, about one moment in ten), the hull is lifted by the
// difference, as a tipping hull rises (RsBoat_FloorLow). With `boat smoothfloat` on (the default), the lift is one
// constant a hull, the most its deepest dip needs (RsBoat_SmoothLift), so it never switches on and off: the lift
// that did stopped the sloop dead at the bottom of every bob, a third of the time (2026-12-21, the
// boat-sway-smoothness run record in sturdy-bassoon).
#define RS_BOAT_FLOAT_MARGIN 1.0f

// The wall probe runs this far above the surface: under the deck, above any lip a shore has at the waterline.
#define RS_BOAT_PROBE_Y 8.0f
// The second wall probe, at Link's waist on the deck: a wall that starts above the waterline (a dock, a rail).
#define RS_BOAT_WAIST_Y 30.0f
// Ground under the gunwale's edge higher than this over the deck is a bank rising into the hull's side, which
// flares out to its widest about this far up.
#define RS_BOAT_SIDE_CLEAR 10.0f
// Moves in a row that must fit before a refusal is reported again (the `blocked` marker): half a second.
#define RS_BOAT_FREE_TICKS 10
// A waterbox surface this far from the boat's own is a different body of water (a pool at another height).
#define RS_BOAT_SURFACE_TOLERANCE 2.0f
// Pushing a move out of the shore: this many pushes at most, this far in all in one tick, and this far for a
// point whose way out has no direction of its own (off the water, under an overhang, on flat ground).
#define RS_BOAT_PUSH_TRIES 3
#define RS_BOAT_PUSH_MAX 12.0f
#define RS_BOAT_STEP_OUT 4.0f

// --- the kinds ----------------------------------------------------------------------------------
//
// Each hull is a row of stations from the stern to the bow, read off its export (`<root>/collision/<kind>
// .collision.json`, the native mesh): at each, the floor's half-width where the hull sits on the water, the
// gunwale's half-width (the widest the hull is there) and the rail's height over the deck. Their z is boat space,
// the model's own z plus `modelZ`, the shift that centres the drawn model on the boat's origin. Measured by
// slicing the mesh across z every 10 units (#262); the stations keep the slices where the outline bends. Both
// rails have low notches (the skiff's at model z -26..-16, the sloop's two at -66..-56 and -26..-16), which the
// collision leaves out: Link climbs aboard anywhere.
//
// A rail opening (#262): the sloop's notches are closed over by its trim, two holes a side that arrows and the
// hookshot pass through. A station with `sill` set opens the rail from it to the next station, as drawn: the side up
// to `sill`, the trim from `lintel` to the rail top, the posts at both ends, and nothing between - for projectiles.
// For Link the stretch is solid rail, of walls projectiles pass, so he climbs onto it as anywhere and never into the
// hole. Heights are over the deck; 0 is no opening.
//
// A skinned stretch (`skin`, #262): projectiles meet the hull's drawn plank there, not Link's 14-wide rail
// (RsBoat_BuildSkinned). The sloop's around its openings, where shots pass close to the wood; an opening is skinned.
#define RS_BOAT_MAX_STATIONS 20
// Skinned stretches, a side each.
#define RS_BOAT_MAX_SKINNED 10

typedef struct RsBoatStation {
    f32 z;
    f32 floorHw;
    f32 outerHw;
    f32 railY;
    f32 sill;
    f32 lintel;
    s32 skin;
} RsBoatStation;

// A covered bow (#262): a lid over the bow's last stretch, solid in collision from its aft face to the bow. Its top is
// a height grid read off the drawn lid (the built archive's highest up-facing face over each knot, rounded up), so
// Link's feet follow its crown, the keel's spine and the mast step rather than one slope through them: rows at `rowZ`
// (boat z; the first is the aft face), columns `step` apart across the centreline (RS_BOAT_FOREDECK_STEP when 0: the
// skiff's; the sloop's lid is twice as wide), each a height over
// the deck, or RS_BOAT_FOREDECK_OUT within 2 of the hull's side. A cell is solid where its four knots are. Link
// climbs onto it hands-on, as onto a prop (RsBoat_ClimbDelay), not with the rail's hop. rows 0: none.
// How far a drawn rudder turns at full tiller: 25 degrees (the owner's pick), binang.
#define RS_BOAT_RUDDER_YAW 4551
// Astern a rudder steers the other way (the water meets the blade from behind), so to show the turn the stick makes
// the drawn rudder is the tiller mirrored once the boat moves astern faster than this (the owner's pick: the
// steering stays as tuned, only the picture turns). It eases across this much of the way a tick, ~0.5 s.
#define RS_BOAT_RUDDER_ASTERN 0.5f
#define RS_BOAT_RUDDER_EASE 0.15f
#define RS_BOAT_FOREDECK_ROWS 7
#define RS_BOAT_FOREDECK_COLS 13
#define RS_BOAT_FOREDECK_STEP 6.0f
#define RS_BOAT_FOREDECK_OUT -128
typedef struct RsBoatForedeck {
    s32 rows;
    f32 rowZ[RS_BOAT_FOREDECK_ROWS];
    s8 top[RS_BOAT_FOREDECK_ROWS][RS_BOAT_FOREDECK_COLS];
    f32 step;
} RsBoatForedeck;

// A rudder drawn turning (#262): its own archive list (`list`, NULL for none), placed so the rudder's pin sits at the
// list's origin; `pin` is where that is in the kind's model space. RsBoat_Draw turns it about the pin's vertical
// axis by the tiller, opposite the turn as on a real boat: the tiller swings out of the turn, the blade into it.
typedef struct RsBoatRudder {
    const char* list;
    f32 pin[3];
} RsBoatRudder;

// A mast standing on an open deck (#262, the raft's): a box from the deck up to `top` over it, between `x` and `z`
// (boat space, low to high), so Link walks round it rather than through. The camera passes it (a thin post swinging
// across the frame); arrows and the hookshot meet it, as they meet the drawn mast. Never a rail: pushing into it
// counts nothing (RsBoat_CountRailPush). top 0: none.
typedef struct RsBoatPost {
    f32 x[2];
    f32 z[2];
    f32 top;
} RsBoatPost;

typedef struct RsBoatKind {
    const char* name;
    const char* list; // the archive's display list: the kind once, at the origin, turn 0 (RsBoatModel.cpp)
    f32 deckY;  // where Link stands, over the waterline: the floor of a hull, the top of a raft's logs
    f32 modelY; // where the model's origin is drawn, over the waterline
    f32 modelZ;
    s32 helmInModel;     // its archive carries Sailing's helm as well as the hull: no placeholder tiller post
    s32 hopInward;       // off its rail or covered bow onto its own deck, the small hop; 0 walks off (RsBoat_HopOntoOwnDeck)
    RsBoatForedeck foredeck;
    RsBoatRudder rudder;
    f32 topSpeed;       // units a tick ahead with its default hull; a better hull's is its tier's (RsBoatFit.h)
    f32 turnAtRest;      // binang a tick at full tiller, standing still: how lively it feels, not a balance
    f32 turnAtSpeed;     // added at its default top speed: (rest + this) sets its full-speed turning circle
    f32 reverseShare;    // top speed astern, as a share of the top speed in use
    // stern to bow, up to the first empty slot (RsBoat_NumStations): counted, not kept by hand beside the list
    RsBoatStation stations[RS_BOAT_MAX_STATIONS];
    RsBoatPost post;
} RsBoatKind;

static const RsBoatKind sRsBoatKinds[RS_BOAT_KIND_COUNT] = {
    // The Sailing skiff, loc 59503: model z -87..137 (bow at +z), x -51..51, a 70-wide transom, the bow tapering
    // to 4 wide; its rail 25 over the floor, the trim's top (the bare hull's gunwale is 22), rising to 28 at the bow,
    // with a boarding notch amidships. Its archive also carries Sailing's default
    // trim (59626, the gunwale cap in the hull's wood: without it the stern's inner corners are open), keel
    // (59516), helm (59583, with the cleat the sail's sheet rope ends on) and still sails (29480) at the template
    // boats' offsets (#262). Its covered bow is a lid from model z 85 (boat 60) to the stem over a recess too low for
    // Link: crowned, 25-27 over the floor at the gunwale and 29-34 across, with the keel's spine down the middle and
    // the mast step at its aft end (35-37).
    { "skiff",
      "objects/rs_props/rs_boat_skiff/props",
      RS_BOAT_DECK_Y,
      RS_BOAT_DECK_Y,
      -25.0f,
      1,
      0, // the owner's call: its rail is ~18 over the deck, and walking off it reads right
      { 7,
        { 60.0f, 68.0f, 76.0f, 84.0f, 92.0f, 100.0f, 107.0f },
        {
            // x -36 .. 36
            { 26, 30, 32, 33, 34, 37, 37, 37, 34, 34, 32, 30, 27 },
            { 25, 28, 31, 33, 34, 37, 37, 37, 34, 33, 31, 28, 25 },
            { -128, 27, 30, 32, 33, 34, 36, 34, 33, 32, 30, 27, -128 },
            { -128, 25, 28, 30, 32, 33, 36, 33, 32, 30, 28, 25, -128 },
            { -128, -128, 25, 27, 30, 31, 35, 31, 30, 27, 25, -128, -128 },
            { -128, -128, -128, -128, 27, 30, 33, 30, 27, -128, -128, -128, -128 },
            { -128, -128, -128, -128, -128, 27, 29, 27, -128, -128, -128, -128, -128 },
        } },
      // the rudder and tiller (helm-59583-rudder, the piece taken out of the helm): its pin is the block on the
      // transom's top, on the centreline at model z -84
      { "objects/rs_props/rs_boat_skiff_rudder/props", { 0.0f, 0.0f, -84.0f } },
      14.0f, // the fastest, for now: the middle boat's use (its oak hull's 18: RsBoatFitCatalogue.cpp)
      220.0f, // full-speed circle ~650 across
      230.0f,
      0.375f, // 5.25 astern at 14
      {
          { -112.0f, 24.0f, 35.0f, 25.0f },
          { -91.0f, 30.0f, 40.0f, 25.0f },
          { -71.0f, 34.0f, 44.5f, 25.0f },
          // the boarding notch, both sides: drawn as a dip from 25 at -56 to 17 at -45 and back by -34, followed at
          // stations 5 or 6 apart (closer, the deck or the inner wall between two would be a sliver:
          // RS_BOAT_MIN_ALTITUDE). Its bottom is under the 18 Player walks straight up, so on a boat the wall check
          // sits lower (RsBoat_WallCheckHeight): from the deck it stays a wall, and Link climbs into it hands-on.
          { -59.0f, 36.5f, 46.6f, 25.0f },
          { -53.0f, 37.6f, 47.7f, 19.5f },
          { -48.0f, 38.2f, 48.3f, 17.5f },
          { -43.0f, 38.4f, 48.8f, 17.3f },
          { -38.0f, 38.7f, 49.3f, 19.0f },
          { -33.0f, 38.9f, 49.8f, 25.0f },
          { -11.0f, 41.0f, 51.0f, 25.0f },
          { 9.0f, 40.0f, 51.0f, 25.0f },
          { 29.0f, 38.0f, 49.0f, 25.0f },
          { 49.0f, 34.0f, 46.0f, 25.0f },
          { 69.0f, 29.0f, 39.0f, 28.0f },
          { 89.0f, 18.0f, 30.0f, 26.0f },
          { 99.0f, 6.0f, 18.5f, 25.0f },
          { 112.0f, 2.0f, 4.0f, 25.0f },
      } },
    // The sloop, loc 59508: model z -167..173, x -75..75, a 110-wide stern, its rail 37 over the floor all round,
    // the trim's top (the bare hull's gunwale is 32, rising to 37 at the bow). Its archive also carries Sailing's
    // trim (59642), keel (59523), helm (59599) and still sails (29498) at the sloop template's offsets (#262). The
    // trim closes over its two notches a side, leaving holes from 12 to 32 (model z -72..-47 and -32..-7): rail
    // openings, which arrows and the hookshot pass through. Its covered bow is a lid from model z 80 (boat 77) to the
    // stem: 38-48 across its aft face, crowned, with the keel's spine and the lifted mast step down the middle (50-51).
    { "sloop",
      "objects/rs_props/rs_boat_sloop/props",
      RS_BOAT_DECK_Y,
      RS_BOAT_DECK_Y,
      -3.0f,
      1,
      1,
      { 7,
        { 77.0f, 90.0f, 104.0f, 118.0f, 132.0f, 146.0f, 160.0f },
        {
            // x -60 .. 60
            { 38, 43, 46, 47, 48, 48, 48, 48, 48, 47, 46, 43, 38 },
            { -128, 41, 45, 47, 48, 51, 51, 51, 48, 47, 45, 41, -128 },
            { -128, 39, 44, 46, 48, 48, 50, 48, 48, 46, 44, 39, -128 },
            { -128, -128, 40, 44, 46, 48, 50, 48, 46, 44, 40, -128, -128 },
            { -128, -128, -128, 41, 44, 46, 48, 46, 44, 41, -128, -128, -128 },
            { -128, -128, -128, -128, 40, 43, 46, 43, 40, -128, -128, -128, -128 },
            { -128, -128, -128, -128, -128, 38, 40, 38, -128, -128, -128, -128, -128 },
        },
        10.0f },
      // the rudder and tiller (helm-59599-rudder, built on the helm's origin so its omit matches): its pin is the
      // block on the transom's top, on the centreline at model z -165
      { "objects/rs_props/rs_boat_sloop_rudder/props", { 0.0f, 0.0f, -165.0f } },
      12.0f, // its oak hull's 14 (RsBoatFitCatalogue.cpp)
      200.0f, // the widest full-speed circle, ~780 across: 20% wider than the skiff's
      121.0f,
      0.375f, // 4.5 astern at 12
      {
          { -170.0f, 40.0f, 55.0f, 37.0f },
          { -149.0f, 46.5f, 61.0f, 37.0f },
          { -129.0f, 50.5f, 66.0f, 37.0f },
          { -109.0f, 56.0f, 69.5f, 37.0f },
          // skinned from here to boat z 21, the openings and the posts either side of them (RsBoat_BuildSkinned)
          { -89.0f, 57.5f, 71.5f, 37.0f, 0.0f, 0.0f, 1 },
          // the two openings each side, drawn from 12 to the trim's underside at 32 between boat z -74.75 and -50.25,
          // and -34.75 and -10.25 (the posts land a quarter unit out: collision is in whole units)
          { -75.0f, 58.4f, 72.7f, 37.0f, 12.0f, 32.0f },
          { -50.0f, 60.0f, 75.0f, 37.0f, 0.0f, 0.0f, 1 },
          { -35.0f, 60.0f, 75.0f, 37.0f, 12.0f, 32.0f },
          { -10.0f, 60.0f, 75.0f, 37.0f, 0.0f, 0.0f, 1 },
          { 21.0f, 60.0f, 73.0f, 37.0f },
          { 51.0f, 56.5f, 70.0f, 37.0f },
          { 81.0f, 51.0f, 64.5f, 37.0f },
          // the bow's curve is convex: 111 and 151 follow the drawn hull where a straight run between the stations
          // fell 1.2-1.6 inside it, and the outline runs on to the keel's stem post (12 wide, to boat z 175), which
          // stood 5 past the hull's own tip at 170 (the owner, 2026-10-28: hands in the wood climbing the bow from
          // the sea). 166, not 170: the bow's rail end steps in 8 behind the station before it (RsBoat_BuildHull).
          // Past the covered bow (160) the top is solid across (RsBoat_InnerHw), as the drawn stem is.
          { 101.0f, 43.5f, 58.5f, 37.0f },
          { 111.0f, 35.5f, 55.0f, 37.0f },
          { 121.0f, 27.5f, 49.0f, 37.0f },
          { 141.0f, 10.0f, 36.0f, 37.0f },
          { 151.0f, 7.0f, 27.6f, 37.0f },
          { 161.0f, 4.0f, 17.0f, 37.0f },
          { 166.0f, 3.0f, 11.4f, 37.0f },
          { 175.0f, 2.0f, 6.0f, 37.0f },
      } },
    // The raft, loc 59496 (the 856-face model, in the skiff's tint column; 59494-59500 are its row, the 530-face
    // model from 59497): a flat log platform 48 wide and 140 long, model z -71..69, x -24..24 with two crossbeams
    // standing 5 out each side (model z -46 and 2, left out of the outline), the logs from model y 8 to their top
    // at 18.5, a post at model x 18, z 16. No rail. It floats flat with its logs half under: the top 6 over the water,
    // the model drawn 12.5 down. Its archive also carries Sailing's still sails (29473), whose mast stands on the post
    // (#262: no template places a raft's parts; the sail's own frame is the raft's).
    { "raft",
      "objects/rs_props/rs_boat_raft/props",
      6.0f,
      -12.5f,
      0.0f,
      1,
      0, // no rail: its logs are the deck
      { 0 },
      // the steering oar (helm-60553, the whole helm, from the raft's stern tile): its pin is where it rests on the
      // stern's logs, on the centreline at model z -70, the blade trailing under the water behind
      { "objects/rs_props/rs_boat_raft_rudder/props", { 0.0f, 0.0f, -70.0f } },
      10.0f, // no hull upgrade considered yet
      300.0f, // the best handling: the quickest spin and the tightest circle, ~420 across
      200.0f,
      0.5f, // 5 astern at 10
      {
          { -70.0f, 22.0f, 24.0f, 0.0f },
          { -46.0f, 22.0f, 24.0f, 0.0f },
          { -22.0f, 22.0f, 24.0f, 0.0f },
          { 2.0f, 22.0f, 24.0f, 0.0f },
          { 26.0f, 22.0f, 24.0f, 0.0f },
          { 50.0f, 22.0f, 24.0f, 0.0f },
          { 68.0f, 21.0f, 23.0f, 0.0f },
      },
      // the post and the mast on it, to the masthead (model y 115)
      { { 13.0f, 22.0f }, { 12.0f, 20.0f }, 96.0f } },
};

// A facility on a hotspot (#288): its own archive list, in the kind's model space as the kind's list is (one placement
// list each, rs_boat_<name>_props.json), drawn while its slot's fitted tier is at least `fromTier` and below the next
// row's for the same slot: the gale catcher and the dragon cannon are meshes of their own, so a list each. Tier 0 is an
// empty hotspot and draws nothing. `boxes`, boat space, are what Link walks round, a post's box each (RsBoatPost; top 0
// ends them), in the hull's collision while the row is drawn (RsBoat_FitFacilityBoxes); arrows and the hookshot pass
// them, as they pass the sloop's rail openings the cannons stand in. A box is measured off its list's placement
// (`pos`, `rot`) and the kind's footprint: move one and move the other. The owner's picks, 2026-11-01: the hook on the
// bow tile's starboard side of the raft, at Sailing's own spot on the skiff (its template boat, map square 5958) and
// on the sloop's starboard side forward; the wind catcher opposite the hook; on the sloop a cannon each side, through
// the forward opening to starboard and the aft one to port, 4 further out than Sailing's template (15459) places
// them, so Link passes between. The hooks are not solid; nearly all of each hangs over the side.
#define RS_BOAT_MAX_FACILITIES RS_BOAT_FACILITY_POSE_ROWS // RsBoat.h's, which `boat list`'s poses are sized by
#define RS_BOAT_FACILITY_BOXES 2
// Boxes one kind can carry at once: the sloop's two cannons and its catcher. A fit past it leaves the rest out.
#define RS_BOAT_MAX_FACILITY_BOXES 3
// What one facility box adds to the hull's collision: its corners, and two triangles a face but the bottom.
#define RS_BOAT_FACILITY_BOX_VTX 8
#define RS_BOAT_FACILITY_BOX_POLYS 10
// A facility's moving part the boat turns itself (#291), rather than a flipbook of RS's frames: posed one frame at a
// time, each rounded to whole units, the hooks' anchors crawled and the catchers' motes crumpled as they turned. The
// part is its own list (a variant kind held at one of RS's frames, `frame`, built on its base's origin), drawn after
// its row's in the row's colours, turned about `pivot` (the list's space, as the kind's list is) on Rs_AnimProp's
// clock, so it keeps RS's timing, pins with `staticbake clock` and is smoothed between ticks with the boat. Each
// turn is fitted to RS's 16 frames by docs/test-runs/2026-11-03-issue-291-facility-animation/fitmotion.py, from
// frame 0, and is the turn from the list's own frame.
typedef enum {
    RS_BOAT_PART_NONE,
    // A hook's anchor: Matrix_RotateZ then Matrix_RotateX about the pivot, each angle in degrees
    // `mean + cos * cos(phi) + sin * sin(phi)` with phi once round RS's loop. RS's own swing, a small loop under the
    // drum, about the rope's second ring (label 8, which RS moves under a unit): the stand holds the rope's top
    // segment still, since swung rigidly it slid in and out of the rope wound on the drum. RS's frames lie within
    // 1.3 units of it. On the skiff's and sloop's hooks the rope's top three rings are moved out of the wound rope,
    // which RS's own model runs them through (a vertex edit on both variants), and the pivot with its ring.
    RS_BOAT_PART_SWING,
    // A catcher's mote: Matrix_RotateY about the pivot's vertical, 22.5 degrees an RS frame, one turn a loop, as RS
    // turns it to within 0.4 degrees; lifted RS_BOAT_MOTE_LIFT clear of the swirl under it, which it would fight. Its
    // list holds frame 2: rounded to whole units, frame 0's mote lost a thin triangle at its second bend, and frame 2's
    // keeps all 30 (frames 9 and 15 lost some too).
    RS_BOAT_PART_SPIN,
} RsBoatPartMotion;
typedef struct RsBoatPartSwing {
    f32 x[3]; // Matrix_RotateX's degrees: mean, cos, sin
    f32 z[3]; // Matrix_RotateZ's
} RsBoatPartSwing;
typedef struct RsBoatPart {
    const char* list; // NULL: none
    s32 motion;       // RsBoatPartMotion
    f32 pivot[3];
    const RsBoatPartSwing* swing; // RS_BOAT_PART_SWING's
    s32 frame;                    // the RS frame its list holds; a swing's is 0, as its fit is
} RsBoatPart;
// RS's facility loop (animations 13565, 13572 and 13423): 16 frames of 6 client cycles.
#define RS_BOAT_PART_LOOP_CYCLES 96.0
#define RS_BOAT_PART_FRAME_CYCLES 6.0
// A mote lies 3 RS units over its swirl at most; once rounded that is one plane. A unit up keeps it in front, as RS's
// priority draws it.
#define RS_BOAT_MOTE_LIFT 1.0f
// The raft's hook (60483) and the skiff's and sloop's (60490, 60497, one mesh): fitmotion.py's fits.
static const RsBoatPartSwing sRsBoatSwingRaft = { { 0.93f, 1.02f, -5.11f }, { -6.87f, 5.40f, 0.97f } };
static const RsBoatPartSwing sRsBoatSwingDeck = { { -0.36f, 1.67f, -4.61f }, { -6.35f, 4.82f, 1.71f } };

typedef struct RsBoatFacility {
    s32 slot;         // RsBoatSlot
    s32 fromTier;
    const char* name; // `boat list`'s, and the list's: objects/rs_props/rs_boat_<name>/props. NULL ends the kind's
    const char* list;
    RsBoatPost boxes[RS_BOAT_FACILITY_BOXES];
    // A wind catcher's active state (#291): its cups and stored mote spinning, RS's 59683 (the gale catcher's 59686),
    // drawn in place of `list` (RS's idle catcher, mote hidden) while the kind's catcher is active
    // (RsBoat_CatcherActive). Its own list, on the same spot; NULL for every other row.
    const char* activeList;
    // Its moving part (#291), drawn with `activeList` on a row that has one and with `list` on any other.
    RsBoatPart part;
} RsBoatFacility;

static const RsBoatFacility sRsBoatFacilities[RS_BOAT_KIND_COUNT][RS_BOAT_MAX_FACILITIES] = {
    // skiff: the catcher's box is its legs and tub, to the tub's rim 28 up (RS's 90): the mote, the swirl's haze and the
    // gale catcher's glow rise out of the tub above it, and Link stands on the rim, not on them. The gale catcher's is wider
    {
        { RS_BOAT_SLOT_SALVAGING_HOOK, 1, "skiff_hook", "objects/rs_props/rs_boat_skiff_hook/props", {}, NULL,
          { "objects/rs_props/rs_boat_skiff_hook_anchor/props", RS_BOAT_PART_SWING, { -59.08f, 42.19f, 58.44f },
            &sRsBoatSwingDeck } },
        { RS_BOAT_SLOT_WIND_CATCHER, 1, "skiff_catcher", "objects/rs_props/rs_boat_skiff_catcher/props",
          { { { 14.0f, 35.0f }, { 17.0f, 53.0f }, 28.0f } }, "objects/rs_props/rs_boat_skiff_catcher_active/props",
          { "objects/rs_props/rs_boat_skiff_catcher_mote/props", RS_BOAT_PART_SPIN, { 23.55f, 26.25f, 60.14f },
            NULL, 2 } },
        { RS_BOAT_SLOT_WIND_CATCHER, 2, "skiff_gale", "objects/rs_props/rs_boat_skiff_gale/props",
          { { { 11.0f, 38.0f }, { 18.0f, 52.0f }, 28.0f } }, "objects/rs_props/rs_boat_skiff_gale_active/props",
          { "objects/rs_props/rs_boat_skiff_gale_mote/props", RS_BOAT_PART_SPIN, { 23.55f, 26.25f, 60.14f },
            NULL, 2 } },
    },
    // sloop: each cannon's box is its carriage, 40 square and 33 tall; the barrel over the rail is the rail's
    {
        { RS_BOAT_SLOT_SALVAGING_HOOK, 1, "sloop_hook", "objects/rs_props/rs_boat_sloop_hook/props", {}, NULL,
          { "objects/rs_props/rs_boat_sloop_hook_anchor/props", RS_BOAT_PART_SWING, { -79.64f, 41.75f, 55.44f },
            &sRsBoatSwingDeck } },
        { RS_BOAT_SLOT_WIND_CATCHER, 1, "sloop_catcher", "objects/rs_props/rs_boat_sloop_catcher/props",
          { { { 32.0f, 53.0f }, { 36.0f, 72.0f }, 28.0f } }, "objects/rs_props/rs_boat_sloop_catcher_active/props",
          { "objects/rs_props/rs_boat_sloop_catcher_mote/props", RS_BOAT_PART_SPIN, { 41.55f, 26.25f, 57.14f },
            NULL, 2 } },
        { RS_BOAT_SLOT_WIND_CATCHER, 2, "sloop_gale", "objects/rs_props/rs_boat_sloop_gale/props",
          { { { 29.0f, 56.0f }, { 36.0f, 72.0f }, 28.0f } }, "objects/rs_props/rs_boat_sloop_gale_active/props",
          { "objects/rs_props/rs_boat_sloop_gale_mote/props", RS_BOAT_PART_SPIN, { 41.55f, 26.25f, 57.14f },
            NULL, 2 } },
        { RS_BOAT_SLOT_CANNON, 1, "sloop_cannon", "objects/rs_props/rs_boat_sloop_cannon/props",
          { { { -64.0f, -24.0f }, { -43.0f, -3.0f }, 33.0f }, { { 24.0f, 64.0f }, { -83.0f, -43.0f }, 33.0f } } },
        { RS_BOAT_SLOT_CANNON, 7, "sloop_cannon_dragon", "objects/rs_props/rs_boat_sloop_cannon_dragon/props",
          { { { -64.0f, -24.0f }, { -43.0f, -3.0f }, 33.0f }, { { 24.0f, 64.0f }, { -83.0f, -43.0f }, 33.0f } } },
    },
    // raft
    {
        { RS_BOAT_SLOT_SALVAGING_HOOK, 1, "raft_hook", "objects/rs_props/rs_boat_raft_hook/props", {}, NULL,
          { "objects/rs_props/rs_boat_raft_hook_anchor/props", RS_BOAT_PART_SWING, { -37.36f, 33.19f, 37.25f },
            &sRsBoatSwingRaft } },
    },
};

// The kind's facility row `i` is drawn: its slot's fitted tier reaches it, and no later row of the slot's does.
static s32 RsBoat_FacilityShown(s32 kind, s32 i) {
    const RsBoatFacility* row = &sRsBoatFacilities[kind][i];
    const s32 tier = RsBoatFit_TierOf(kind, row->slot);
    s32 j;

    if (row->name == NULL || tier < row->fromTier) {
        return 0;
    }
    for (j = 0; j < RS_BOAT_MAX_FACILITIES && sRsBoatFacilities[kind][j].name != NULL; j++) {
        const RsBoatFacility* other = &sRsBoatFacilities[kind][j];

        if (other->slot == row->slot && other->fromTier > row->fromTier && tier >= other->fromTier) {
            return 0;
        }
    }
    return 1;
}

void RsBoat_FacilityNames(s32 kind, char* buf, size_t len) {
    size_t at = 0;
    s32 i;

    if (len == 0) {
        return;
    }
    buf[0] = '\0';
    for (i = 0; kind >= 0 && kind < RS_BOAT_KIND_COUNT && i < RS_BOAT_MAX_FACILITIES; i++) {
        const RsBoatFacility* row = &sRsBoatFacilities[kind][i];

        if (row->name == NULL || !RsBoat_FacilityShown(kind, i) || at + 1 >= len) {
            continue;
        }
        at += (size_t)snprintf(buf + at, len - at, "%s%s%s", at > 0 ? "," : "", row->name,
                               RsBoat_ModelList(RsBoat_FacilityList(kind, i)) != NULL ? "" : "?");
        at = MIN(at, len - 1);
    }
    if (at == 0) {
        snprintf(buf, len, "-");
    }
}

// The kind's wind catcher is active (#291): its cups and stored mote spinning, RS's active state, instead of RS's idle
// one with the mote hidden. Per kind and not saved: idle until the boat knows a state that makes it active (a stored
// mote, later), and `boat catcher` switches it for the agent loop.
static u8 sRsBoatCatcherActive[RS_BOAT_KIND_COUNT];

s32 RsBoat_CatcherActive(s32 kind) {
    return kind >= 0 && kind < RS_BOAT_KIND_COUNT && sRsBoatCatcherActive[kind];
}

void RsBoat_SetCatcherActive(s32 kind, s32 on) {
    if (kind >= 0 && kind < RS_BOAT_KIND_COUNT) {
        sRsBoatCatcherActive[kind] = on ? 1 : 0;
    }
}

// The list the kind's facility row `i` draws: its active list while the kind's catcher is active, else its own.
const char* RsBoat_FacilityList(s32 kind, s32 i) {
    const RsBoatFacility* row = &sRsBoatFacilities[kind][i];

    return row->activeList != NULL && RsBoat_CatcherActive(kind) ? row->activeList : row->list;
}

// Which pose a facility's flipbook copy draws now (#291): Rs_AnimProp's tick pick (RsAnimProp.c), on the same clock,
// so `staticbake clock` pins a boat's facilities as it pins a map's flipbooks, and `animprop pose` forces them too. A
// boat list is not the bake's, so the pose is picked here once a tick rather than by a flip head every frame; RS's
// frames on these hold 120 ms. A sequence that plays once (none on a boat yet) draws its rest pose.
static s32 RsBoat_FacilityPose(const ArchivePropsAnimCopy* copy) {
    const int32_t forced = RsAnimProp_ForcedPose();
    int64_t start = copy->startCycle;
    s32 k;

    if (forced == RS_ANIMPROP_FORCE_REST || !RsAnimProp_Loops(copy)) {
        return copy->poseCount;
    }
    if (forced >= 0) {
        return MIN(forced, copy->poseCount - 1);
    }
    for (k = 0; k < copy->startPose; k++) {
        start += copy->cycles[k];
    }
    return RsAnimProp_PoseAt(copy, (int64_t)floor(RsAnimProp_ClockSeconds() * 50.0) + start);
}

void RsBoat_FacilityPoses(const RsBoat* boat, char* buf, size_t len) {
    size_t at = 0;
    s32 i;
    s32 c;

    if (len == 0) {
        return;
    }
    buf[0] = '\0';
    for (i = 0; i < RS_BOAT_FACILITY_POSE_ROWS && at + 1 < len; i++) {
        for (c = 0; c < RS_BOAT_FACILITY_POSE_COPIES && boat->facilityPose[i][c] >= 0 && at + 1 < len; c++) {
            if (c == 0) {
                at += (size_t)snprintf(buf + at, len - at, "%s%s:%d", at > 0 ? "," : "",
                                       sRsBoatFacilities[boat->kind][i].name, (int)boat->facilityPose[i][c]);
            } else {
                at += (size_t)snprintf(buf + at, len - at, "/%d", (int)boat->facilityPose[i][c]);
            }
            at = MIN(at, len - 1);
        }
    }
    if (at == 0) {
        snprintf(buf, len, "-");
    }
}

// The row's moving part when it is drawn with `path` (#291): with its active list on a row that has one, else with its
// list. NULL for none.
static const RsBoatPart* RsBoat_FacilityPart(s32 kind, s32 i, const char* path) {
    const RsBoatFacility* row = &sRsBoatFacilities[kind][i];
    const char* with = row->activeList != NULL ? row->activeList : row->list;

    return row->part.list != NULL && path == with ? &row->part : NULL;
}

// Where a part is in its loop now, in client cycles (#291): Rs_AnimProp's clock as RsBoat_FacilityPose reads it,
// unfloored, and from its row's first flipbook copy's start when the row has one, so a mote turns with the swirl
// under it. A forced pose is that frame's middle; the rest pose, frame 0's.
static f64 RsBoat_PartCycles(const char* path) {
    const ArchivePropsAnimCopy* copy = RsBoat_AnimCopy(path, 0);
    const int32_t forced = RsAnimProp_ForcedPose();
    f64 start = 0.0;
    s32 k;

    if (forced == RS_ANIMPROP_FORCE_REST) {
        return RS_BOAT_PART_FRAME_CYCLES / 2.0;
    }
    if (forced >= 0) {
        return RS_BOAT_PART_FRAME_CYCLES * (forced + 0.5);
    }
    if (copy != NULL) {
        start = (f64)copy->startCycle;
        for (k = 0; k < copy->startPose; k++) {
            start += copy->cycles[k];
        }
    }
    return fmod(RsAnimProp_ClockSeconds() * 50.0 + start, RS_BOAT_PART_LOOP_CYCLES);
}

// The part's turn about its pivot at `cycles` (#291), applied to the current matrix: the list's space in, turned out.
static void RsBoat_PartTurn(const RsBoatPart* part, f64 cycles) {
    Matrix_Translate(part->pivot[0], part->pivot[1], part->pivot[2], MTXMODE_APPLY);
    if (part->motion == RS_BOAT_PART_SPIN) {
        // Frame k's middle (cycle 6k + 3) is frame 0's mote turned k * 22.5 degrees, so the list's frame is turned on
        // from there.
        Matrix_Translate(0.0f, RS_BOAT_MOTE_LIFT, 0.0f, MTXMODE_APPLY);
        Matrix_RotateY((f32)((cycles - RS_BOAT_PART_FRAME_CYCLES * (part->frame + 0.5)) *
                             (2.0 * M_PI / RS_BOAT_PART_LOOP_CYCLES)),
                       MTXMODE_APPLY);
    } else if (part->motion == RS_BOAT_PART_SWING) {
        const f32 phi = (f32)(cycles * (2.0 * M_PI / RS_BOAT_PART_LOOP_CYCLES));
        const RsBoatPartSwing* w = part->swing;

        Matrix_RotateZ(DEG_TO_RAD(w->z[0] + w->z[1] * cosf(phi) + w->z[2] * sinf(phi)), MTXMODE_APPLY);
        Matrix_RotateX(DEG_TO_RAD(w->x[0] + w->x[1] * cosf(phi) + w->x[2] * sinf(phi)), MTXMODE_APPLY);
    }
    Matrix_Translate(-part->pivot[0], -part->pivot[1], -part->pivot[2], MTXMODE_APPLY);
}

void RsBoat_FacilityParts(const RsBoat* boat, char* buf, size_t len) {
    size_t at = 0;
    s32 i;

    if (len == 0) {
        return;
    }
    buf[0] = '\0';
    for (i = 0; i < RS_BOAT_FACILITY_POSE_ROWS && at + 1 < len; i++) {
        if (boat->facilityPart[i] >= 0.0f) {
            at += (size_t)snprintf(buf + at, len - at, "%s%s:%.1f", at > 0 ? "," : "",
                                   sRsBoatFacilities[boat->kind][i].name, boat->facilityPart[i]);
            at = MIN(at, len - 1);
        }
    }
    if (at == 0) {
        snprintf(buf, len, "-");
    }
}

static s32 RsBoat_NumStations(const RsBoatKind* kind) {
    s32 n = 0;

    while (n < RS_BOAT_MAX_STATIONS && kind->stations[n].outerHw > 0.0f) {
        n++;
    }
    return n;
}

static f32 RsBoat_DeckY(const RsBoat* boat) {
    return sRsBoatKinds[boat->kind].deckY;
}

f32 RsBoat_TopSpeed(const RsBoat* boat) {
    const RsBoatKind* kind = &sRsBoatKinds[boat->kind];
    const f32 override = RsBoat_Tune(RS_BOAT_TUNE_FORWARD);
    RsBoatFitStats fit;
    f32 top;

    if (override > 0.0f) {
        top = override;
    } else {
        RsBoatFit_Stats(boat->kind, &fit);
        top = fit.topSpeed > 0.0f ? fit.topSpeed : kind->topSpeed;
    }
    // The modifiers (#285): a hazard's share, then a burst over the cap. Never below a crawl, so a share is a slowdown,
    // not a stop, and the turn rate's divisions stay sound.
    return MAX(top * boat->speedMod.share + boat->speedMod.burst, 1.0f);
}

// The turn rate at full tiller for a boat moving at `speed`, binang a tick. From the kind's rest rate it rises with
// speed to (rest + at speed) at its default top speed, and in step with any faster top speed beyond that (an upgrade,
// or `fwd`), so a faster boat draws the same full-speed circle rather than a wider one: an upgrade the player cannot
// undo never handles worse. The owner's tuning, 2026-10-25 (the upgraded skiff felt right at 579 = 450 x 18 / 14).
static f32 RsBoat_TurnRate(const RsBoat* boat, f32 speed) {
    const RsBoatKind* kind = &sRsBoatKinds[boat->kind];
    const f32 top = RsBoat_TopSpeed(boat);
    const f32 rest = RsBoat_Tune(RS_BOAT_TUNE_TURN_STILL) > 0.0f ? RsBoat_Tune(RS_BOAT_TUNE_TURN_STILL)
                                                                 : kind->turnAtRest;
    const f32 atSpeed = RsBoat_Tune(RS_BOAT_TUNE_TURN_MOVING) > 0.0f ? RsBoat_Tune(RS_BOAT_TUNE_TURN_MOVING)
                                                                     : kind->turnAtSpeed;
    const f32 atTop = (rest + atSpeed) * top / kind->topSpeed;

    return rest + (atTop - rest) * MIN(fabsf(speed) / top, 1.0f);
}

const char* RsBoat_KindName(s32 kind) {
    return (kind >= 0 && kind < RS_BOAT_KIND_COUNT) ? sRsBoatKinds[kind].name : "?";
}

const char* RsBoat_KindListPath(s32 kind) {
    return (kind >= 0 && kind < RS_BOAT_KIND_COUNT) ? sRsBoatKinds[kind].list : NULL;
}

s32 RsBoat_KindByName(const char* name) {
    s32 i;

    for (i = 0; i < RS_BOAT_KIND_COUNT; i++) {
        if (strcmp(name, sRsBoatKinds[i].name) == 0) {
            return i;
        }
    }
    return -1;
}

// --- the hull: collision ------------------------------------------------------------------------
//
// Built from the stations at the first Init of each kind, so the normals are computed rather than typed. At each
// station, on each side, four vertices: the outer side's foot (under the water), the rail's outer and inner top,
// and the inner wall's foot on the deck. Between two stations, on each side, the outer side, the rail's top and
// the inner wall, and the deck between the inner feet; the stern and the bow are closed the same way across.
// No bottom, which nothing stands on and the camera never sees from inside. The rail is RS_BOAT_RAIL_THICK wide
// and Link can stand on it, which is how he climbs aboard from the water (RsBoat_SwimReach) and steps off again
// (RsBoat_ClimbDelay, RsBoat_SteppedOffBoat). Wider than the drawn rail on purpose: Player looks for the ledge 10
// past the plane of the wall Link pushes into, from either side. At 10 wide the probe lands on the rail's far edge
// and misses it (it found the deck from the water, the lake from the deck); at 14 it lands 4 inside the top from
// both sides.
#define RS_BOAT_RAIL_THICK 14.0f
// A collision triangle at least this thick at its narrowest, or it is left out (RsBoat_AddTri).
#define RS_BOAT_MIN_ALTITUDE 4.0f
// The stations' eight each, then a covered bow's: its grid's knots, and a foot (and at the ends a top) for each strip
// of its aft face; then a skinned stretch's skin and trim corners, eleven at each of its two stations. A skinned side
// is 26 triangles where the plain rail is 6. Then a post's eight corners, its four sides and top, and as many again
// for each fitted facility's box (#288).
#define RS_BOAT_MAX_VTX     (RS_BOAT_MAX_STATIONS * 8 + RS_BOAT_FOREDECK_ROWS * RS_BOAT_FOREDECK_COLS + RS_BOAT_FOREDECK_COLS + 4 + RS_BOAT_MAX_SKINNED * 22 + 8 + RS_BOAT_MAX_FACILITY_BOXES * RS_BOAT_FACILITY_BOX_VTX)
#define RS_BOAT_MAX_POLYS                             ((RS_BOAT_MAX_STATIONS - 1) * 14 + 12 +            (RS_BOAT_FOREDECK_ROWS - 1) * (RS_BOAT_FOREDECK_COLS - 1) * 2 + (RS_BOAT_FOREDECK_COLS + 1) * 2 + RS_BOAT_MAX_SKINNED * 20 + 10 + RS_BOAT_MAX_FACILITY_BOXES * RS_BOAT_FACILITY_BOX_POLYS)
// The shore probes: the floor's edge and the gunwale's edge at every station, both sides, and the stern's middle.
#define RS_BOAT_MAX_POINTS (RS_BOAT_MAX_STATIONS * 2 + 1)
#define RS_BOAT_BOX_VTX 24

// A shore probe, boat space: the point, and the unit direction straight in from the outline there, which is the way
// a push moves the hull when what the point meets has no direction of its own.
typedef struct RsBoatProbe {
    f32 x;
    f32 z;
    f32 inX;
    f32 inZ;
} RsBoatProbe;

typedef struct RsBoatHull {
    s32 built;
    f32 sternZ;
    f32 bowZ;
    f32 halfWidth; // the widest the gunwale is
    f32 helmZ;     // where Link stands to steer
    s16 rollAmp;   // the rock's angles, binang: RS_BOAT_ROLL_DIP and RS_BOAT_PITCH_DIP at this hull's size
    s16 pitchAmp;
    s32 numKeel;
    RsBoatProbe keel[RS_BOAT_MAX_POINTS]; // the floor's edge
    s32 numOuter;
    RsBoatProbe outer[RS_BOAT_MAX_POINTS]; // the gunwale's edge
    Vec3s vtx[RS_BOAT_MAX_VTX];
    s32 numVtx;
    CollisionPoly polys[RS_BOAT_MAX_POLYS];
    s32 numPolys;
    u8 interior[RS_BOAT_MAX_POLYS]; // the poly is an interior wall: the inner rail walls and the ends' inner walls
    u8 railTop[RS_BOAT_MAX_POLYS];  // the poly is a rail top (RsBoat_SmoothLinkOnDeck eases Link onto the drawn trim)
    s32 interiorHands;              // their surface is RS_BOAT_SURFACE_HANDS_RAIL now (RsBoat_SetInteriorClimb)
    s32 hullVtx;                    // the hull's own corners and triangles; the fitted facilities' boxes follow
    s32 hullPolys;
    s32 facilities;                 // which facility rows' boxes are in (bit i: row i), -1 before the first fit
    CollisionHeader col;
    // The placeholder boxes (the issue allows a box until the RS model lands): the hull, a tiller post at the
    // stern so the helm is findable, and a prow at the bow so the heading reads.
    Vtx hullBox[RS_BOAT_BOX_VTX];
    Vtx tillerBox[RS_BOAT_BOX_VTX];
    Vtx prowBox[RS_BOAT_BOX_VTX];
} RsBoatHull;

static RsBoatHull sHulls[RS_BOAT_KIND_COUNT];

#define RS_BOAT_SURFACE_PLAIN 0
#define RS_BOAT_SURFACE_HANDS_CLIMB 1
#define RS_BOAT_SURFACE_HANDS_RAIL 2
#define RS_BOAT_SURFACE_POST 3
static SurfaceType sHullSurface[4] = {
    // wood footsteps (material 9, the bridge planks); everything else zero: a plain floor
    { { 0, 9 } },
    // the same, with the hands-climb wall type (#179) in word 0's wall-type field (bits 21-25): a covered bow's aft
    // face, which Link climbs onto as onto a prop
    { { (u32)WALL_TYPE_HANDS_CLIMB << 21, 9 } },
    // the same again for the interior walls while `boat climb hands` is on: its own row only so the climb can tell
    // a rail from a covered bow and land Link further onto the rail (RsBoat_ClimbInset)
    { { (u32)WALL_TYPE_HANDS_CLIMB << 21, 9 } },
    // a plain wall again, for a post: its own row so the push count can tell it from a rail (RsBoat_CountRailPush)
    { { 0, 9 } },
};
// A poly's line-test flags (z_bgcheck.c's COLPOLY_IGNORE_*, not in a header). Link's rail over a skinned stretch
// lets arrows, seeds, the hookshot and the boomerang (RsBoat_ShotLineTest) pass; its skin is theirs alone, which Link
// and the camera pass (RsBoat_BuildSkinned).
#define RS_BOAT_POLY_SHOTS_PASS (1 << 2)
#define RS_BOAT_POLY_SHOTS_ONLY ((1 << 0) | (1 << 1))
// What the camera passes and everything else meets: a post (RsBoatPost).
#define RS_BOAT_POLY_CAMERA_PASS (1 << 0)
// The sloop's drawn side, the only kind with a skin (measured off its archive at boat z -149 to 81, #262; the same
// within a unit all along): a plank ~5 thick that flares outward as it rises, from 14 inside the gunwale's line at
// the deck to its trim, 5 wide and 5 deep on top. Insets from `outerHw`, at heights over the deck.
#define RS_BOAT_SKIN_ROWS 4
static const f32 sSkinY[RS_BOAT_SKIN_ROWS] = { 0.0f, 12.0f, 24.0f, 32.0f };
static const f32 sSkinOuter[RS_BOAT_SKIN_ROWS] = { 14.0f, 6.5f, 1.5f, 0.0f };
static const f32 sSkinInner[RS_BOAT_SKIN_ROWS] = { 18.0f, 11.5f, 6.5f, 5.0f };
// The trim's width: its inner face is the plank's at the top row.
#define RS_BOAT_SKIN_TRIM 5.0f
// An opening's sill (row 1, 12 over the deck) reaches further in than the plank, to the notch's drawn bottom.
#define RS_BOAT_SKIN_SILL_INNER 14.0f
// The camera reads the floor's camera data under Link, and dereferences the list without a null check
// (BgCheck_GetBgCamSettingImpl). CAM_SET_NONE is what makes it keep the scene's own setting.
static CamData sHullCamData[1] = { { CAM_SET_NONE, 0, NULL } };

s32 RsBoat_KindPolyCount(s32 kind) {
    return (kind >= 0 && kind < RS_BOAT_KIND_COUNT && sHulls[kind].built) ? sHulls[kind].numPolys : 0;
}

static void RsBoat_BuildHull(s32 kindId);

void RsBoat_KindCollisionMax(s32 kind, s32* polys, s32* vtx) {
    *polys = 0;
    *vtx = 0;
    if (kind < 0 || kind >= RS_BOAT_KIND_COUNT) {
        return;
    }
    if (!sHulls[kind].built) {
        RsBoat_BuildHull(kind);
    }
    *polys = sHulls[kind].hullPolys + RS_BOAT_MAX_FACILITY_BOXES * RS_BOAT_FACILITY_BOX_POLYS;
    *vtx = sHulls[kind].hullVtx + RS_BOAT_MAX_FACILITY_BOXES * RS_BOAT_FACILITY_BOX_VTX;
}

f32 RsBoat_KindHalfBeam(s32 kind) {
    f32 hw = 0.0f;
    s32 i;

    if (kind < 0 || kind >= RS_BOAT_KIND_COUNT) {
        return 0.0f;
    }
    for (i = 0; i < RsBoat_NumStations(&sRsBoatKinds[kind]); i++) {
        hw = MAX(hw, sRsBoatKinds[kind].stations[i].outerHw);
    }
    return hw;
}

f32 RsBoat_KindHalfLength(s32 kind) {
    s32 n;

    if (kind < 0 || kind >= RS_BOAT_KIND_COUNT) {
        return 0.0f;
    }
    n = RsBoat_NumStations(&sRsBoatKinds[kind]);
    return n > 0 ? (sRsBoatKinds[kind].stations[n - 1].z - sRsBoatKinds[kind].stations[0].z) * 0.5f : 0.0f;
}

// Once a kind (#293): every list RsBoat_Draw draws for it, each from the offset it is drawn at. The rudder turns about
// its pin, so its reach counts from there.
f32 RsBoat_KindReach(s32 kind) {
    static f32 sReach[RS_BOAT_KIND_COUNT];
    const RsBoatKind* k;
    f32 offset;
    f32 reach;
    s32 i;

    if (kind < 0 || kind >= RS_BOAT_KIND_COUNT) {
        return RS_BOAT_CULL_REACH_NO_MODEL;
    }
    if (sReach[kind] > 0.0f) { // 0 is "not read yet": every reach it stores, the fallback's too, is above 0
        return sReach[kind];
    }
    k = &sRsBoatKinds[kind];
    reach = RsVehicleDeck_ArchiveReach(k->list);
    if (reach <= 0.0f) {
        sReach[kind] = RS_BOAT_CULL_REACH_NO_MODEL;
        return sReach[kind];
    }
    offset = sqrtf(SQ(k->modelY) + SQ(k->modelZ));
    reach += offset;
    if (k->rudder.list != NULL) {
        reach = MAX(reach, sqrtf(SQ(k->rudder.pin[0]) + SQ(k->modelY + k->rudder.pin[1]) +
                                 SQ(k->modelZ + k->rudder.pin[2])) +
                               RsVehicleDeck_ArchiveReach(k->rudder.list));
    }
    for (i = 0; i < RS_BOAT_MAX_FACILITIES && sRsBoatFacilities[kind][i].name != NULL; i++) {
        if (sRsBoatFacilities[kind][i].list != NULL) {
            reach = MAX(reach, offset + RsVehicleDeck_ArchiveReach(sRsBoatFacilities[kind][i].list));
        }
        if (sRsBoatFacilities[kind][i].activeList != NULL) {
            reach = MAX(reach, offset + RsVehicleDeck_ArchiveReach(sRsBoatFacilities[kind][i].activeList));
        }
        // A moving part (#291) turns a few degrees about its pivot, or about its own vertical: its list stands for it.
        if (sRsBoatFacilities[kind][i].part.list != NULL) {
            reach = MAX(reach, offset + RsVehicleDeck_ArchiveReach(sRsBoatFacilities[kind][i].part.list));
        }
        // A flipbook copy's triangles are in its pose lists, not the list's own (#291): its rest pose stands for them.
        for (s32 l = 0; l < 2; l++) {
            const char* list = l == 0 ? sRsBoatFacilities[kind][i].list : sRsBoatFacilities[kind][i].activeList;
            const char* rest;

            for (s32 c = 0; list != NULL && (rest = RsBoat_AnimRestPath(list, c)) != NULL; c++) {
                reach = MAX(reach, offset + RsVehicleDeck_ArchiveReach(rest));
            }
        }
    }
    sReach[kind] = reach;
    return reach;
}

f32 RsBoat_KindDrawnHalfBeam(s32 kind) {
    static f32 sHalfWidth[RS_BOAT_KIND_COUNT];
    static s32 sRead[RS_BOAT_KIND_COUNT];
    const RsBoatKind* k;
    f32 hw;
    s32 i;

    if (kind < 0 || kind >= RS_BOAT_KIND_COUNT) {
        return 0.0f;
    }
    if (sRead[kind]) {
        return sHalfWidth[kind];
    }
    k = &sRsBoatKinds[kind];
    // Every list is in the kind's model space, centred on the keel line, so its own |x| is the boat's. The rudder
    // swings about its pin: its reach from there stands for every angle it turns to.
    hw = RsVehicleDeck_ArchiveHalfWidth(k->list);
    if (k->rudder.list != NULL) {
        hw = MAX(hw, fabsf(k->rudder.pin[0]) + RsVehicleDeck_ArchiveReach(k->rudder.list));
    }
    for (i = 0; i < RS_BOAT_MAX_FACILITIES && sRsBoatFacilities[kind][i].name != NULL; i++) {
        const RsBoatFacility* f = &sRsBoatFacilities[kind][i];

        if (f->list != NULL) {
            hw = MAX(hw, RsVehicleDeck_ArchiveHalfWidth(f->list));
        }
        if (f->activeList != NULL) {
            hw = MAX(hw, RsVehicleDeck_ArchiveHalfWidth(f->activeList));
        }
        if (f->part.list != NULL) {
            hw = MAX(hw, RsVehicleDeck_ArchiveHalfWidth(f->part.list));
        }
        for (s32 l = 0; l < 2; l++) {
            const char* list = l == 0 ? f->list : f->activeList;
            const char* rest;

            for (s32 c = 0; list != NULL && (rest = RsBoat_AnimRestPath(list, c)) != NULL; c++) {
                hw = MAX(hw, RsVehicleDeck_ArchiveHalfWidth(rest));
            }
        }
    }
    sHalfWidth[kind] = hw;
    sRead[kind] = 1;
    return hw;
}

s32 RsBoat_FacilityPolyCount(s32 kind) {
    return (kind >= 0 && kind < RS_BOAT_KIND_COUNT && sHulls[kind].built) ? sHulls[kind].numPolys - sHulls[kind].hullPolys
                                                                           : 0;
}

static void RsBoat_AddTri(RsBoatHull* hull, s32 a, s32 b, s32 c, f32 outX, f32 outY, f32 outZ) {
    CollisionPoly* poly = &hull->polys[hull->numPolys];
    Vec3s* va = &hull->vtx[a];
    Vec3s* vb = &hull->vtx[b];
    Vec3s* vc = &hull->vtx[c];
    f32 abx = (f32)(vb->x - va->x);
    f32 aby = (f32)(vb->y - va->y);
    f32 abz = (f32)(vb->z - va->z);
    f32 acx = (f32)(vc->x - va->x);
    f32 acy = (f32)(vc->y - va->y);
    f32 acz = (f32)(vc->z - va->z);
    // The engine's own convention, read off an exported scene: normal = (B - A) x (C - A).
    f32 nx = aby * acz - abz * acy;
    f32 ny = abz * acx - abx * acz;
    f32 nz = abx * acy - aby * acx;
    f32 len = sqrtf(nx * nx + ny * ny + nz * nz);

    // A sliver is left out. The engine moves the hull's collision into world space every tick and truncates each
    // vertex to whole units (DynaPoly_ExpandSRT), up to ~1.7 off in 3D; a triangle thinner than twice that can land
    // with no area, keep its unrotated normal and go in the wall list, where a flat one trips
    // BgCheck_SphVsDynaWallInBgActor's assert. The skiff's bow had them: the owner's crash on letting go of the helm.
    {
        f32 bcx = (f32)(vc->x - vb->x);
        f32 bcy = (f32)(vc->y - vb->y);
        f32 bcz = (f32)(vc->z - vb->z);
        f32 longest = MAX(MAX(sqrtf(abx * abx + aby * aby + abz * abz), sqrtf(acx * acx + acy * acy + acz * acz)),
                          sqrtf(bcx * bcx + bcy * bcy + bcz * bcz));

        if (longest < 0.5f || len / longest < RS_BOAT_MIN_ALTITUDE) {
            return;
        }
    }
    nx /= len;
    ny /= len;
    nz /= len;
    if (nx * outX + ny * outY + nz * outZ < 0.0f) {
        // wound the other way: swap B and C, which flips the normal
        s32 swap = b;

        b = c;
        c = swap;
        nx = -nx;
        ny = -ny;
        nz = -nz;
    }
    poly->type = 0;
    poly->flags_vIA = COLPOLY_VTX(a, 0);
    poly->flags_vIB = COLPOLY_VTX(b, 0);
    poly->vIC = COLPOLY_VTX_INDEX(c);
    poly->normal.x = COLPOLY_SNORMAL(nx);
    poly->normal.y = COLPOLY_SNORMAL(ny);
    poly->normal.z = COLPOLY_SNORMAL(nz);
    poly->dist = (s16)lroundf(-(nx * va->x + ny * va->y + nz * va->z));
    hull->numPolys++;
}

// (a, b, c), (a, c, d), each facing `out`.
static void RsBoat_AddQuad(RsBoatHull* hull, s32 a, s32 b, s32 c, s32 d, f32 outX, f32 outY, f32 outZ) {
    RsBoat_AddTri(hull, a, b, c, outX, outY, outZ);
    RsBoat_AddTri(hull, a, c, d, outX, outY, outZ);
}

// Station i's vertices: side 0 is +x (the hull's right, looking at the bow), side 1 is -x.
#define RS_BOAT_V_FOOT 0
#define RS_BOAT_V_TOP 1
#define RS_BOAT_V_INNER_TOP 2
#define RS_BOAT_V_DECK 3
#define RS_BOAT_V(i, side, k) ((i) * 8 + (side) * 4 + (k))

static void RsBoat_SetVtx(Vtx* v, s16 x, s16 y, s16 z, s8 nx, s8 ny, s8 nz);
static void RsBoat_BuildBox(Vtx* out, s16 x0, s16 y0, s16 z0, s16 x1, s16 y1, s16 z1);

static void RsBoat_AddProbe(RsBoatProbe* probes, s32* count, f32 x, f32 z, f32 inX, f32 inZ) {
    const f32 len = sqrtf(inX * inX + inZ * inZ);
    RsBoatProbe* probe = &probes[(*count)++];

    probe->x = x;
    probe->z = z;
    probe->inX = len > 0.001f ? inX / len : 0.0f;
    probe->inZ = len > 0.001f ? inZ / len : 0.0f;
}

// One station's probes on one outline (the floor's or the gunwale's, half-width `hw`, and `prevHw` / `nextHw` at the
// stations either side). Straight in from a side is across the outline's run from the station before to the one
// after; at the stern and the bow it also leans along the hull, so a bow that meets something head-on is pushed back
// rather than sideways. Where the outline narrows to nothing there is one point, on the centreline.
static void RsBoat_AddStationProbes(RsBoatProbe* probes, s32* count, f32 z, f32 hw, f32 prevHw, f32 nextHw, f32 run,
                                    f32 endIn) {
    if (hw < 3.0f) {
        RsBoat_AddProbe(probes, count, 0.0f, z, 0.0f, endIn);
        return;
    }
    RsBoat_AddProbe(probes, count, hw, z, -run, nextHw - prevHw + endIn * run);
    RsBoat_AddProbe(probes, count, -hw, z, run, nextHw - prevHw + endIn * run);
}

// The inner rail wall's half-width at a station: the rail is RS_BOAT_RAIL_THICK wide, or half the gunwale where the
// hull is narrower than two of it. Past a covered bow's last row, 0: the two rail tops meet, and the stem is solid
// across at rail height as drawn. Left open, it was a pit down to the deck under a climb onto the stem from the sea,
// which dropped Link back into the water (#262).
static f32 RsBoat_InnerHw(const RsBoatKind* kind, const RsBoatStation* st) {
    if (kind->foredeck.rows > 0 && st->z > kind->foredeck.rowZ[kind->foredeck.rows - 1]) {
        return 0.0f;
    }
    return MAX(st->outerHw - RS_BOAT_RAIL_THICK, st->outerHw * 0.5f);
}

// How far apart a covered bow's columns are.
static f32 RsBoat_ForedeckStep(const RsBoatForedeck* fd) {
    return fd->step > 0.0f ? fd->step : RS_BOAT_FOREDECK_STEP;
}

// The height of a covered bow's first row at x: between its knots, or the nearest knot's past the last one.
static f32 RsBoat_ForedeckRowTop(const RsBoatForedeck* fd, f32 x) {
    const f32 step = RsBoat_ForedeckStep(fd);
    const f32 x0 = -step * (RS_BOAT_FOREDECK_COLS / 2);
    const f32 at = (x - x0) / step;
    const s32 c = CLAMP((s32)floorf(at), 0, RS_BOAT_FOREDECK_COLS - 2);
    const f32 t = CLAMP(at - (f32)c, 0.0f, 1.0f);
    const s8 a = fd->top[0][c];
    const s8 b = fd->top[0][c + 1];

    if (a == RS_BOAT_FOREDECK_OUT) {
        return (f32)b;
    }
    if (b == RS_BOAT_FOREDECK_OUT) {
        return (f32)a;
    }
    return (f32)a + (f32)(b - a) * t;
}

// The covered bow: its top, a quad for each grid cell whose four knots are on the lid, and its aft face from the deck
// up to the first row, across between the inner rail walls in strips at the knots. The aft face carries the
// hands-climb wall type, so the climb onto it is a prop's (RsBoat_ClimbDelay). Outside the inner walls the top
// overhangs the rail top by a unit or two where the drawn lid slopes down to the trim. The deck under it stays;
// nothing reaches it. A knot within 5 of an inner wall is left out of the face, whose strip there would be a sliver
// (RS_BOAT_MIN_ALTITUDE).
static void RsBoat_BuildForedeck(RsBoatHull* hull, const RsBoatKind* kind) {
    const RsBoatForedeck* fd = &kind->foredeck;
    const s32 n = RsBoat_NumStations(kind);
    const f32 deck = kind->deckY;
    const f32 step = RsBoat_ForedeckStep(fd);
    const f32 x0 = -step * (RS_BOAT_FOREDECK_COLS / 2);
    const f32 z0 = fd->rowZ[0];
    s32 knot[RS_BOAT_FOREDECK_ROWS][RS_BOAT_FOREDECK_COLS];
    f32 innerHw = 0.0f;
    s32 prevFoot;
    s32 prevTop;
    s32 polys;
    s32 r;
    s32 c;

    for (r = 0; r < fd->rows; r++) {
        for (c = 0; c < RS_BOAT_FOREDECK_COLS; c++) {
            Vec3s* v = &hull->vtx[hull->numVtx];

            if (fd->top[r][c] == RS_BOAT_FOREDECK_OUT) {
                knot[r][c] = -1;
                continue;
            }
            v->x = (s16)lroundf(x0 + step * c);
            v->y = (s16)lroundf(deck + fd->top[r][c]);
            v->z = (s16)lroundf(fd->rowZ[r]);
            knot[r][c] = hull->numVtx++;
        }
    }
    for (r = 0; r + 1 < fd->rows; r++) {
        for (c = 0; c + 1 < RS_BOAT_FOREDECK_COLS; c++) {
            if (knot[r][c] >= 0 && knot[r][c + 1] >= 0 && knot[r + 1][c + 1] >= 0 && knot[r + 1][c] >= 0) {
                RsBoat_AddQuad(hull, knot[r][c], knot[r][c + 1], knot[r + 1][c + 1], knot[r + 1][c], 0.0f, 1.0f, 0.0f);
            }
        }
    }

    for (r = 0; r + 1 < n; r++) {
        const RsBoatStation* a = &kind->stations[r];
        const RsBoatStation* b = &kind->stations[r + 1];

        if (z0 >= a->z && z0 < b->z) {
            innerHw = RsBoat_InnerHw(kind, a) +
                      (RsBoat_InnerHw(kind, b) - RsBoat_InnerHw(kind, a)) * (z0 - a->z) / (b->z - a->z);
        }
    }
    if (innerHw <= 0.0f) {
        return;
    }
    polys = hull->numPolys;
    // From -x to +x: a foot on the deck and a top on the first row at each end and at each knot between.
    prevFoot = -1;
    prevTop = -1;
    for (c = -1; c <= RS_BOAT_FOREDECK_COLS; c++) {
        const f32 x = (c < 0) ? -innerHw : (c == RS_BOAT_FOREDECK_COLS) ? innerHw : x0 + step * c;
        const s32 end = (c < 0) || (c == RS_BOAT_FOREDECK_COLS);
        s32 foot;
        s32 top;

        if (!end && (fabsf(x) > innerHw - 5.0f || knot[0][c] < 0)) {
            continue;
        }
        foot = hull->numVtx++;
        hull->vtx[foot].x = (s16)lroundf(x);
        hull->vtx[foot].y = (s16)lroundf(deck);
        hull->vtx[foot].z = (s16)lroundf(z0);
        if (end) {
            top = hull->numVtx++;
            hull->vtx[top] = hull->vtx[foot];
            hull->vtx[top].y = (s16)lroundf(deck + RsBoat_ForedeckRowTop(fd, x));
        } else {
            top = knot[0][c];
        }
        if (prevFoot >= 0) {
            RsBoat_AddQuad(hull, prevFoot, foot, top, prevTop, 0.0f, 0.0f, -1.0f);
        }
        prevFoot = foot;
        prevTop = top;
    }
    for (r = polys; r < hull->numPolys; r++) {
        hull->polys[r].type = RS_BOAT_SURFACE_HANDS_CLIMB;
    }
}

// A rail opening on one side, from station i (whose `sill` is set) to the next (RsBoatStation): the outer side and the
// inner wall up to the sill, its top, then the lintel from `lintel` to the rail top (its outer face, the rail top, its
// inner face and its underside), and a jamb at each end facing into the hole. The two walls under the hole refuse the
// ledge climb, and are not interior walls: `boat climb hands` leaves them so.
// The polys from `first` on carry line-test flags (RS_BOAT_POLY_SHOTS_PASS, RS_BOAT_POLY_SHOTS_ONLY).
static void RsBoat_FlagLineTests(RsBoatHull* hull, s32 first, u32 flags) {
    for (; first < hull->numPolys; first++) {
        hull->polys[first].flags_vIA |= COLPOLY_VTX(0, flags);
    }
}

static void RsBoat_FlagPolys(u8* list, s32 first, s32 end) {
    for (; first < end; first++) {
        list[first] = 1;
    }
}

// A point `inset` in from the gunwale's line at station `st` (on the side `sx` is), at height `y`, at that station's z.
static s32 RsBoat_AddSidePoint(RsBoatHull* hull, const RsBoatStation* st, f32 sx, f32 inset, f32 y, s16 z) {
    const s32 v = hull->numVtx++;

    hull->vtx[v].x = (s16)lroundf(sx * (st->outerHw - inset));
    hull->vtx[v].y = (s16)lroundf(y);
    hull->vtx[v].z = z;
    return v;
}

// A skinned stretch of rail, one side, from station i to the next (#262), built twice over.
// - For Link it is the rail every plain stretch is: the outer wall, the inner wall and the rail top inside the trim,
//   all letting projectiles through (RS_BOAT_POLY_SHOTS_PASS), and the trim's top and outer face, which everything
//   meets. He climbs onto it as anywhere, and over an opening never into the hole.
// - For arrows and the hookshot it is the drawn plank: its outer and inner faces up the flare (sSkinOuter,
//   sSkinInner) to the trim, whose inner face closes it. Over an opening the plank stops at the sill, which reaches
//   in to the notch's bottom, the trim has an underside, and the posts' faces close both ends. All of this only they
//   meet (RS_BOAT_POLY_SHOTS_ONLY): it lies inside Link's rail but where the flare comes in past it, and the camera
//   keeps the rail it had.
// Heights over the deck; an opening's sill and lintel are the skin's rows 1 and 3 (12 and 32), as the sloop's are.
static void RsBoat_BuildSkinned(RsBoatHull* hull, const RsBoatKind* kind, s32 i, s32 side) {
    const f32 sx = side == 0 ? 1.0f : -1.0f;
    const s32 hole = kind->stations[i].sill > 0.0f;
    const f32 deck = kind->deckY;
    s32 outer[2][RS_BOAT_SKIN_ROWS];
    s32 inner[2][RS_BOAT_SKIN_ROWS];
    s32 foot[2];
    s32 trim[2];
    s32 sill[2];
    s32 first;
    s32 k;
    s32 r;

    for (k = 0; k < 2; k++) {
        const RsBoatStation* st = &kind->stations[i + k];
        const s16 z = hull->vtx[RS_BOAT_V(i + k, side, RS_BOAT_V_FOOT)].z;

        foot[k] = RsBoat_AddSidePoint(hull, st, sx, sSkinOuter[0], RS_BOAT_SIDE_FOOT_Y, z);
        for (r = 0; r < RS_BOAT_SKIN_ROWS; r++) {
            outer[k][r] = RsBoat_AddSidePoint(hull, st, sx, sSkinOuter[r], deck + sSkinY[r], z);
            inner[k][r] = RsBoat_AddSidePoint(hull, st, sx, sSkinInner[r], deck + sSkinY[r], z);
        }
        trim[k] = RsBoat_AddSidePoint(hull, st, sx, RS_BOAT_SKIN_TRIM, deck + st->railY, z);
        sill[k] = RsBoat_AddSidePoint(hull, st, sx, RS_BOAT_SKIN_SILL_INNER, deck + sSkinY[1], z);
    }

    // Link's rail.
    first = hull->numPolys;
    RsBoat_AddQuad(hull, RS_BOAT_V(i, side, RS_BOAT_V_FOOT), outer[0][3], outer[1][3],
                   RS_BOAT_V(i + 1, side, RS_BOAT_V_FOOT), sx, 0.0f, 0.0f);
    {
        const s32 wall = hull->numPolys;

        RsBoat_AddQuad(hull, RS_BOAT_V(i, side, RS_BOAT_V_INNER_TOP), RS_BOAT_V(i, side, RS_BOAT_V_DECK),
                       RS_BOAT_V(i + 1, side, RS_BOAT_V_DECK), RS_BOAT_V(i + 1, side, RS_BOAT_V_INNER_TOP), -sx, 0.0f,
                       0.0f);
        RsBoat_FlagPolys(hull->interior, wall, hull->numPolys);
    }
    {
        const s32 top = hull->numPolys;

        RsBoat_AddQuad(hull, RS_BOAT_V(i, side, RS_BOAT_V_INNER_TOP), trim[0], trim[1],
                       RS_BOAT_V(i + 1, side, RS_BOAT_V_INNER_TOP), 0.0f, 1.0f, 0.0f);
        RsBoat_FlagPolys(hull->railTop, top, hull->numPolys);
    }
    RsBoat_FlagLineTests(hull, first, RS_BOAT_POLY_SHOTS_PASS);

    // The trim's outer face and top, which everything meets.
    RsBoat_AddQuad(hull, outer[0][3], RS_BOAT_V(i, side, RS_BOAT_V_TOP), RS_BOAT_V(i + 1, side, RS_BOAT_V_TOP),
                   outer[1][3], sx, 0.0f, 0.0f);
    first = hull->numPolys;
    RsBoat_AddQuad(hull, trim[0], RS_BOAT_V(i, side, RS_BOAT_V_TOP), RS_BOAT_V(i + 1, side, RS_BOAT_V_TOP), trim[1], 0.0f,
                   1.0f, 0.0f);
    RsBoat_FlagPolys(hull->railTop, first, hull->numPolys);

    // The drawn plank, for projectiles alone: the trim's inner face, the side below the deck, then the flare's bands,
    // all of them on a plain stretch, the lowest over an opening, where the notch's inner face and sill take over.
    first = hull->numPolys;
    RsBoat_AddQuad(hull, inner[0][3], trim[0], trim[1], inner[1][3], -sx, 0.0f, 0.0f);
    RsBoat_AddQuad(hull, foot[0], outer[0][0], outer[1][0], foot[1], sx, 0.0f, 0.0f);
    for (r = 0; r + 1 < RS_BOAT_SKIN_ROWS && (!hole || r < 1); r++) {
        RsBoat_AddQuad(hull, outer[0][r], outer[0][r + 1], outer[1][r + 1], outer[1][r], sx, 0.0f, 0.0f);
        if (!hole) {
            RsBoat_AddQuad(hull, inner[0][r], inner[0][r + 1], inner[1][r + 1], inner[1][r], -sx, 0.0f, 0.0f);
        }
    }
    if (hole) {
        RsBoat_AddQuad(hull, inner[0][0], sill[0], sill[1], inner[1][0], -sx, 0.0f, 0.0f);
        RsBoat_AddQuad(hull, sill[0], outer[0][1], outer[1][1], sill[1], 0.0f, 1.0f, 0.0f);
        RsBoat_AddQuad(hull, inner[0][3], outer[0][3], outer[1][3], inner[1][3], 0.0f, -1.0f, 0.0f);
        // The posts' faces into the hole, sill to trim, across the plank.
        for (k = 0; k < 2; k++) {
            RsBoat_AddQuad(hull, inner[k][1], outer[k][1], outer[k][3], inner[k][3], 0.0f, 0.0f,
                           k == 0 ? 1.0f : -1.0f);
        }
    }
    RsBoat_FlagLineTests(hull, first, RS_BOAT_POLY_SHOTS_ONLY);
}

// A mast on an open deck (RsBoatPost), or a fitted facility's box (#288): its four sides from the deck up, and its
// top. Corners 0-3 on the deck, 4-7 over them, round the box from (x0, z0).
static void RsBoat_BuildPost(RsBoatHull* hull, const RsBoatKind* kind, const RsBoatPost* post) {
    const s32 v = hull->numVtx;
    const f32 cx = (post->x[0] + post->x[1]) * 0.5f;
    const f32 cz = (post->z[0] + post->z[1]) * 0.5f;
    const s32 first = hull->numPolys;
    s32 k;

    for (k = 0; k < 8; k++) {
        const s32 c = k % 4;

        hull->vtx[v + k].x = (s16)lroundf(post->x[(c == 1 || c == 2) ? 1 : 0]);
        hull->vtx[v + k].y = (s16)lroundf(kind->deckY + (k < 4 ? 0.0f : post->top));
        hull->vtx[v + k].z = (s16)lroundf(post->z[c >= 2 ? 1 : 0]);
    }
    hull->numVtx += 8;
    for (k = 0; k < 4; k++) {
        const s32 n = (k + 1) % 4;
        const Vec3s* a = &hull->vtx[v + k];
        const Vec3s* b = &hull->vtx[v + n];

        RsBoat_AddQuad(hull, v + k, v + n, v + 4 + n, v + 4 + k, (a->x + b->x) * 0.5f - cx, 0.0f,
                       (a->z + b->z) * 0.5f - cz);
    }
    RsBoat_AddQuad(hull, v + 4, v + 5, v + 6, v + 7, 0.0f, 1.0f, 0.0f);
    for (k = first; k < hull->numPolys; k++) {
        hull->polys[k].type = RS_BOAT_SURFACE_POST;
    }
    RsBoat_FlagLineTests(hull, first, RS_BOAT_POLY_CAMERA_PASS);
}

// The fitted facilities' boxes (#288), after the hull's own triangles: put back each time the kind's fit-out changes
// which rows are drawn, and 1 returned then. A box is a post's, which Link walks round and the camera passes, and here
// projectiles pass it too (RsBoatFacility). The engine copies a boat's collision into its dyna pool afresh only when
// the boat moved or the pool is marked stale (DynaPoly_ExpandSRT), so the caller marks it on a change: a boat held
// still would otherwise keep last tick's triangles, and every dyna after it would read the pool at the wrong place.
static s32 RsBoat_FitFacilityBoxes(s32 kindId) {
    const RsBoatKind* kind = &sRsBoatKinds[kindId];
    RsBoatHull* hull = &sHulls[kindId];
    CollisionHeader* col = &hull->col;
    s32 shown = 0;
    s32 first;
    s32 i;
    s32 b;

    for (i = 0; i < RS_BOAT_MAX_FACILITIES && sRsBoatFacilities[kindId][i].name != NULL; i++) {
        shown |= RsBoat_FacilityShown(kindId, i) << i;
    }
    if (shown == hull->facilities) {
        return 0;
    }
    hull->facilities = shown;
    hull->numVtx = hull->hullVtx;
    hull->numPolys = hull->hullPolys;
    for (i = 0; i < RS_BOAT_MAX_FACILITIES; i++) {
        for (b = 0; (shown & (1 << i)) && b < RS_BOAT_FACILITY_BOXES; b++) {
            const RsBoatPost* box = &sRsBoatFacilities[kindId][i].boxes[b];

            if (box->top > 0.0f && hull->numVtx + RS_BOAT_FACILITY_BOX_VTX <= RS_BOAT_MAX_VTX && hull->numPolys + RS_BOAT_FACILITY_BOX_POLYS <= RS_BOAT_MAX_POLYS) {
                first = hull->numPolys;
                RsBoat_BuildPost(hull, kind, box);
                RsBoat_FlagLineTests(hull, first, RS_BOAT_POLY_SHOTS_PASS);
            }
        }
    }
    for (i = hull->hullPolys; i < hull->numPolys; i++) {
        hull->interior[i] = 0;
        hull->railTop[i] = 0;
    }
    col->maxBounds.y = 0;
    for (i = 0; i < hull->numVtx; i++) {
        col->maxBounds.y = MAX(col->maxBounds.y, hull->vtx[i].y);
    }
    col->numVertices = (u32)hull->numVtx;
    col->numPolygons = (u32)hull->numPolys;
    return 1;
}

static void RsBoat_BuildHull(s32 kindId) {
    const RsBoatKind* kind = &sRsBoatKinds[kindId];
    RsBoatHull* hull = &sHulls[kindId];
    const s32 n = RsBoat_NumStations(kind);
    const f32 halfLength = (kind->stations[n - 1].z - kind->stations[0].z) * 0.5f;
    CollisionHeader* col = &hull->col;
    s32 first;
    s32 i;
    s32 side;
    s32 skinned = 0;

    hull->sternZ = kind->stations[0].z;
    hull->bowZ = kind->stations[n - 1].z;
    hull->helmZ = hull->sternZ + RS_BOAT_HELM_FROM_STERN;
    hull->halfWidth = 0.0f;
    hull->numKeel = 0;
    hull->numOuter = 0;
    hull->numPolys = 0;
    hull->numVtx = n * 8;
    hull->interiorHands = 0;
    memset(hull->interior, 0, sizeof(hull->interior));
    memset(hull->railTop, 0, sizeof(hull->railTop));

    for (i = 0; i < n; i++) {
        const RsBoatStation* st = &kind->stations[i];
        const f32 innerHw = RsBoat_InnerHw(kind, st);
        // The rail's inner edge steps in from the stern and the bow too, so the ends have a rail top of their own -
        // but never past the next station in: at the skiff's bow (112, the one before at 99) a full step crossed
        // it and folded the deck and rail top into slivers (RS_BOAT_MIN_ALTITUDE). 8 short, not 4: a 4-deep strip of
        // the raft's deck fell under the thinness limit and left a gap Link could drop through.
        const f32 innerZ = (i == 0)       ? MIN(st->z + RS_BOAT_RAIL_THICK, kind->stations[1].z - 8.0f)
                           : (i == n - 1) ? MAX(st->z - RS_BOAT_RAIL_THICK, kind->stations[n - 2].z + 8.0f)
                                          : st->z;
        const s16 railTop = (s16)lroundf(kind->deckY + st->railY);

        hull->halfWidth = MAX(hull->halfWidth, st->outerHw);
        for (side = 0; side < 2; side++) {
            const f32 sx = side == 0 ? 1.0f : -1.0f;
            Vec3s* v = &hull->vtx[RS_BOAT_V(i, side, 0)];

            v[RS_BOAT_V_FOOT].x = (s16)lroundf(sx * st->outerHw);
            v[RS_BOAT_V_FOOT].y = (s16)RS_BOAT_SIDE_FOOT_Y;
            v[RS_BOAT_V_FOOT].z = (s16)lroundf(st->z);
            v[RS_BOAT_V_TOP] = v[RS_BOAT_V_FOOT];
            v[RS_BOAT_V_TOP].y = railTop;
            v[RS_BOAT_V_INNER_TOP].x = (s16)lroundf(sx * innerHw);
            v[RS_BOAT_V_INNER_TOP].y = railTop;
            v[RS_BOAT_V_INNER_TOP].z = (s16)lroundf(innerZ);
            v[RS_BOAT_V_DECK] = v[RS_BOAT_V_INNER_TOP];
            v[RS_BOAT_V_DECK].y = (s16)lroundf(kind->deckY);
        }
    }
    for (i = 0; i < n; i++) {
        const RsBoatStation* st = &kind->stations[i];
        const RsBoatStation* prev = &kind->stations[MAX(i - 1, 0)];
        const RsBoatStation* next = &kind->stations[MIN(i + 1, n - 1)];
        // In from the stern is ahead and in from the bow is astern; the stations between have no end of their own.
        const f32 endIn = (i == 0) ? 1.0f : (i == n - 1) ? -1.0f : 0.0f;

        RsBoat_AddStationProbes(hull->keel, &hull->numKeel, st->z, st->floorHw, prev->floorHw, next->floorHw,
                                next->z - prev->z, endIn);
        RsBoat_AddStationProbes(hull->outer, &hull->numOuter, st->z, st->outerHw, prev->outerHw, next->outerHw,
                                next->z - prev->z, endIn);
    }
    // The stern is flat across: its middle is as far aft as its corners, and in from it is ahead.
    RsBoat_AddProbe(hull->keel, &hull->numKeel, 0.0f, hull->sternZ, 0.0f, 1.0f);
    RsBoat_AddProbe(hull->outer, &hull->numOuter, 0.0f, hull->sternZ, 0.0f, 1.0f);

    for (i = 0; i + 1 < n; i++) {
        for (side = 0; side < 2; side++) {
            const f32 sx = side == 0 ? 1.0f : -1.0f;

            if ((kind->stations[i].skin || kind->stations[i].sill > 0.0f) && skinned < RS_BOAT_MAX_SKINNED) {
                RsBoat_BuildSkinned(hull, kind, i, side);
                skinned++;
                continue;
            }
            RsBoat_AddQuad(hull, RS_BOAT_V(i, side, RS_BOAT_V_FOOT), RS_BOAT_V(i, side, RS_BOAT_V_TOP),
                           RS_BOAT_V(i + 1, side, RS_BOAT_V_TOP), RS_BOAT_V(i + 1, side, RS_BOAT_V_FOOT), sx, 0.0f,
                           0.0f);
            first = hull->numPolys;
            RsBoat_AddQuad(hull, RS_BOAT_V(i, side, RS_BOAT_V_TOP), RS_BOAT_V(i, side, RS_BOAT_V_INNER_TOP),
                           RS_BOAT_V(i + 1, side, RS_BOAT_V_INNER_TOP), RS_BOAT_V(i + 1, side, RS_BOAT_V_TOP), 0.0f,
                           1.0f, 0.0f);
            for (; first < hull->numPolys; first++) {
                hull->railTop[first] = 1;
            }
            first = hull->numPolys;
            RsBoat_AddQuad(hull, RS_BOAT_V(i, side, RS_BOAT_V_INNER_TOP), RS_BOAT_V(i, side, RS_BOAT_V_DECK),
                           RS_BOAT_V(i + 1, side, RS_BOAT_V_DECK), RS_BOAT_V(i + 1, side, RS_BOAT_V_INNER_TOP), -sx,
                           0.0f, 0.0f);
            for (; first < hull->numPolys; first++) {
                hull->interior[first] = 1;
            }
        }
        RsBoat_AddQuad(hull, RS_BOAT_V(i, 0, RS_BOAT_V_DECK), RS_BOAT_V(i, 1, RS_BOAT_V_DECK),
                       RS_BOAT_V(i + 1, 1, RS_BOAT_V_DECK), RS_BOAT_V(i + 1, 0, RS_BOAT_V_DECK), 0.0f, 1.0f, 0.0f);
    }
    // The stern (station 0, facing -z) and the bow (the last, facing +z), closed across.
    for (side = 0; side < 2; side++) {
        const s32 at = side == 0 ? 0 : n - 1;
        const f32 sz = side == 0 ? -1.0f : 1.0f;

        RsBoat_AddQuad(hull, RS_BOAT_V(at, 0, RS_BOAT_V_FOOT), RS_BOAT_V(at, 0, RS_BOAT_V_TOP),
                       RS_BOAT_V(at, 1, RS_BOAT_V_TOP), RS_BOAT_V(at, 1, RS_BOAT_V_FOOT), 0.0f, 0.0f, sz);
        RsBoat_AddQuad(hull, RS_BOAT_V(at, 0, RS_BOAT_V_TOP), RS_BOAT_V(at, 1, RS_BOAT_V_TOP),
                       RS_BOAT_V(at, 1, RS_BOAT_V_INNER_TOP), RS_BOAT_V(at, 0, RS_BOAT_V_INNER_TOP), 0.0f, 1.0f,
                       0.0f);
        first = hull->numPolys;
        RsBoat_AddQuad(hull, RS_BOAT_V(at, 0, RS_BOAT_V_INNER_TOP), RS_BOAT_V(at, 1, RS_BOAT_V_INNER_TOP),
                       RS_BOAT_V(at, 1, RS_BOAT_V_DECK), RS_BOAT_V(at, 0, RS_BOAT_V_DECK), 0.0f, 0.0f, -sz);
        for (; first < hull->numPolys; first++) {
            hull->interior[first] = 1;
        }
    }
    if (kind->foredeck.rows > 0) {
        RsBoat_BuildForedeck(hull, kind);
    }
    if (kind->post.top > 0.0f) {
        RsBoat_BuildPost(hull, kind, &kind->post);
    }
    hull->hullVtx = hull->numVtx;
    hull->hullPolys = hull->numPolys;
    hull->facilities = -1;

    col->minBounds.x = (s16)-lroundf(hull->halfWidth);
    col->minBounds.y = (s16)RS_BOAT_SIDE_FOOT_Y;
    col->minBounds.z = (s16)lroundf(hull->sternZ);
    col->maxBounds.x = (s16)lroundf(hull->halfWidth);
    col->maxBounds.z = (s16)lroundf(hull->bowZ);
    col->vtxList = hull->vtx;
    col->polyList = hull->polys;
    col->surfaceTypeList = sHullSurface;
    col->cameraDataList = sHullCamData;
    col->numWaterBoxes = 0;
    col->waterBoxes = NULL;
    col->cameraDataListLen = (size_t)ARRAY_COUNT(sHullCamData);
    // the counts and the top, with whatever the fit-out has on its hotspots
    (void)RsBoat_FitFacilityBoxes(kindId);

    hull->rollAmp = (s16)(atan2f(RS_BOAT_ROLL_DIP, hull->halfWidth) * (32768.0f / (f32)M_PI));
    hull->pitchAmp = (s16)(atan2f(RS_BOAT_PITCH_DIP, halfLength) * (32768.0f / (f32)M_PI));

    {
        const s16 w = (s16)lroundf(hull->halfWidth);
        const s16 stern = (s16)lroundf(hull->sternZ);
        const s16 bow = (s16)lroundf(hull->bowZ);
        const s16 deck = (s16)lroundf(kind->deckY);

        RsBoat_BuildBox(hull->hullBox, (s16)-w, (s16)RS_BOAT_KEEL_Y, stern, w, deck, bow);
        // the tiller post: just inboard of the stern, behind where Link stands to steer, and low, because the
        // camera sits behind Link at the helm and a tall post fills the frame. Not on the stern itself: its back
        // face on the transom's z-fought with it.
        RsBoat_BuildBox(hull->tillerBox, -4, deck, (s16)(stern + 8), 4, (s16)(deck + 16), (s16)(stern + 14));
        // the prow: a low fin along the bow's last stretch
        RsBoat_BuildBox(hull->prowBox, -5, deck, (s16)(bow - 40), 5, (s16)(deck + 14), bow);
    }
    hull->built = 1;
}

// The interior walls' climb (#262, the owner's pick after a trial): `boat climb hands`, the default, gives the inner
// rail walls and the ends' inner walls the hands-climb surface, so Link climbs onto the rail from the deck as onto a
// prop rather than hopping; `hop` puts the plain one back. Every boat of the kind shares the header, and the dyna pool copies each poly from it
// whenever the hull moves, which the bob does every tick.
static void RsBoat_SetInteriorClimb(RsBoatHull* hull, s32 hands) {
    s32 i;

    for (i = 0; i < hull->numPolys; i++) {
        if (hull->interior[i]) {
            hull->polys[i].type = hands ? RS_BOAT_SURFACE_HANDS_RAIL : RS_BOAT_SURFACE_PLAIN;
        }
    }
    hull->interiorHands = hands;
}

// --- the hull: drawing --------------------------------------------------------------------------
//
// The placeholder boxes are lit by the scene's lights through per-face normals; colour is the primitive colour,
// one per part.
static void RsBoat_SetVtx(Vtx* v, s16 x, s16 y, s16 z, s8 nx, s8 ny, s8 nz) {
    v->n.ob[0] = x;
    v->n.ob[1] = y;
    v->n.ob[2] = z;
    v->n.flag = 0;
    v->n.tc[0] = 0;
    v->n.tc[1] = 0;
    v->n.n[0] = nx;
    v->n.n[1] = ny;
    v->n.n[2] = nz;
    v->n.a = 255;
}

// Six faces of four vertices, in the order the draw expects: top, bottom, +x, -x, +z, -z. Each face's four
// run round its edge, so (0,1,2),(0,2,3) covers it. Back-face culling is off for these, so the winding is free.
static void RsBoat_BuildBox(Vtx* out, s16 x0, s16 y0, s16 z0, s16 x1, s16 y1, s16 z1) {
    RsBoat_SetVtx(&out[0], x0, y1, z0, 0, 127, 0);
    RsBoat_SetVtx(&out[1], x1, y1, z0, 0, 127, 0);
    RsBoat_SetVtx(&out[2], x1, y1, z1, 0, 127, 0);
    RsBoat_SetVtx(&out[3], x0, y1, z1, 0, 127, 0);
    RsBoat_SetVtx(&out[4], x0, y0, z0, 0, -127, 0);
    RsBoat_SetVtx(&out[5], x1, y0, z0, 0, -127, 0);
    RsBoat_SetVtx(&out[6], x1, y0, z1, 0, -127, 0);
    RsBoat_SetVtx(&out[7], x0, y0, z1, 0, -127, 0);
    RsBoat_SetVtx(&out[8], x1, y0, z0, 127, 0, 0);
    RsBoat_SetVtx(&out[9], x1, y1, z0, 127, 0, 0);
    RsBoat_SetVtx(&out[10], x1, y1, z1, 127, 0, 0);
    RsBoat_SetVtx(&out[11], x1, y0, z1, 127, 0, 0);
    RsBoat_SetVtx(&out[12], x0, y0, z0, -127, 0, 0);
    RsBoat_SetVtx(&out[13], x0, y1, z0, -127, 0, 0);
    RsBoat_SetVtx(&out[14], x0, y1, z1, -127, 0, 0);
    RsBoat_SetVtx(&out[15], x0, y0, z1, -127, 0, 0);
    RsBoat_SetVtx(&out[16], x0, y0, z1, 0, 0, 127);
    RsBoat_SetVtx(&out[17], x1, y0, z1, 0, 0, 127);
    RsBoat_SetVtx(&out[18], x1, y1, z1, 0, 0, 127);
    RsBoat_SetVtx(&out[19], x0, y1, z1, 0, 0, 127);
    RsBoat_SetVtx(&out[20], x0, y0, z0, 0, 0, -127);
    RsBoat_SetVtx(&out[21], x1, y0, z0, 0, 0, -127);
    RsBoat_SetVtx(&out[22], x1, y1, z0, 0, 0, -127);
    RsBoat_SetVtx(&out[23], x0, y1, z0, 0, 0, -127);
}

// --- markers ------------------------------------------------------------------------------------

static void RsBoat_Mark(RsBoat* this, const char* event) {
    char line[200];

    snprintf(line, sizeof(line), "rs_boat event=%s x=%d y=%d z=%d yaw=%d speed=%d helm=%d blocked=%s surface=%d kind=%s owned=%d",
             event, (int)lroundf(this->dyna.actor.world.pos.x), (int)lroundf(this->dyna.actor.world.pos.y),
             (int)lroundf(this->dyna.actor.world.pos.z), (int)(u16)this->dyna.actor.shape.rot.y,
             (int)lroundf(this->speed * 100.0f), this->helm, RsBoat_BlockName(this->blocked),
             (int)lroundf(this->surfaceY), RsBoat_KindName(this->kind), this->owned);
    RsAgent_Marker(line);
}

const char* RsBoat_BlockName(s32 block) {
    switch (block) {
        case RS_BOAT_BLOCK_NO_WATER:
            return "no_water";
        case RS_BOAT_BLOCK_SHALLOW:
            return "shallow";
        case RS_BOAT_BLOCK_WALL:
            return "wall";
        case RS_BOAT_BLOCK_HEADROOM:
            return "headroom";
        default:
            return "none";
    }
}

// --- geometry helpers ---------------------------------------------------------------------------

// A point on the hull, in world space, for a hull at (x, z) turned to `yaw`. Local +z is the bow.
static void RsBoat_LocalToWorld(f32 x, f32 z, s16 yaw, f32 lx, f32 lz, f32* outX, f32* outZ) {
    f32 s = Math_SinS(yaw);
    f32 c = Math_CosS(yaw);

    *outX = x + lx * c + lz * s;
    *outZ = z - lx * s + lz * c;
}

void RsBoat_HelmPos(const RsBoat* boat, Vec3f* out) {
    RsBoat_LocalToWorld(boat->dyna.actor.world.pos.x, boat->dyna.actor.world.pos.z, boat->dyna.actor.shape.rot.y,
                        0.0f, sHulls[boat->kind].helmZ, &out->x, &out->z);
    out->y = boat->dyna.actor.world.pos.y + RsBoat_DeckY(boat);
}

// A waterbox's surface is open water at (x, z) unless it is buried: Lake Hylia, drained, lowers its main box
// under the lakebed rather than switching it off (Bg_Spot06_Objects), and a boat on that box sails under the
// map. Looking straight up from the surface, ground over a buried box is met from BELOW, as the underside of
// an up-facing floor; open water meets sky, or a ceiling (a bridge's underside), first. A raycast down from a
// fixed height cannot tell the two apart: start it low and it begins inside a high bank, start it high and a
// bridge reads as ground. `skip` is the boat's own collision, which sits over the water by design.
#define RS_BOAT_BURIED_LOOK 4000.0f

static s32 RsBoat_SurfaceIsOpen(PlayState* play, f32 x, f32 z, f32 surface, Actor* skip) {
    Vec3f from;
    Vec3f to;
    Vec3f hit;
    CollisionPoly* poly = NULL;
    s32 bgId = BGCHECK_SCENE;

    from.x = x;
    from.y = surface + 1.0f;
    from.z = z;
    to = from;
    to.y = surface + RS_BOAT_BURIED_LOOK;
    if (!BgCheck_EntityLineTest2(&play->colCtx, &from, &to, &hit, &poly, false, true, true, false, &bgId, skip)) {
        return 1;
    }
    // Any boat's deck over the water is not ground burying it: `boat kind` puts a new boat where the old one is still
    // in the collision this tick, and the old deck read as ground and refused the spawn.
    if (bgId != BGCHECK_SCENE) {
        // Asked of the collision itself, so a boat killed this tick (its update already cleared) still counts.
        DynaPolyActor* owner = DynaPoly_GetActor(&play->colCtx, bgId);

        if (owner != NULL && owner->actor.id == ACTOR_RS_BOAT) {
            return 1;
        }
    }
    return poly == NULL || COLPOLY_GET_NORMAL(poly->normal.y) < 0.0f;
}

// The surface at (x, z) as RsBoat_SurfaceAt finds it, and which box it is (-1: none, or Zora's Domain's own).
static s32 RsBoat_SurfaceBox(PlayState* play, f32 x, f32 z, f32* outY, Actor* skip, s32* outBox) {
    CollisionHeader* header = play->colCtx.colHeader;
    s32 found = 0;
    f32 best = 0.0f;
    u32 i;

    *outBox = -1;
    if (play->sceneNum == SCENE_ZORAS_DOMAIN) {
        // Zora's Domain has a waterbox of its own outside the list (WaterBox_GetSurface1); no boat goes there.
        WaterBox* box = NULL;
        f32 y = *outY;

        if (WaterBox_GetSurface1(play, &play->colCtx, x, z, &y, &box) && box != NULL) {
            *outY = y;
            return 1;
        }
        return 0;
    }
    // WaterBox_GetSurfaceImpl's own filters (its room, not switched off, strictly inside), but every box that
    // passes is a candidate rather than only the first: the highest open one wins.
    if (header->numWaterBoxes == 0 || header->waterBoxes == PHYSICAL_TO_VIRTUAL(gSegments[0])) {
        return 0;
    }
    for (i = 0; i < header->numWaterBoxes; i++) {
        WaterBox* box = &header->waterBoxes[i];
        u32 room = (box->properties >> 13) & 0x3F;
        f32 surface = (f32)box->ySurface;

        if ((room != (u32)play->roomCtx.curRoom.num && room != 0x3F) || (box->properties & 0x80000) != 0) {
            continue;
        }
        if (!(box->xMin < x && x < box->xMin + box->xLength && box->zMin < z && z < box->zMin + box->zLength)) {
            continue;
        }
        if ((!found || surface > best) && RsBoat_SurfaceIsOpen(play, x, z, surface, skip)) {
            best = surface;
            found = 1;
            *outBox = (s32)i;
        }
    }
    if (found) {
        *outY = best;
    }
    return found;
}

s32 RsBoat_SurfaceAt(PlayState* play, f32 x, f32 z, f32* outY, Actor* skip) {
    s32 box;

    return RsBoat_SurfaceBox(play, x, z, outY, skip, &box);
}

// A hull point is on the boat's own water: inside the box under the hull's centre (the cheap case, nearly every
// point every tick), or over another open box at the same height. Ground over the water inside the box - a bank
// overhanging it, a dock - is the floor test's to find, not this one's.
// (x, z) is inside the box the boat floats in, still switched on: once afloat in a box, the whole of it is water.
// The buried test (RsBoat_SurfaceIsOpen) only picks a box to start in - by Lake Hylia's west wall it looks up at a
// cliff's ground overhanging deep water, calls the water buried, and the boat sank to the lakebed.
static s32 RsBoat_InOwnBox(const RsBoat* this, PlayState* play, f32 x, f32 z) {
    CollisionHeader* header = play->colCtx.colHeader;
    WaterBox* own;

    if (this->waterBox < 0 || (u32)this->waterBox >= header->numWaterBoxes) {
        return 0;
    }
    own = &header->waterBoxes[this->waterBox];
    return (own->properties & 0x80000) == 0 && own->xMin < x && x < own->xMin + own->xLength && own->zMin < z &&
           z < own->zMin + own->zLength;
}

static s32 RsBoat_WaterAt(RsBoat* this, PlayState* play, f32 x, f32 z) {
    f32 y = this->surfaceY;
    s32 box;

    if (RsBoat_InOwnBox(this, play, x, z)) {
        return 1;
    }
    return RsBoat_SurfaceBox(play, x, z, &y, &this->dyna.actor, &box) &&
           fabsf(y - this->surfaceY) <= RS_BOAT_SURFACE_TOLERANCE;
}

// --- the shore ----------------------------------------------------------------------------------
//
// A hull pose is measured, not just passed or failed: every outline point in trouble says how far the hull must
// move to clear it, and which way. The deepest one is what a push follows; the sum is what "no deeper in trouble
// than before" compares.
typedef struct RsBoatContact {
    s32 reason; // RsBoatBlock of the deepest trouble, NONE when the pose fits
    f32 depth;  // how far the hull must move to clear it, world units
    f32 pushX;  // the unit direction that clears it
    f32 pushZ;
    f32 total; // every point's depth, summed
} RsBoatContact;

// While `boat contact` asks, every point in trouble is written here as it is noted (RsBoat_ContactReport).
static char* sContactReport = NULL;
static size_t sContactReportSize = 0;

static void RsBoat_Note(RsBoatContact* c, s32 reason, f32 depth, f32 dirX, f32 dirZ) {
    const f32 len = sqrtf(dirX * dirX + dirZ * dirZ);

    if (sContactReport != NULL) {
        size_t used = strlen(sContactReport);

        if (used + 1 < sContactReportSize) {
            snprintf(sContactReport + used, sContactReportSize - used, " %s:%d@%d,%d", RsBoat_BlockName(reason),
                     (int)lroundf(depth), (int)lroundf(dirX * 100.0f / MAX(len, 0.001f)),
                     (int)lroundf(dirZ * 100.0f / MAX(len, 0.001f)));
        }
    }
    c->total += depth;
    if (c->reason != RS_BOAT_BLOCK_NONE && depth <= c->depth) {
        return;
    }
    c->reason = reason;
    c->depth = depth;
    c->pushX = len > 0.001f ? dirX / len : 0.0f;
    c->pushZ = len > 0.001f ? dirZ / len : 0.0f;
}

// Ground `rise` too high under a point. On a slope its normal leans away from the land, so its level part points
// down the slope, and the run that lowers the ground by `rise` is rise * ny / |n.xz|. Flat ground (a dock, a
// shelf, a bank's top) has no downhill: the hull steps straight in from the point, (inX, inZ).
static void RsBoat_NoteGround(RsBoatContact* c, s32 reason, f32 rise, const CollisionPoly* poly, f32 inX,
                              f32 inZ) {
    f32 nx = 0.0f;
    f32 ny = 1.0f;
    f32 nz = 0.0f;
    f32 flat;

    if (poly != NULL) {
        nx = COLPOLY_GET_NORMAL(poly->normal.x);
        ny = COLPOLY_GET_NORMAL(poly->normal.y);
        nz = COLPOLY_GET_NORMAL(poly->normal.z);
    }
    flat = sqrtf(nx * nx + nz * nz);
    if (flat > 0.2f && ny > 0.1f) {
        RsBoat_Note(c, reason, CLAMP(rise * ny / flat, 1.0f, RS_BOAT_PUSH_MAX), nx, nz);
    } else {
        RsBoat_Note(c, reason, CLAMP(rise, 1.0f, RS_BOAT_STEP_OUT), inX, inZ);
    }
}

// A wall between the hull's centre (cx, cz) and an outline point: the point is behind it by its distance along
// the wall's normal, turned to face the centre's side (a line test meets a wall from either side). A wall with no
// level normal (a sloped ceiling's edge) is stepped straight in from, (inX, inZ).
static void RsBoat_NoteWall(RsBoatContact* c, Vec3f* hit, const CollisionPoly* poly, Vec3f* point, f32 cx, f32 cz,
                            f32 inX, f32 inZ) {
    f32 nx = 0.0f;
    f32 nz = 0.0f;
    f32 flat = 0.0f;

    if (poly != NULL) {
        nx = COLPOLY_GET_NORMAL(poly->normal.x);
        nz = COLPOLY_GET_NORMAL(poly->normal.z);
        flat = sqrtf(nx * nx + nz * nz);
    }
    if (flat < 0.2f) {
        RsBoat_Note(c, RS_BOAT_BLOCK_WALL, Math_Vec3f_DistXZ(hit, point) + 1.0f, inX, inZ);
        return;
    }
    nx /= flat;
    nz /= flat;
    if (nx * (cx - hit->x) + nz * (cz - hit->z) < 0.0f) {
        nx = -nx;
        nz = -nz;
    }
    RsBoat_Note(c, RS_BOAT_BLOCK_WALL, (hit->x - point->x) * nx + (hit->z - point->z) * nz + 1.0f, nx, nz);
}

// A hull at (x, z, yaw) on the boat's water. The floor's edge (the narrowest outline, where the hull sits on the
// water): over that water, over a floor deeper than the draft, with nothing lower than Link's head above the
// deck. The gunwale's edge (the widest): no ground rising into the side, and no wall between the centre and it,
// at the waterline or at Link's waist.
static void RsBoat_Evaluate(RsBoat* this, PlayState* play, f32 x, f32 z, s16 yaw, RsBoatContact* c) {
    const RsBoatHull* hull = &sHulls[this->kind];
    const f32 surface = this->surfaceY;
    const f32 deckY = RsBoat_DeckY(this);
    Actor* self = &this->dyna.actor;
    s32 i;

    c->reason = RS_BOAT_BLOCK_NONE;
    c->depth = 0.0f;
    c->pushX = 0.0f;
    c->pushZ = 0.0f;
    c->total = 0.0f;

    for (i = 0; i < hull->numKeel; i++) {
        Vec3f point;
        Vec3f from;
        Vec3f hit;
        CollisionPoly* poly = NULL;
        s32 bgId = BGCHECK_SCENE;
        f32 floorY;
        f32 inX;
        f32 inZ;

        RsBoat_LocalToWorld(x, z, yaw, hull->keel[i].x, hull->keel[i].z, &point.x, &point.z);
        RsBoat_LocalToWorld(0.0f, 0.0f, yaw, hull->keel[i].inX, hull->keel[i].inZ, &inX, &inZ);
        // Down from above Link's head on the deck, skipping the boat's own collision: a bank, a dock or a rock
        // above the water reads as a floor above the surface, which is shallower than any draft. Starting
        // lower missed a bank that rises steeply: the raycast began inside it and found the bed below.
        point.y = surface + deckY + RS_BOAT_HEADROOM;
        floorY = BgCheck_EntityRaycastFloor4(&play->colCtx, &poly, &bgId, self, &point);
        if (floorY > surface - RS_BOAT_DRAFT) {
            RsBoat_NoteGround(c, RS_BOAT_BLOCK_SHALLOW, floorY - (surface - RS_BOAT_DRAFT), poly, inX, inZ);
            continue;
        }
        if (!RsBoat_WaterAt(this, play, point.x, point.z)) {
            RsBoat_Note(c, RS_BOAT_BLOCK_NO_WATER, RS_BOAT_STEP_OUT, inX, inZ);
            continue;
        }
        // Straight up from the deck at the point: anything in the way is lower than Link's head.
        from = point;
        from.y = surface + deckY + 2.0f;
        if (BgCheck_EntityLineTest2(&play->colCtx, &from, &point, &hit, &poly, true, true, true, false, &bgId,
                                    self)) {
            RsBoat_Note(c, RS_BOAT_BLOCK_HEADROOM, RS_BOAT_STEP_OUT, inX, inZ);
        }
    }
    for (i = 0; i < hull->numOuter; i++) {
        Vec3f point;
        Vec3f center;
        Vec3f hit;
        CollisionPoly* poly = NULL;
        s32 bgId = BGCHECK_SCENE;
        f32 floorY;
        f32 inX;
        f32 inZ;

        RsBoat_LocalToWorld(x, z, yaw, hull->outer[i].x, hull->outer[i].z, &point.x, &point.z);
        RsBoat_LocalToWorld(0.0f, 0.0f, yaw, hull->outer[i].inX, hull->outer[i].inZ, &inX, &inZ);
        point.y = surface + deckY + RS_BOAT_HEADROOM;
        floorY = BgCheck_EntityRaycastFloor4(&play->colCtx, &poly, &bgId, self, &point);
        if (floorY > surface + deckY + RS_BOAT_SIDE_CLEAR) {
            RsBoat_NoteGround(c, RS_BOAT_BLOCK_SHALLOW, floorY - (surface + deckY + RS_BOAT_SIDE_CLEAR),
                              poly, inX, inZ);
            continue;
        }
        center.x = x;
        center.y = surface + RS_BOAT_PROBE_Y;
        center.z = z;
        point.y = center.y;
        if (BgCheck_EntityLineTest2(&play->colCtx, &center, &point, &hit, &poly, true, false, false, false, &bgId,
                                    self)) {
            RsBoat_NoteWall(c, &hit, poly, &point, x, z, inX, inZ);
            continue;
        }
        center.y = surface + deckY + RS_BOAT_WAIST_Y;
        point.y = center.y;
        if (BgCheck_EntityLineTest2(&play->colCtx, &center, &point, &hit, &poly, true, false, false, false, &bgId,
                                    self)) {
            RsBoat_NoteWall(c, &hit, poly, &point, x, z, inX, inZ);
        }
    }
}

// Pushes a hull at (*x, *z, yaw) out of the shore: up to RS_BOAT_PUSH_TRIES times, the deepest trouble's way,
// at most RS_BOAT_PUSH_MAX in all. 1 when it ends clear. Either way (*x, *z) is where it ended and `*total` how
// deep in trouble it still is there; `*first` is what the first push met (NONE when the pose fitted as it was).
static s32 RsBoat_Settle(RsBoat* this, PlayState* play, f32* x, f32* z, s16 yaw, s32* first, f32* total) {
    RsBoatContact c;
    f32 pushed = 0.0f;
    s32 tries;

    *first = RS_BOAT_BLOCK_NONE;
    for (tries = 0;; tries++) {
        f32 step;

        RsBoat_Evaluate(this, play, *x, *z, yaw, &c);
        *total = c.total;
        if (c.reason == RS_BOAT_BLOCK_NONE) {
            return 1;
        }
        if (tries == 0) {
            *first = c.reason;
        }
        if (tries == RS_BOAT_PUSH_TRIES || pushed >= RS_BOAT_PUSH_MAX) {
            return 0;
        }
        step = MIN(c.depth, RS_BOAT_PUSH_MAX - pushed);
        *x += c.pushX * step;
        *z += c.pushZ * step;
        pushed += step;
    }
}

s32 RsBoat_ContactReport(RsBoat* this, PlayState* play, char* out, s32 size) {
    RsBoatContact c;
    s32 written;

    written = snprintf(out, (size_t)size, "points=");
    if (written >= 0 && written + 1 < size) {
        sContactReport = out + written;
        sContactReportSize = (size_t)(size - written);
    }
    RsBoat_Evaluate(this, play, this->dyna.actor.world.pos.x, this->dyna.actor.world.pos.z,
                    this->dyna.actor.shape.rot.y, &c);
    sContactReport = NULL;
    return c.reason;
}

// A pose that fits, or is less deep in trouble than `than` (the hull's own, now): the way off a shore it is
// already touching. Not "no deeper": a depth with no slope to measure is capped (RS_BOAT_STEP_OUT), so a hull
// driving further onto a flat shelf or off the water reads the same until the next probe meets it, and an equal
// pose let it creep on at full speed.
static s32 RsBoat_Improves(RsBoat* this, PlayState* play, f32 x, f32 z, s16 yaw, f32 than) {
    RsBoatContact c;

    RsBoat_Evaluate(this, play, x, z, yaw, &c);
    return c.reason == RS_BOAT_BLOCK_NONE || c.total < than - 0.01f;
}

// The archive's copies Link's shadow does not fall on (RsVehicleDeck_FromArchive): he never stands on the sails, the
// mast or the helm.
static const char* const sRsBoatDeckSkip[] = { "sails", "helm", NULL };

// --- the helm -----------------------------------------------------------------------------------

s32 RsBoat_LinkOnDeck(const RsBoat* this, const Player* player) {
    return this->dyna.bgId >= 0 && player->actor.floorBgId == (u8)this->dyna.bgId &&
           (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND);
}

s32 RsBoat_LinkAboard(const RsBoat* this, PlayState* play) {
    // Last tick's too: a hop across the deck leaves the ground for a few ticks, and a hit then still lands.
    return this->helm || this->linkAboard || RsBoat_LinkOnDeck(this, GET_PLAYER(play));
}

s32 RsBoat_HullContains(const RsBoat* this, f32 x, f32 z, f32 margin) {
    const RsBoatKind* kind = &sRsBoatKinds[this->kind];
    const s32 n = RsBoat_NumStations(kind);
    const Actor* a = &this->dyna.actor;
    const f32 dx = x - a->world.pos.x;
    const f32 dz = z - a->world.pos.z;
    // Into the hull's own frame: `along` toward the bow (+z), `across` to its side.
    const f32 along = dx * Math_SinS(a->shape.rot.y) + dz * Math_CosS(a->shape.rot.y);
    const f32 across = dx * Math_CosS(a->shape.rot.y) - dz * Math_SinS(a->shape.rot.y);
    f32 hw;
    s32 i;

    if (n == 0 || along < kind->stations[0].z - margin || along > kind->stations[n - 1].z + margin) {
        return 0;
    }
    // The half width at `along`, between the two stations either side of it; past either end, the end's.
    hw = along <= kind->stations[0].z ? kind->stations[0].outerHw : kind->stations[n - 1].outerHw;
    for (i = 0; i + 1 < n; i++) {
        const RsBoatStation* s0 = &kind->stations[i];
        const RsBoatStation* s1 = &kind->stations[i + 1];

        if (along >= s0->z && along <= s1->z) {
            const f32 t = s1->z > s0->z ? (along - s0->z) / (s1->z - s0->z) : 0.0f;

            hw = s0->outerHw + (s1->outerHw - s0->outerHw) * t;
            break;
        }
    }
    return fabsf(across) <= hw + margin;
}

void RsBoat_StandAtHelm(const RsBoat* this, Player* player, f32 lift) {
    Vec3f helm;

    RsBoat_HelmPos(this, &helm);
    if (lift > 0.0f) {
        helm.y += lift;
    } else {
        helm.y = player->actor.world.pos.y;
    }
    RsSteer_StandLinkAt(player, &helm, this->dyna.actor.shape.rot.y);
}

// THE DROWN REFUGE (sturdy-bassoon#273). Letting go of the helm makes this boat where a drowned Link goes back to
// (SwimStamina.h). The spot is mid-deck on the centreline, not the helm: the warp move fixes its landing as it begins
// and puts him there after a ~7-tick fade (RsStair_BeginWarpMove), and a boat still moving goes on without him
// meanwhile, while the helm is only RS_BOAT_HELM_FROM_STERN from the stern. In play the boat has stopped long before:
// his swim budget refills on the deck, so he drowns a full budget after leaving it, and drag stops any hull within
// ~6 s. Only a drown forced just after letting go (`swim drown`, a short `swim length`) meets a boat still moving -
// a skiff doing 2 a tick carried the spot ~65 under the fade, and he still landed on its deck.
#define RS_BOAT_REFUGE_POST_CLEAR 30.0f // the spot's distance (z) from a deck post: Link's wall radius plus room
#define RS_BOAT_REFUGE_LIFT 2.0f        // over the deck, so a deck rocking up under him meets his feet, not his shins

// The refuge's z, boat space (x is 0): halfway along the open deck - the stern to the covered bow's aft edge, or to
// the bow for a kind without one - moved off a post standing there (the raft's mast).
static f32 RsBoat_RefugeZ(s32 kindId) {
    const RsBoatKind* kind = &sRsBoatKinds[kindId];
    const RsBoatHull* hull = &sHulls[kindId];
    const f32 deckEnd = kind->foredeck.rows > 0 ? kind->foredeck.rowZ[0] : hull->bowZ;
    f32 z = (hull->sternZ + deckEnd) * 0.5f;

    if (kind->post.top > 0.0f) {
        const f32 postMid = (kind->post.z[0] + kind->post.z[1]) * 0.5f;

        if (z <= postMid) {
            z = MIN(z, kind->post.z[0] - RS_BOAT_REFUGE_POST_CLEAR);
        } else {
            z = MAX(z, kind->post.z[1] + RS_BOAT_REFUGE_POST_CLEAR);
        }
    }
    return z;
}

static void RsBoat_SetRefuge(RsBoat* this) {
    RsSwim_SetRefuge(&this->dyna.actor, 0.0f, RsBoat_DeckY(this) + RS_BOAT_REFUGE_LIFT, RsBoat_RefugeZ(this->kind), 0);
}

// Link could take this boat's helm with A now: on its deck, free to, and either within reach of the tiller or
// locked on to it with Z, which works from anywhere on the skiff's deck (its bow is ~200 from the tiller) and the
// sloop's stern half (RsBoat_Init's targetMode) - and nobody offering a talk has the better claim to the press.
static s32 RsBoat_TillerReachable(const RsBoat* this, const Player* player) {
    Vec3f helm;

    if (this->helm || !RsBoat_LinkOnDeck(this, player) || !RsSteer_LinkCanTake(player)) {
        return 0;
    }
    RsBoat_HelmPos(this, &helm);
    if (!RsSteer_WinsPress(player, &this->dyna.actor, &helm)) {
        return 0;
    }
    if (player->focusActor == &this->dyna.actor) {
        return 1;
    }
    return Math_Vec3f_DistXZ(&helm, (Vec3f*)&player->actor.world.pos) < RS_BOAT_HELM_RANGE;
}

s32 RsBoat_TillerInReach(PlayState* play) {
    const Player* player = GET_PLAYER(play);
    Actor* a;

    if (Message_GetState(&play->msgCtx) != TEXT_STATE_NONE) {
        return 0;
    }
    for (a = play->actorCtx.actorLists[ACTORCAT_BG].head; a != NULL; a = a->next) {
        if (a->id == ACTOR_RS_BOAT && a->update != NULL && RsBoat_TillerReachable((const RsBoat*)a, player)) {
            return 1;
        }
    }
    return 0;
}

// The first live boat `test` holds for, or NULL.
static const RsBoat* RsBoat_Find(PlayState* play, s32 (*test)(const RsBoat*)) {
    Actor* a;

    for (a = play->actorCtx.actorLists[ACTORCAT_BG].head; a != NULL; a = a->next) {
        if (a->id == ACTOR_RS_BOAT && a->update != NULL && test((const RsBoat*)a)) {
            return (const RsBoat*)a;
        }
    }
    return NULL;
}

static s32 RsBoat_HelmHeld(const RsBoat* boat) {
    return boat->helm;
}

static s32 RsBoat_LinkWasOn(const RsBoat* boat) {
    return boat->linkAboard;
}

s32 RsBoat_LinkAtHelm(PlayState* play) {
    return RsBoat_Find(play, RsBoat_HelmHeld) != NULL;
}

s32 RsBoat_LinkWasAboard(PlayState* play) {
    return RsBoat_Find(play, RsBoat_LinkWasOn) != NULL;
}

// Against a hull a swimmer climbs out onto any ledge up to this far over the water, either age; against a bank,
// vanilla's reach. Vanilla's climb-out takes a ledge under sAgeProperties unk_14 over his feet (adult 79.4, child 47),
// and he floats with his feet ~46 under the surface as an adult and ~31 as a child, so ~33 and ~16 over the water: the
// skiff's rail is 26 over it and the sloop's ~40, plus the bob. A flat 20 more (the adult's ~53, below) left the child
// 4 short of the sloop's rail (#262). Measured from his feet each tick, so the bob does not eat into it.
#define RS_BOAT_SWIM_REACH_OVER_WATER 54.0f
// Pushing into a hull's inner wall this many ticks before Link hops onto its rail: 0.6 s, a run at the side on
// purpose rather than brushing past it (the far side then hops him off, RsBoat_SteppedOffBoat). The boat counts it
// itself (RsBoat_CountRailPush), because Player's own count cannot: against a hull, the wall-contact flag drops
// every other tick and each drop resets Player's ledgeClimbDelayTimer, so vanilla's 3-tick hop up a ledge under 41
// came only at angles that held contact.
#define RS_BOAT_RAIL_CLIMB_DELAY 12
#define RS_BOAT_RAIL_PUSH_GRACE 2    // ticks without contact a push survives
#define RS_BOAT_RAIL_PUSH_STICK 40.0f // stick travel that is pushing (it reads -85..85)
// Pushing into a hands-climb wall (a covered bow, or a rail under `boat climb hands`) this many ticks before Link
// climbs it: 0.3 s, the prop climb's own delay (#179, Player's 6 frames pressed into the wall), counted by the boat
// for the same reason as the rail's. The owner's pick for the rails too, over the hop's 0.6 s.
#define RS_BOAT_HANDS_CLIMB_DELAY 6
// A swimmer pushing into a hull this many ticks climbs out (RsBoat_ClimbDelay), counted by the boat through gaps in
// contact up to RS_BOAT_SWIM_PUSH_GRACE long: swimming in at an angle, Link keeps glancing off the hull and turning
// along it, and Player's own 6 ticks never held. A climb aboard by accident costs nothing.
#define RS_BOAT_SWIM_CLIMB_DELAY 4
#define RS_BOAT_SWIM_PUSH_GRACE 6
// A swimmer glancing along a hull turns to face along it; his push still counts, and Player still looks for the ledge,
// up to this far off straight at it (both are 0x3000, 67 degrees, elsewhere). 0x3800 (79) left him climbing out only
// up to ~70 degrees off square, where the deck climbs at 80: along the sloop's curving side the wall he meets turns a
// further ~6 away from him (the owner, 2026-10-28).
#define RS_BOAT_SWIM_PUSH_ANGLE 0x3C00
// A push into a hull counts at up to this far off straight at it, from the deck or the water: Player's ledge test's
// own reach (0x3000, 67 degrees), so running or swimming in at an angle climbs; 0x2000 refused the owner's.
#define RS_BOAT_PUSH_ANGLE 0x3000
// A rail climbed hands-on lands Link this much further past its face than Player's climb does (RsBoat_ClimbInset).
// Player looks for walls on a line this far over Link's feet while he stands on a boat (its own is 26): a wall whose
// top the line passes over is walked straight up, which is anything under ~18 at 26. Lower, the boarding notch's
// inner wall (17 at its bottom) still stops him on deck. Nothing on a deck is lower than the notch.
#define RS_BOAT_WALL_CHECK_HEIGHT 18.0f
// The lowest top a hull's wall offers as a ledge to climb (Player's is 18: lower is a step it walks up instead).
#define RS_BOAT_LEDGE_MIN 10.0f
// The height of Player's line looking for a wall to climb, on a boat (its own is 18, which passes over the notch's
// bottom at 17), and how far past his wall radius it reaches (its own is 10: from the ~18 his radius holds him off a
// wall, that falls short of it once he faces it more than ~50 degrees off straight, as a run at an angle that slides
// along the rail does; 20 reaches it at 60).
#define RS_BOAT_INTERACT_HEIGHT 12.0f
#define RS_BOAT_INTERACT_REACH 20.0f
// ... and for a swimmer at a hull, who is held ~18-19 off it, so the line meets it at that over cos(angle): at 20 he
// climbed out only up to ~60 degrees off square where the deck climbs at 80 (the owner, 2026-10-28). At 60 the
// child climbs out at 75, the adult at 70; 80 gained nothing, as at 75 the adult turns to swim along the hull.
#define RS_BOAT_SWIM_INTERACT_REACH 60.0f
// How flat a hull's ledge top must be for the hands-on climb, as a normal's y in the engine's s16 units: Player's
// 28000 (31 degrees) left the notch's sloped ends to its hop; 16384 is 60 degrees.
#define RS_BOAT_LEDGE_FLAT 16384
// How far a hull's wall may lean and still be climbed, as its normal's y (Player's 600 is ~1 degree): every hull wall
// is built upright, but the engine truncates the moving hull's collision to whole units each tick (DynaPoly_ExpandSRT),
// which tilts one triangle of a 25-37 tall wall by 1.5 degrees or more as the boat drifts and rocks (-883 measured on
// the sloop). Player refused those, so a climb waited until Link touched the other triangle: up to a second, at
// whatever angle he ran in (#262). 4096 is ~7 degrees.
#define RS_BOAT_WALL_LEAN 4096
// A rail top is drawn only along its outer few units (the trim); inside them the hull's inner face drops away, so
// Link standing there floats over nothing. RsBoat_SmoothLinkOnDeck eases him outward, this fast, until he is this far
// inside the gunwale's edge. Walking inward to step down to the deck (~6 a tick) still wins.
#define RS_BOAT_RAIL_STAND_IN 3.0f
#define RS_BOAT_RAIL_EASE 1.0f
// RsBoat_ExactFloorY trusts its exact height only this close to the engine's truncated one.
#define RS_BOAT_SMOOTH_MAX 2.0f
#define RS_BOAT_RAIL_CLIMB_INSET 1.5f
// How far inside the hull's outline a swimmer lands at least (RsBoat_ClimbInset): onto a rail, where the rail's ease
// holds him once he stands (RS_BOAT_RAIL_STAND_IN, across x); onto an open deck (the raft's), 8. No further than
// this past where Player would have put him. At 6 the ease slid him 3 back out as the climb ended (the owner,
// 2026-10-29).
#define RS_BOAT_SWIM_LAND_RAIL RS_BOAT_RAIL_STAND_IN
#define RS_BOAT_SWIM_LAND_OPEN 8.0f
#define RS_BOAT_SWIM_LAND_MAX 16.0f
// ... of which at once, at most: as far as this inside the outline, so the climb starts over the deck. Every unit of
// it carries his hands past the trim's edge (2 left them clipping the hull at its side, the owner, 2026-10-28).
#define RS_BOAT_SWIM_LAND_EDGE 1.0f
// The landing's slide in, world units a tick (sClimbSlide), over this many ticks of the climb once its first
// RS_BOAT_CLIMB_SLIDE_DELAY are past: while his hands hold the edge, a slide carried them past the trim and into the
// hull (the owner, 2026-10-28; 3.5 at the sloop's side). His hands hold it for ~10 ticks of a climb of ~30.
#define RS_BOAT_CLIMB_SLIDE_TICKS 8
#define RS_BOAT_CLIMB_SLIDE_DELAY 12
static f32 sClimbSlide[2];
static s32 sClimbSlideTicks;
static s32 sClimbSlideDelay;
// A swimmer's climb onto a hull draws him lowered by the whole rise (Player sets him on the top at once), and the
// animation's raised hands meet the top only for a rise up to vanilla's own climb-out limit (unk_14). The part over it
// (adult ~6-10 at the sloop, child ~24) is lifted over this many ticks at the climb's start (RsBoat_ClimbLift);
// vanilla's 1.5 a tick from frame 5 left the hands in the trim for most of the climb (the owner, 2026-10-28).
#define RS_BOAT_CLIMB_LIFT_TICKS 4
static f32 sClimbLift; // model units (shape.yOffset) a tick
static s32 sClimbLiftTicks;

// The boat whose collision `bgId` is, or NULL.
static const RsBoat* RsBoat_HullOf(PlayState* play, s32 bgId) {
    Actor* a;

    for (a = play->actorCtx.actorLists[ACTORCAT_BG].head; a != NULL; a = a->next) {
        if (a->id == ACTOR_RS_BOAT && a->update != NULL && ((const RsBoat*)a)->dyna.bgId >= 0 &&
            (u8)((const RsBoat*)a)->dyna.bgId == (u8)bgId) {
            return (const RsBoat*)a;
        }
    }
    return NULL;
}

static s32 RsBoat_IsHullBg(PlayState* play, s32 bgId) {
    return RsBoat_HullOf(play, bgId) != NULL;
}

f32 RsBoat_SwimReach(PlayState* play, const Player* player) {
    if (!RsBoat_IsHullBg(play, player->actor.wallBgId)) {
        return 0.0f;
    }
    return MAX(0.0f, RS_BOAT_SWIM_REACH_OVER_WATER + player->actor.yDistToWater - player->ageProperties->unk_14);
}

s32 RsBoat_ClimbDelay(PlayState* play, const Player* player, s32 vanilla) {
    const RsBoat* boat;

    if ((boat = RsBoat_HullOf(play, player->actor.wallBgId)) == NULL) {
        return vanilla;
    }
    // A swimmer climbs out onto the hull once the boat's own count says he has pushed into it long enough, at an
    // angle and through the dropped contact ticks that reset Player's timer (the owner: straight swimming only
    // worked); Player's own timer still can too.
    if (player->stateFlags1 & PLAYER_STATE1_IN_WATER) {
        return (boat->railPush >= RS_BOAT_SWIM_CLIMB_DELAY) ? 0 : vanilla;
    }
    // From the shore (#262), Player's climb once the boat's count says Link has pushed as long as from the deck. A rail
    // under 41 over the shore is a hop, which the boat's own count makes too (RsBoat_RailHop).
    if (!boat->linkAboard) {
        return (player->ledgeClimbType >= PLAYER_LEDGE_CLIMB_2 && boat->railPush >= RS_BOAT_HANDS_CLIMB_DELAY) ? 0
                                                                                                             : 255;
    }
    // A covered bow's aft face, and a rail under `boat climb hands`, climb hands-on as a prop does (the wall type
    // turns the hop into Player's climb), once the boat's own count says Link has pushed into it long enough:
    // Player's timer cannot get there. Only the climb: where Player classes the ledge a hop, never (a sloped top
    // used to hop him at the boarding notch's ends; RsBoat_LedgeFlat now classes those a climb).
    if (boat->railPushHands) {
        return (player->ledgeClimbType >= PLAYER_LEDGE_CLIMB_2 && boat->railPush >= RS_BOAT_HANDS_CLIMB_DELAY) ? 0
                                                                                                             : 255;
    }
    // Never: the boat's own count hops him (RsBoat_RailHop). The timer is a u8 that stops at 100.
    return 255;
}

// One tick of Link pushing into this hull's wall from its deck, from the water or from the shore: the stick held,
// facing the wall, in contact this tick or within RS_BOAT_RAIL_PUSH_GRACE of it. Read before Player's update, so from
// last tick's contact.
static void RsBoat_CountRailPush(RsBoat* this, PlayState* play, const Player* player) {
    const Input* input = &play->state.input[0];
    const f32 stick = sqrtf(SQ((f32)input->cur.stick_x) + SQ((f32)input->cur.stick_y));
    const s32 swimming = (player->stateFlags1 & PLAYER_STATE1_IN_WATER) != 0;
    // A post is not a rail: pushing into it hops nothing (RsBoat_RailHop).
    const s32 onHull = this->dyna.bgId >= 0 && (u8)player->actor.wallBgId == (u8)this->dyna.bgId &&
                       !(player->actor.wallPoly != NULL && player->actor.wallPoly->type == RS_BOAT_SURFACE_POST);
    // Standing on the shore (anything but a boat) beside the hull (#262): without it nothing counted, and Link could
    // not climb aboard from land at all (RsBoat_ClimbDelay).
    const s32 ashore = !swimming && onHull && (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) &&
                       !RsBoat_IsHullBg(play, player->actor.floorBgId);
    const s32 pushing =
        !this->helm && (this->linkAboard || (swimming && onHull) || ashore) && stick > RS_BOAT_RAIL_PUSH_STICK;
    const s32 touching = pushing && (player->actor.bgCheckFlags & BGCHECKFLAG_WALL) && onHull &&
                         ABS((s16)(player->actor.shape.rot.y - (s16)(player->actor.wallYaw + 0x8000))) <
                             (swimming ? RS_BOAT_SWIM_PUSH_ANGLE : RS_BOAT_PUSH_ANGLE);

    if (touching) {
        this->railPush++;
        this->railGrace = swimming ? RS_BOAT_SWIM_PUSH_GRACE : RS_BOAT_RAIL_PUSH_GRACE;
        this->railPushHands = player->actor.wallPoly != NULL &&
                              (SurfaceType_GetWallFlags(&play->colCtx, player->actor.wallPoly,
                                                        player->actor.wallBgId) &
                               WALL_FLAG_HANDS_CLIMB);
    } else if (pushing && this->railPush > 0 && this->railGrace > 0) {
        this->railPush++;
        this->railGrace--;
    } else {
        this->railPush = 0;
        this->railGrace = 0;
        this->railPushHands = 0;
    }
}

static f32 RsBoat_OuterHwAt(const RsBoatKind* kind, f32 z);

// How far a swimmer climbing onto the hull must move, against the wall he touches, to land `inset` inside its
// outline: across from a side, along from the stern or the bow, whichever the wall faces more. From a side `inset`
// is at right angles to the outline, or across x when `acrossX` (as the rail's ease measures it).
static f32 RsBoat_SwimLanding(const RsBoat* boat, const Player* player, f32 inset, s32 acrossX) {
    const RsBoatHull* hull = &sHulls[boat->kind];
    const s16 yaw = boat->dyna.actor.shape.rot.y;
    const f32 c = Math_CosS(yaw);
    const f32 s = Math_SinS(yaw);
    const f32 dx = player->actor.world.pos.x - boat->dyna.actor.world.pos.x;
    const f32 dz = player->actor.world.pos.z - boat->dyna.actor.world.pos.z;
    // boat space, as the hull's matrix turns it (RsBoat_SmoothLinkOnDeck): x across, z toward the bow
    const f32 lx = dx * c - dz * s;
    const f32 lz = dx * s + dz * c;
    const f32 wx = COLPOLY_GET_NORMAL(player->actor.wallPoly->normal.x);
    const f32 wz = COLPOLY_GET_NORMAL(player->actor.wallPoly->normal.z);
    const f32 nlx = wx * c - wz * s;
    const f32 nlz = wx * s + wz * c;

    if (fabsf(nlx) >= fabsf(nlz)) {
        // At right angles to the outline's edge between the stations either side, in (|x|, z): where the hull
        // narrows to the bow the wall faces partly forward, and measuring across x (over the wall's x) set him down
        // ~twice as far in, onto the covered bow, with the camera's look-at left under it (the owner, 2026-10-29).
        const RsBoatKind* kind = &sRsBoatKinds[boat->kind];
        const s32 n = RsBoat_NumStations(kind);
        const f32 z = CLAMP(lz, hull->sternZ, hull->bowZ);
        s32 i = 0;
        f32 du;
        f32 dv;
        f32 len;
        f32 nu;
        f32 nv;

        while (i + 2 < n && z > kind->stations[i + 1].z) {
            i++;
        }
        du = kind->stations[i + 1].outerHw - kind->stations[i].outerHw;
        dv = kind->stations[i + 1].z - kind->stations[i].z;
        len = sqrtf(SQ(du) + SQ(dv));
        nu = dv / len; // the edge's outward normal
        nv = -du / len;
        if (acrossX) {
            inset *= nu; // a point `inset` across x inside a straight edge is this far from it at right angles
        }
        return ((fabsf(lx) - kind->stations[i].outerHw) * nu + (lz - kind->stations[i].z) * nv + inset) /
               MAX((lx < 0.0f ? -nlx : nlx) * nu + nlz * nv, 0.5f);
    }
    return (fabsf(lz - ((nlz < 0.0f) ? hull->sternZ : hull->bowZ)) + inset) / MAX(fabsf(nlz), 0.5f);
}

f32 RsBoat_ClimbInset(PlayState* play, const Player* player, f32 vanilla) {
    const RsBoat* boat = RsBoat_HullOf(play, player->actor.wallBgId);

    sClimbLiftTicks = 0;
    if (boat == NULL) {
        return vanilla;
    }
    // Out of the water, at least a set way inside the outline where he is. Player moves him by its measure of the
    // wall, which at an angle and with the hull rolling came up to ~4 short: he was set down past the edge, fell,
    // caught it and was pushed out, over and over (the owner's flicker on the raft, 2026-10-28; the skiff's rail
    // did it too, at 30 degrees).
    // Only as much at once as sets him down on the deck (RS_BOAT_SWIM_LAND_EDGE inside it: off it, the climb broke off
    // at once for want of a floor); the rest is a slide in over the climb (RsBoat_SmoothLinkOnDeck). Landing the whole
    // way at once started the animation inside the raft (the owner, 2026-10-28).
    if ((player->stateFlags1 & PLAYER_STATE1_IN_WATER) && player->actor.wallPoly != NULL) {
        const s32 open = sRsBoatKinds[boat->kind].stations[0].railY <= 0.0f;
        const f32 land =
            RsBoat_SwimLanding(boat, player, open ? RS_BOAT_SWIM_LAND_OPEN : RS_BOAT_SWIM_LAND_RAIL, !open);
        const f32 extra = CLAMP(land - vanilla, 0.0f, RS_BOAT_SWIM_LAND_MAX);
        const f32 now = CLAMP(RsBoat_SwimLanding(boat, player, RS_BOAT_SWIM_LAND_EDGE, 0) - vanilla, 0.0f, extra);
        const f32 slide = extra - now;

        sClimbSlide[0] = -COLPOLY_GET_NORMAL(player->actor.wallPoly->normal.x) * slide / RS_BOAT_CLIMB_SLIDE_TICKS;
        sClimbSlide[1] = -COLPOLY_GET_NORMAL(player->actor.wallPoly->normal.z) * slide / RS_BOAT_CLIMB_SLIDE_TICKS;
        sClimbSlideTicks = (slide > 0.0f) ? RS_BOAT_CLIMB_SLIDE_TICKS : 0;
        sClimbSlideDelay = RS_BOAT_CLIMB_SLIDE_DELAY;
        sClimbLift = MAX(0.0f, player->yDistToLedge - player->ageProperties->unk_14) * 100.0f / RS_BOAT_CLIMB_LIFT_TICKS;
        sClimbLiftTicks = (sClimbLift > 0.0f) ? RS_BOAT_CLIMB_LIFT_TICKS : 0;
        return vanilla + now;
    }
    // The rails' own surface row (RS_BOAT_SURFACE_HANDS_RAIL), and on a hull: a scene poly may use that index too.
    // From the deck onto a side rail, at least as far out as the rail's ease would take him once he stood
    // (RS_BOAT_RAIL_STAND_IN): set down short of it, the ease slid him 1.3-1.5 outward as the climb ended (the owner,
    // 2026-10-29).
    if (player->actor.wallPoly != NULL && player->actor.wallPoly->type == RS_BOAT_SURFACE_HANDS_RAIL) {
        const s16 yaw = boat->dyna.actor.shape.rot.y;
        const f32 dx = player->actor.world.pos.x - boat->dyna.actor.world.pos.x;
        const f32 dz = player->actor.world.pos.z - boat->dyna.actor.world.pos.z;
        const f32 lx = dx * Math_CosS(yaw) - dz * Math_SinS(yaw);
        const f32 lz = dx * Math_SinS(yaw) + dz * Math_CosS(yaw);
        const f32 wx = COLPOLY_GET_NORMAL(player->actor.wallPoly->normal.x);
        const f32 wz = COLPOLY_GET_NORMAL(player->actor.wallPoly->normal.z);
        // the climb's move across the boat, a unit along it: against the wall, outward from a side rail
        const f32 across = fabsf(wx * Math_CosS(yaw) - wz * Math_SinS(yaw));
        const f32 gap = RsBoat_OuterHwAt(&sRsBoatKinds[boat->kind], lz) - RS_BOAT_RAIL_STAND_IN - fabsf(lx);

        if (across >= 0.7f && gap > 0.0f) {
            return CLAMP(gap / across, vanilla * RS_BOAT_RAIL_CLIMB_INSET, vanilla * RS_BOAT_RAIL_CLIMB_INSET + 4.0f);
        }
        return vanilla * RS_BOAT_RAIL_CLIMB_INSET;
    }
    return vanilla;
}

void RsBoat_ClimbLift(Player* player) {
    if (sClimbLiftTicks > 0) {
        player->actor.shape.yOffset = MIN(0.0f, player->actor.shape.yOffset + sClimbLift);
        sClimbLiftTicks--;
    }
}

f32 RsBoat_RailHop(PlayState* play, const Player* player) {
    Actor* a;

    if (player->stateFlags1 & PLAYER_STATE1_IN_WATER) {
        return 0.0f;
    }

    for (a = play->actorCtx.actorLists[ACTORCAT_BG].head; a != NULL; a = a->next) {
        const RsBoat* boat = (const RsBoat*)a;
        const RsBoatKind* kind;
        f32 dx;
        f32 dz;
        f32 lz;
        f32 railY;
        s32 i;

        // A covered bow is climbed, not hopped onto (RsBoat_ClimbDelay).
        if (a->id != ACTOR_RS_BOAT || a->update == NULL || boat->railPush < RS_BOAT_RAIL_CLIMB_DELAY ||
            boat->railPushHands) {
            continue;
        }
        // The rail's height at the station nearest Link, along the hull.
        kind = &sRsBoatKinds[boat->kind];
        dx = player->actor.world.pos.x - a->world.pos.x;
        dz = player->actor.world.pos.z - a->world.pos.z;
        lz = dx * Math_SinS(a->shape.rot.y) + dz * Math_CosS(a->shape.rot.y);
        railY = kind->stations[0].railY;
        for (i = 1; i < RsBoat_NumStations(kind); i++) {
            if (fabsf(kind->stations[i].z - lz) < fabsf(kind->stations[i - 1].z - lz)) {
                railY = kind->stations[i].railY;
            }
        }
        return MAX(a->world.pos.y + kind->deckY + railY - player->actor.world.pos.y, 18.0f);
    }
    return 0.0f;
}

// A boat-space point in the world by exact sines, as RsBoat_SetHullMatrix draws it: scaled, then turned about z, x, y.
static void RsBoat_ExactPoint(const ScaleRotPos* t, const Vec3s* in, Vec3f* out) {
    const f32 rx = BINANG_TO_RAD(t->rot.x);
    const f32 ry = BINANG_TO_RAD(t->rot.y);
    const f32 rz = BINANG_TO_RAD(t->rot.z);
    const f32 x = in->x * t->scale.x;
    const f32 y = in->y * t->scale.y;
    const f32 z = in->z * t->scale.z;
    const f32 x1 = x * cosf(rz) - y * sinf(rz);
    const f32 y1 = x * sinf(rz) + y * cosf(rz);
    const f32 y2 = y1 * cosf(rx) - z * sinf(rx);
    const f32 z2 = y1 * sinf(rx) + z * cosf(rx);

    out->x = t->pos.x + x1 * cosf(ry) + z2 * sinf(ry);
    out->y = t->pos.y + y2;
    out->z = t->pos.z - x1 * sinf(ry) + z2 * cosf(ry);
}

// RsBoat_ExactFloorY, the hull turned by exact sines (`exactSines`) or by the engine's table.
static f32 RsBoat_FloorYBy(PlayState* play, CollisionPoly* poly, s32 bgId, f32 x, f32 z, f32 truncated,
                           s32 exactSines) {
    const RsBoat* boat;
    const BgActor* bg;
    const CollisionHeader* col;
    const CollisionPoly* local;
    s32 index;
    MtxF mtx;
    Vec3f v[3];
    Vec3s* src[3];
    f32 nx;
    f32 ny;
    f32 nz;
    s32 i;

    if (poly == NULL || bgId == BGCHECK_SCENE || (boat = RsBoat_HullOf(play, bgId)) == NULL) {
        return truncated;
    }
    bg = &play->colCtx.dyna.bgActors[boat->dyna.bgId];
    col = bg->colHeader;
    index = (s32)(poly - play->colCtx.dyna.polyList) - (s32)bg->dynaLookup.polyStartIndex;
    if (col == NULL || index < 0 || index >= (s32)col->numPolygons) {
        return truncated;
    }
    local = &col->polyList[index];
    src[0] = &col->vtxList[COLPOLY_VTX_INDEX(local->flags_vIA)];
    src[1] = &col->vtxList[COLPOLY_VTX_INDEX(local->flags_vIB)];
    src[2] = &col->vtxList[local->vIC];
    // The engine's own transform for the hull this tick (DynaPoly_ExpandSRT), without its truncation.
    SkinMatrix_SetTranslateRotateYXZScale(&mtx, bg->curTransform.scale.x, bg->curTransform.scale.y,
                                          bg->curTransform.scale.z, bg->curTransform.rot.x, bg->curTransform.rot.y,
                                          bg->curTransform.rot.z, bg->curTransform.pos.x, bg->curTransform.pos.y,
                                          bg->curTransform.pos.z);
    for (i = 0; i < 3; i++) {
        Vec3f in;

        if (exactSines) {
            RsBoat_ExactPoint(&bg->curTransform, src[i], &v[i]);
            continue;
        }
        Math_Vec3s_ToVec3f(&in, src[i]);
        SkinMatrix_Vec3fMtxFMultXYZ(&mtx, &in, &v[i]);
    }
    nx = (v[1].y - v[0].y) * (v[2].z - v[0].z) - (v[1].z - v[0].z) * (v[2].y - v[0].y);
    ny = (v[1].z - v[0].z) * (v[2].x - v[0].x) - (v[1].x - v[0].x) * (v[2].z - v[0].z);
    nz = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[1].y - v[0].y) * (v[2].x - v[0].x);
    if (fabsf(ny) < 0.5f * sqrtf(nx * nx + ny * ny + nz * nz)) {
        return truncated;
    }
    {
        const f32 y = v[0].y - (nx * (x - v[0].x) + nz * (z - v[0].z)) / ny;

        // The truncation is at most ~1.7 off (ENGINE_BUDGETS.md); anything further is not that.
        return (fabsf(y - truncated) <= RS_BOAT_SMOOTH_MAX) ? y : truncated;
    }
}

f32 RsBoat_ExactFloorY(PlayState* play, CollisionPoly* poly, s32 bgId, f32 x, f32 z, f32 truncated) {
    // By the sines the hull is drawn with: by the table under a hull drawn exactly, Link's feet moved
    // 0.56 against the sloop's stern rail as it pitched (`boat footing`; the owner saw it, 2026-12-25).
    return RsBoat_FloorYBy(play, poly, bgId, x, z, truncated, gRsBoatSmoothRock);
}

// The gunwale's half-width at boat z, between the stations either side.
static f32 RsBoat_OuterHwAt(const RsBoatKind* kind, f32 z) {
    const s32 n = RsBoat_NumStations(kind);
    s32 i;

    for (i = 0; i + 1 < n; i++) {
        const RsBoatStation* a = &kind->stations[i];
        const RsBoatStation* b = &kind->stations[i + 1];

        if (z >= a->z && z <= b->z) {
            return a->outerHw + (b->outerHw - a->outerHw) * (z - a->z) / (b->z - a->z);
        }
    }
    return 0.0f;
}

void RsBoat_SmoothLinkOnDeck(PlayState* play) {
    Player* player = GET_PLAYER(play);
    const RsBoat* boat;
    s32 index;

    // A swimmer's climb onto a hull, the rest of the way in (RsBoat_ClimbInset).
    if (player != NULL && sClimbSlideTicks > 0) {
        if (sClimbSlideDelay > 0) {
            sClimbSlideDelay--;
        } else {
            player->actor.world.pos.x += sClimbSlide[0];
            player->actor.world.pos.z += sClimbSlide[1];
            sClimbSlideTicks--;
        }
    }
    // A ledge climb (Player sets JUMPING with it) stands on the floor too: left on the truncated floor through it, he
    // sank up to ~1.7 onto the exact one as it ended (the owner saw it climbing the rocking skiff, 2026-10-29).
    if (player == NULL || !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) ||
        ((player->stateFlags1 & PLAYER_STATE1_JUMPING) && !(player->stateFlags1 & PLAYER_STATE1_CLIMBING_LEDGE))) {
        return;
    }
    player->actor.world.pos.y =
        RsBoat_ExactFloorY(play, player->actor.floorPoly, player->actor.floorBgId, player->actor.world.pos.x,
                           player->actor.world.pos.z, player->actor.world.pos.y);
    if (player->stateFlags1 & PLAYER_STATE1_CLIMBING_LEDGE) {
        return; // the rail's ease waits until he stands
    }

    // On a rail top inside the drawn trim: ease him out onto it (RS_BOAT_RAIL_STAND_IN).
    boat = RsBoat_HullOf(play, player->actor.floorBgId);
    if (boat == NULL || player->actor.floorPoly == NULL) {
        return;
    }
    index = (s32)(player->actor.floorPoly - play->colCtx.dyna.polyList) -
            (s32)play->colCtx.dyna.bgActors[boat->dyna.bgId].dynaLookup.polyStartIndex;
    if (index >= 0 && index < sHulls[boat->kind].numPolys && sHulls[boat->kind].railTop[index]) {
        const s16 yaw = boat->dyna.actor.shape.rot.y;
        const f32 dx = player->actor.world.pos.x - boat->dyna.actor.world.pos.x;
        const f32 dz = player->actor.world.pos.z - boat->dyna.actor.world.pos.z;
        // boat space, as the hull's matrix turns it (Y rotation): x across, z toward the bow
        const f32 lx = dx * Math_CosS(yaw) - dz * Math_SinS(yaw);
        const f32 lz = dx * Math_SinS(yaw) + dz * Math_CosS(yaw);
        const f32 target = RsBoat_OuterHwAt(&sRsBoatKinds[boat->kind], lz) - RS_BOAT_RAIL_STAND_IN;
        const f32 step = MIN(target - fabsf(lx), RS_BOAT_RAIL_EASE);

        // Only while he stands: a walk inward (~1 a tick) was held on the rail by it and never stepped down.
        if ((step > 0.0f) && (player->linearVelocity < 0.5f)) {
            const f32 out = (lx < 0.0f) ? -step : step;

            player->actor.world.pos.x += out * Math_CosS(yaw);
            player->actor.world.pos.z -= out * Math_SinS(yaw);
        }
    }
}

// Link stands on a boat's floor, out of the water.
static s32 RsBoat_LinkOnBoatFloor(PlayState* play, const Player* player) {
    return !(player->stateFlags1 & PLAYER_STATE1_IN_WATER) && (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) &&
           RsBoat_HullOf(play, player->actor.floorBgId) != NULL;
}

f32 RsBoat_WallCheckHeight(PlayState* play, const Player* player, f32 vanilla) {
    return RsBoat_LinkOnBoatFloor(play, player) ? RS_BOAT_WALL_CHECK_HEIGHT : vanilla;
}

f32 RsBoat_InteractHeight(PlayState* play, const Player* player, f32 vanilla) {
    return RsBoat_LinkOnBoatFloor(play, player) ? RS_BOAT_INTERACT_HEIGHT : vanilla;
}

// Link swims against a boat's hull.
static s32 RsBoat_LinkSwimmingAtHull(PlayState* play, const Player* player) {
    return (player->stateFlags1 & PLAYER_STATE1_IN_WATER) && RsBoat_HullOf(play, player->actor.wallBgId) != NULL;
}

f32 RsBoat_InteractReach(PlayState* play, const Player* player, f32 vanilla) {
    // On a deck, or against a hull from the water or the shore.
    if (RsBoat_LinkSwimmingAtHull(play, player)) {
        return RS_BOAT_SWIM_INTERACT_REACH;
    }
    return (RsBoat_LinkOnBoatFloor(play, player) || RsBoat_HullOf(play, player->actor.wallBgId) != NULL)
               ? RS_BOAT_INTERACT_REACH
               : vanilla;
}

s32 RsBoat_ShotLineTest(PlayState* play, Vec3f* from, Vec3f* to, Vec3f* result, CollisionPoly** outPoly,
                        s32* outBgId) {
    Vec3f a = *from;
    Vec3f hullAt;
    CollisionPoly* hullPoly;
    s32 hullBg;
    // A hull as an arrow meets it: past the walls only Link meets, onto the plank only projectiles meet.
    const s32 hull = BgCheck_ProjectileLineTest(&play->colCtx, from, to, &hullAt, &hullPoly, true, true, true, true,
                                                &hullBg) &&
                     hullBg != BGCHECK_SCENE && RsBoat_HullOf(play, hullBg) != NULL;
    f32 dx = to->x - from->x;
    f32 dy = to->y - from->y;
    f32 dz = to->z - from->z;
    const f32 len = sqrtf(SQ(dx) + SQ(dy) + SQ(dz));
    s32 tries;

    if (len > 0.0f) {
        dx /= len;
        dy /= len;
        dz /= len;
    }
    // Everything else as the hookshot meets it, stepping a quarter unit past each hull poly on the line (a handful at
    // most: in and out of a rail); then the nearer of that and the hull.
    for (tries = 0; tries < 8; tries++) {
        if (!BgCheck_EntityLineTest1(&play->colCtx, &a, to, result, outPoly, true, true, true, true, outBgId)) {
            break;
        }
        if (*outBgId == BGCHECK_SCENE || RsBoat_HullOf(play, *outBgId) == NULL) {
            if (hull && Math_Vec3f_DistXYZ(from, &hullAt) < Math_Vec3f_DistXYZ(from, result)) {
                break;
            }
            return 1;
        }
        a.x = result->x + dx * 0.25f;
        a.y = result->y + dy * 0.25f;
        a.z = result->z + dz * 0.25f;
    }
    if (hull) {
        *result = hullAt;
        *outPoly = hullPoly;
        *outBgId = hullBg;
    }
    return hull;
}

s32 gRsBoatStill = 0;
s32 gRsBoatSmoothFloat = 1;
s32 gRsBoatSmoothRock = 1;
RsBoatFooting gRsBoatFooting = { 0 };
RsBoatFadeTest gRsBoatFadeTest = { 0, RS_BOAT_FADE_BOTH };
RsBoatCopiesTest gRsBoatCopiesTest = { 0, 0.0f, 0.0f };
s32 gRsBoatCull = 1;

s32 RsBoat_WallLean(PlayState* play, const Player* player, s32 vanilla) {
    return RsBoat_HullOf(play, player->actor.wallBgId) != NULL ? RS_BOAT_WALL_LEAN : vanilla;
}

s32 RsBoat_InteractAngle(PlayState* play, const Player* player, s32 vanilla) {
    return RsBoat_LinkSwimmingAtHull(play, player) ? RS_BOAT_SWIM_PUSH_ANGLE : vanilla;
}

s32 RsBoat_LedgeFlat(PlayState* play, const Player* player, s32 vanilla) {
    return (RsBoat_LinkOnBoatFloor(play, player) && RsBoat_HullOf(play, player->actor.wallBgId) != NULL)
               ? RS_BOAT_LEDGE_FLAT
               : vanilla;
}

f32 RsBoat_LedgeMin(PlayState* play, const Player* player, f32 vanilla) {
    return (RsBoat_LinkOnBoatFloor(play, player) && RsBoat_HullOf(play, player->actor.wallBgId) != NULL)
               ? RS_BOAT_LEDGE_MIN
               : vanilla;
}

s32 RsBoat_IsBoatFloor(PlayState* play, s32 bgId) {
    return RsBoat_IsHullBg(play, bgId);
}


s32 RsBoat_StepOntoOwnDeck(PlayState* play, const Player* player) {
    return RsBoat_LinkWasAboard(play) && RsBoat_IsHullBg(play, player->actor.floorBgId);
}

s32 RsBoat_HopOntoOwnDeck(PlayState* play, const Player* player) {
    const RsBoat* boat = RsBoat_HullOf(play, player->actor.floorBgId);

    return RsBoat_StepOntoOwnDeck(play, player) && boat != NULL && sRsBoatKinds[boat->kind].hopInward;
}

s32 RsBoat_SteppedOffBoat(PlayState* play, const Player* player) {
    Actor* a;

    if (!RsBoat_LinkWasAboard(play)) {
        return 0;
    }
    // Onto another boat's deck is still aboard.
    for (a = play->actorCtx.actorLists[ACTORCAT_BG].head; a != NULL; a = a->next) {
        if (a->id == ACTOR_RS_BOAT && a->update != NULL && RsBoat_LinkOnDeck((const RsBoat*)a, player)) {
            return 0;
        }
    }
    return 1;
}

// --- the steering camera --------------------------------------------------------------------------

// Where the steering camera wants to be: behind Link along the hull's heading, its eye at a locked height over
// the deck, looking at a point over the deck a little ahead of him so the bow and the water ahead fill the view.
#define RS_BOAT_CAM_AT_Y 40.0f      // the look-at point above the deck: Link's chest
#define RS_BOAT_CAM_AT_AHEAD 60.0f  // and this far ahead of him

static void RsBoat_CamTarget(const RsBoat* this, const Player* player, Vec3f* at, Vec3f* eye) {
    const f32 height = (f32)CLAMP(CVarGetInteger(CVAR_RS_BOAT_CAM_HEIGHT, RS_BOAT_CAM_HEIGHT_DEFAULT),
                                  RS_BOAT_CAM_HEIGHT_MIN, RS_BOAT_CAM_HEIGHT_MAX);
    const f32 dist = (f32)CLAMP(CVarGetInteger(CVAR_RS_BOAT_CAM_DIST, RS_BOAT_CAM_DIST_DEFAULT), RS_BOAT_CAM_DIST_MIN,
                                RS_BOAT_CAM_DIST_MAX);
    const s16 yaw = this->dyna.actor.shape.rot.y;
    const f32 s = Math_SinS(yaw);
    const f32 c = Math_CosS(yaw);
    const f32 deckY = this->dyna.actor.world.pos.y + RsBoat_DeckY(this);

    at->x = player->actor.world.pos.x + s * RS_BOAT_CAM_AT_AHEAD;
    at->y = deckY + RS_BOAT_CAM_AT_Y;
    at->z = player->actor.world.pos.z + c * RS_BOAT_CAM_AT_AHEAD;
    eye->x = player->actor.world.pos.x - s * dist;
    eye->y = deckY + height;
    eye->z = player->actor.world.pos.z - c * dist;
}

// One tick of the follow (RsSteerCam_Update): each coordinate a fixed share of the way to its target
// (RsBoat_CamTarget), so a far camera closes fast and a near one settles.
static void RsBoat_CamUpdate(RsBoat* this, PlayState* play, const Player* player) {
    Vec3f at;
    Vec3f eye;

    RsBoat_CamTarget(this, player, &at, &eye);
    RsSteerCam_Update(&this->cam, play, &at, &eye,
                      (f32)CLAMP(CVarGetInteger(CVAR_RS_BOAT_CAM_EASE, RS_BOAT_CAM_EASE_DEFAULT),
                                 RS_BOAT_CAM_EASE_MIN, RS_BOAT_CAM_EASE_MAX) /
                          100.0f);
}

// Lets go of the helm. `refuge`: the boat becomes Link's drown refuge, as every let-go does but a capsize's.
static void RsBoat_LetGo(RsBoat* this, PlayState* play, s32 refuge) {
    RsSteer_LetGo(GET_PLAYER(play));
    this->helm = 0;
    RsSteerCam_Stop(&this->cam, play);
    if (refuge) {
        RsBoat_SetRefuge(this);
    }
    RsBoat_Mark(this, "helm_off");
}

s32 RsBoat_SetHelm(RsBoat* this, PlayState* play, s32 on) {
    Player* player = GET_PLAYER(play);

    if (on == this->helm) {
        return 1;
    }
    if (on) {
        if (!RsBoat_LinkOnDeck(this, player)) {
            return 0;
        }
        // Stand Link at the tiller facing the bow, so the stick's left is the boat's left, and on the deck: A from
        // the rail, which is deck too (RsBoat_LinkOnDeck), would otherwise leave him in the air over the tiller.
        RsBoat_StandAtHelm(this, player, 1.0f);
        RsSteer_Take(player);
        this->helm = 1;
        RsSteerCam_Start(&this->cam, play, CVarGetInteger(CVAR_RS_BOAT_CAM, 1));
        RsBoat_Mark(this, "helm_on");
    } else {
        // Every let-go, B or knocked off: he steered this boat. Taking the helm, or only standing aboard, sets nothing.
        RsBoat_LetGo(this, play, 1);
    }
    return 1;
}

// The floor's lowest drawn point over the water at this bob and rock, before any lift. The floor's edge is the keel
// probes; the hull's matrix (shape.rot, Y X Z as the actor draw and the dyna collision build it) turns a point by the
// roll about z and then the pitch about x, so a point (x, deck, z) lands at (x sin(roll) + deck cos(roll))
// cos(pitch) - z sin(pitch). Both signs of each are taken: the floor is symmetric across, and whichever end the
// pitch dips, the lowest point is found.
static f32 RsBoat_FloorLowAt(const RsBoat* this, f32 bob, s16 roll, s16 pitch) {
    const RsBoatHull* hull = &sHulls[this->kind];
    const f32 sr = fabsf(Math_SinS(roll));
    const f32 cr = Math_CosS(roll);
    const f32 sp = fabsf(Math_SinS(pitch));
    const f32 cp = Math_CosS(pitch);
    f32 low = RsBoat_DeckY(this);
    s32 i;

    for (i = 0; i < hull->numKeel; i++) {
        const f32 y = (-fabsf(hull->keel[i].x) * sr + RsBoat_DeckY(this) * cr) * cp - fabsf(hull->keel[i].z) * sp;

        low = MIN(low, y);
    }
    return bob + low;
}

static f32 RsBoat_FloorLow(const RsBoat* this, f32 bob) {
    return RsBoat_FloorLowAt(this, bob, this->roll, this->pitch);
}

// The lift `boat smoothfloat` holds a hull at: what the floor needs at the bottom of the bob with the roll and the pitch
// both at their widest (the floor dips more the more either tilts, either way), so no moment of the bob and rock is
// deeper. Worked out each tick, as the deck's height is.
static f32 RsBoat_SmoothLift(const RsBoat* this) {
    const RsBoatHull* hull = &sHulls[this->kind];

    return MAX(0.0f, RS_BOAT_FLOAT_MARGIN - RsBoat_FloorLowAt(this, -RS_BOAT_BOB_AMP, hull->rollAmp, hull->pitchAmp));
}

// --- capsizing (#284) -------------------------------------------------------------------------------
//
// RsBoatHealth.h decides when (0 HP) and keeps the HP; this is what the hull does. Its collision goes at once, so Link
// standing on it drops into the water where it went down rather than riding it under, and the hull rolls onto its side
// and sinks, easing in, taking no input. Gone under, the player's own boat is stowed (the store already has it wrecked)
// and a fixture is killed.

void RsBoat_Capsize(RsBoat* this, PlayState* play) {
    Player* player = GET_PLAYER(play);

    if (this->sinkTicks > 0) {
        return;
    }
    // Let go without making it his refuge, and spend one it already was: a drown before it is gone would put him on a
    // deck sinking under him. One he has on another boat stands.
    if (this->helm) {
        RsBoat_LetGo(this, play, 0);
    }
    RsSwim_ClearRefugeOn(&this->dyna.actor);
    func_8003EBF8(play, &play->colCtx.dyna, this->dyna.bgId); // DynaPoly_DisableCollision
    this->dyna.actor.flags &= ~ACTOR_FLAG_ATTENTION_ENABLED;
    if (player->focusActor == &this->dyna.actor) {
        player->focusActor = NULL;
    }
    // The bed under it, the scene's or anything else's (its own collision is off, and the ray skips it besides): it is
    // gone once all of it is below this. None (no floor under the water at all) is BGCHECK_Y_MIN: the cap decides.
    {
        Vec3f from = this->dyna.actor.world.pos;
        CollisionPoly* poly = NULL;
        s32 bgId = BGCHECK_SCENE;

        from.y = this->surfaceY;
        this->sinkFloorY = BgCheck_EntityRaycastFloor4(&play->colCtx, &poly, &bgId, &this->dyna.actor, &from);
    }
    this->sinkTicks = 1;
    this->speed = 0.0f;
    this->yawVel = 0;
    this->throttle = 0.0f;
    Audio_PlayActorSound2(&this->dyna.actor, NA_SE_EV_WOODBOX_BREAK);
    Audio_PlayActorSound2(&this->dyna.actor, NA_SE_EV_DIVE_INTO_WATER_L);
    EffectSsGSplash_Spawn(play, &this->dyna.actor.world.pos, NULL, NULL, 0, 600);
    RsBoat_Mark(this, "capsize");
}

// The render setup a boat's list is drawn after: the opaque pass's, or, faded, the translucent pass's.
static void RsBoat_SetupDL(GraphicsContext* gfxCtx, s32 fade) {
    if (fade > 0) {
        Gfx_SetupDL_25Xlu(gfxCtx);
    } else {
        Gfx_SetupDL_25Opa(gfxCtx);
    }
}

// `boat sinkfade on`: the first prototype's sink, a short drop that fades as it goes (RsBoat.h).
static s32 RsBoat_SinkFades(void) {
    return CVarGetInteger(CVAR_RS_BOAT_SINK_FADE, 0) != 0;
}

// How far a sinking hull has faded, for gSPFade: through the bed, never. Under `boat sinkfade on`, the first
// prototype's: 0 until RS_BOAT_SINK_FADE_FROM of the way down, then all the way (255) by RS_BOAT_SINK_FADE_TO, ahead of
// its removal at the end.
#define RS_BOAT_SINK_FADE_FROM 0.25f
#define RS_BOAT_SINK_FADE_TO 0.85f
static u8 RsBoat_SinkFade(const RsBoat* this) {
    const f32 t = (f32)this->sinkTicks / (f32)RS_BOAT_SINK_TICKS;

    if (!RsBoat_SinkFades()) {
        return 0;
    }
    return (u8)(CLAMP((t - RS_BOAT_SINK_FADE_FROM) / (RS_BOAT_SINK_FADE_TO - RS_BOAT_SINK_FADE_FROM), 0.0f, 1.0f) *
                255.0f);
}

// How far below the surface the hull is `ticks` into its sink: gathering speed at RS_BOAT_SINK_ACCEL up to
// RS_BOAT_SINK_SPEED, then steady.
static f32 RsBoat_SinkDepth(s32 ticks) {
    const f32 rampTicks = RS_BOAT_SINK_SPEED / RS_BOAT_SINK_ACCEL;
    const f32 n = (f32)ticks;

    if (n <= rampTicks) {
        return 0.5f * RS_BOAT_SINK_ACCEL * n * n;
    }
    return 0.5f * RS_BOAT_SINK_ACCEL * rampTicks * rampTicks + RS_BOAT_SINK_SPEED * (n - rampTicks);
}

// Gone under: stowed (the player's own; the store already has it wrecked) or killed (a fixture). `reason` says why now.
static void RsBoat_Sunk(RsBoat* this, const char* reason) {
    char line[200];

    RsBoat_Mark(this, "sunk");
    snprintf(line, sizeof(line), "rs_boat event=sunk_reason reason=%s ticks=%d y=%d floor=%d reach=%d kind=%s",
             reason, this->sinkTicks, (int)lroundf(this->dyna.actor.world.pos.y), (int)lroundf(this->sinkFloorY),
             (int)lroundf(RsBoat_KindReach(this->kind)), RsBoat_KindName(this->kind));
    RsAgent_Marker(line);
    if (this->owned) {
        RsBoatDock_Stow(this->kind); // kills it
    } else {
        Actor_Kill(&this->dyna.actor);
    }
}

// One tick of going under: the roll toward its side, easing in, and the drop.
static void RsBoat_Sink(RsBoat* this, PlayState* play) {
    Actor* thisx = &this->dyna.actor;
    const s32 fades = RsBoat_SinkFades();
    const f32 t = CLAMP((f32)this->sinkTicks / (f32)(fades ? RS_BOAT_SINK_TICKS : RS_BOAT_SINK_ROLL_TICKS), 0.0f, 1.0f);
    const f32 ease = t * (2.0f - t);

    this->timer++;
    this->linkAboard = 0;
    thisx->shape.rot.z = (s16)(this->roll + (s16)(0x3800 * ease));
    thisx->shape.rot.x = (s16)(this->pitch * (1.0f - ease));
    thisx->world.pos.y =
        this->surfaceY - (fades ? RS_BOAT_SINK_DEPTH * t * t : RsBoat_SinkDepth(this->sinkTicks));
    // Rings where it went down, while it is still near the surface.
    if ((this->sinkTicks % 8) == 0 && this->sinkTicks <= RS_BOAT_SINK_TICKS) {
        Vec3f ring = thisx->world.pos;

        ring.y = this->surfaceY;
        EffectSsGRipple_Spawn(play, &ring, (s16)(RsBoat_KindHalfLength(this->kind) * 2.0f), 1200, 0);
    }
    this->sinkTicks++;
    if (fades) {
        if (this->sinkTicks > RS_BOAT_SINK_TICKS) {
            RsBoat_Sunk(this, "faded");
        }
    } else if (thisx->world.pos.y + RsBoat_KindReach(this->kind) < this->sinkFloorY) {
        RsBoat_Sunk(this, "under_bed");
    } else if (this->sinkTicks > RS_BOAT_SINK_CAP_TICKS) {
        RsBoat_Sunk(this, "cap");
    }
}

// --- actor --------------------------------------------------------------------------------------

void RsBoat_Init(Actor* thisx, PlayState* play) {
    RsBoat* this = (RsBoat*)thisx;

    this->kind = CLAMP(thisx->params & 0xFF, 0, RS_BOAT_KIND_COUNT - 1);
    this->owned = (thisx->params & RS_BOAT_PARAM_OWNED) != 0;
    if (!sHulls[this->kind].built) {
        RsBoat_BuildHull(this->kind);
    }
    // Link's draped shadow's deck map, read from the archive now, inside the scene's load, rather than as he first
    // steps aboard: ~40-60 ms a kind in Debug, once a session (#267).
    (void)RsVehicleDeck_FromArchive(sRsBoatKinds[this->kind].list, sRsBoatDeckSkip);
    // The draw cull's radius likewise, read from the same archive here rather than on the first tick (#293).
    (void)RsBoat_KindReach(this->kind);

    Actor_SetScale(thisx, 1.0f);
    // Position and yaw: the engine's moving-platform path carries Link along and turns him with the hull.
    DynaPolyActor_Init(&this->dyna, DPM_UNK3);
    this->dyna.bgId = DynaPoly_SetBgActor(play, &play->colCtx.dyna, thisx, &sHulls[this->kind].col);

    thisx->shape.rot.x = 0;
    thisx->shape.rot.z = 0;
    thisx->world.rot = thisx->shape.rot;
    // Targetable from the whole deck and the water just around it: RsBoat_Update makes attention measure from
    // the tiller, and the skiff's bow is ~200 from it, inside range 240 (mode 8). The sloop's is ~320: locked on
    // from its bow half, A does not reach the tiller.
    thisx->targetMode = 8;
    thisx->uncullZoneForward = 4000.0f;
    thisx->uncullZoneScale = 300.0f;
    thisx->uncullZoneDownward = 300.0f;

    this->helm = 0;
    this->speed = 0.0f;
    this->tiller = 0.0f;
    this->rudder = 0.0f;
    this->yawVel = 0;
    this->timer = 0;
    this->blocked = RS_BOAT_BLOCK_NONE;
    this->blockCount = 0;
    this->touch = RS_BOAT_BLOCK_NONE;
    this->touchCount = 0;
    this->markedBlock = RS_BOAT_BLOCK_NONE;
    this->freeTicks = 0;
    this->helmPress = 0;
    this->linkAboard = 0;
    this->lift = 0.0f;
    this->floorLow = RsBoat_DeckY(this);
    this->railPush = 0;
    this->railGrace = 0;
    this->railPushHands = 0;
    this->throttle = 0.0f;
    this->wakeRun = 0.0f;
    this->wakeSide = 1;
    this->wakeRings = 0;
    this->wakeHeld = 0;
    this->wakeFoam = 0;
    this->culled = 0;
    memset(this->facilityPose, 0xFF, sizeof(this->facilityPose)); // -1: no pose drawn yet (#291)
    for (s32 r = 0; r < RS_BOAT_FACILITY_POSE_ROWS; r++) {
        this->facilityPart[r] = -1.0f; // no part drawn yet
    }
    this->cam.subCamId = SUBCAM_NONE;
    this->sinkTicks = 0;
    RsBoatHealth_InitBoat(this);
    this->speedMod.share = 1.0f;
    this->speedMod.burst = 0.0f;
    this->hazardIn = 0;
    this->hazardHarm = 0;
    memset(this->hazardTicks, 0, sizeof(this->hazardTicks));
    memset(this->hazardHits, 0, sizeof(this->hazardHits));
    this->surfaceY = thisx->world.pos.y;
    this->onWater = RsBoat_SurfaceBox(play, thisx->world.pos.x, thisx->world.pos.z, &this->surfaceY, thisx,
                                      &this->waterBox);
    if (this->onWater) {
        thisx->world.pos.y = this->surfaceY;
    }
    RsBoat_Mark(this, "spawn");
}

void RsBoat_Destroy(Actor* thisx, PlayState* play) {
    RsBoat* this = (RsBoat*)thisx;

    // Removed with Link at the helm (put away, a scene change, gone under): every let-go is RsBoat_LetGo. No refuge on a
    // boat that is going.
    if (this->helm) {
        RsBoat_LetGo(this, play, 0);
    }
    DynaPoly_DeleteBgActor(play, &play->colCtx.dyna, this->dyna.bgId);
}

// Reads the helm's inputs: the pad, or the agent loop's override. Throttle and turn are -1..1.
//
// The stick does both (#262 point 3): how far it is pushed is the throttle, which way it points scales it ahead,
// astern or to nothing (RS_BOAT_ARC_*), and its left-right is the tiller. So up-left at the rim is full ahead and
// full left, and straight left only turns. A is left free for something else at the helm.
// Not RsSteer_ReadStick, the same split: `boat tune steps` rounds the push before the arc scales it, which that
// split's output cannot be rounded back into.
static void RsBoat_ReadHelm(RsBoat* this, PlayState* play, f32* throttle, f32* turn, s32* letGo) {
    Input* input = &play->state.input[0];
    const f32 stickX = (f32)input->cur.stick_x;
    const f32 stickY = (f32)input->cur.stick_y;
    const s32 steps = (s32)lroundf(RsBoat_Tune(RS_BOAT_TUNE_STEPS));
    f32 amount;

    *letGo = (input->press.button & BTN_B) != 0;
    if (gRsBoatDrive.ticks > 0) {
        gRsBoatDrive.ticks--;
        *throttle = gRsBoatDrive.throttle;
        *turn = gRsBoatDrive.turn;
        return;
    }
    amount = CLAMP((sqrtf(stickX * stickX + stickY * stickY) - RS_BOAT_STICK_DEAD) /
                       (RS_BOAT_STICK_FULL - RS_BOAT_STICK_DEAD),
                   0.0f, 1.0f);
    // Steps round up, so the lightest push past the dead zone is the first step rather than nothing.
    if (steps > 0 && amount > 0.0f) {
        amount = ceilf(amount * (f32)steps - 0.001f) / (f32)steps;
    }
    if (stickY > 0.0f) {
        *throttle = amount * CLAMP((RS_BOAT_ARC_AHEAD_END - fabsf(atan2f(stickX, stickY))) /
                                       (RS_BOAT_ARC_AHEAD_END - RS_BOAT_ARC_AHEAD_FULL),
                                   0.0f, 1.0f);
    } else if (stickY < 0.0f) {
        *throttle = -amount * CLAMP((RS_BOAT_ARC_ASTERN_END - fabsf(atan2f(stickX, -stickY))) /
                                        (RS_BOAT_ARC_ASTERN_END - RS_BOAT_ARC_ASTERN_FULL),
                                    0.0f, 1.0f);
    } else {
        *throttle = 0.0f;
    }
    // Stick left is a positive turn: yaw grows counter-clockwise seen from above, which is Link's left.
    *turn = CLAMP(-stickX / RS_BOAT_STICK_FULL, -1.0f, 1.0f);
}

// One tick's move, (nextX, nextZ, nextYaw), against the shore. Pushed out of it if it can be, keeping only the
// speed the shore leaves: a head-on stop loses its way, a graze keeps the part along the bank. If no push clears
// it in one tick, the pushed move is still taken when it leaves the hull less deep in trouble than it is now, so
// a hull that is already on the bank (put down there, or a bank that moved) works its way off over a few ticks.
// Failing that, the move alone and the turn alone are tried, and taken if they fit or leave it less deep - so a
// hull touching land can always drive off it.
static void RsBoat_Move(RsBoat* this, PlayState* play, f32 nextX, f32 nextZ, s16 nextYaw) {
    Actor* thisx = &this->dyna.actor;
    f32 x = nextX;
    f32 z = nextZ;
    f32 left;
    s32 touched;
    s32 cleared;
    RsBoatContact now;

    now.total = 0.0f;
    this->blocked = RS_BOAT_BLOCK_NONE;
    cleared = RsBoat_Settle(this, play, &x, &z, nextYaw, &touched, &left);
    if (!cleared) {
        RsBoat_Evaluate(this, play, thisx->world.pos.x, thisx->world.pos.z, thisx->shape.rot.y, &now);
    }
    // Whatever the probes say, the centre stays on the boat's water. A hull already half off it took a move that left
    // it less deep in trouble with the centre over the edge, and a boat off its water settles on the ground: in Lake
    // Hylia, 300 down on the lakebed past the main box's west edge, with Link aboard.
    if ((cleared || left < now.total - 0.01f) && RsBoat_WaterAt(this, play, x, z)) {
        if (touched != RS_BOAT_BLOCK_NONE) {
            const f32 along =
                (x - thisx->world.pos.x) * Math_SinS(nextYaw) + (z - thisx->world.pos.z) * Math_CosS(nextYaw);

            if (along * this->speed <= 0.0f) {
                this->speed = 0.0f;
            } else if (fabsf(along) < fabsf(this->speed)) {
                this->speed = along;
            }
            this->touch = touched;
            this->touchCount++;
        }
        thisx->world.pos.x = x;
        thisx->world.pos.z = z;
        thisx->shape.rot.y = nextYaw;
        // A crawl against the shore fits for a tick or two between refusals; only a run of moves re-arms.
        if (++this->freeTicks > RS_BOAT_FREE_TICKS) {
            this->markedBlock = RS_BOAT_BLOCK_NONE;
        }
        return;
    }

    {
        s32 moved = 0;

        x = thisx->world.pos.x + Math_SinS(thisx->shape.rot.y) * this->speed;
        z = thisx->world.pos.z + Math_CosS(thisx->shape.rot.y) * this->speed;
        if (this->speed != 0.0f && RsBoat_WaterAt(this, play, x, z) &&
            RsBoat_Improves(this, play, x, z, thisx->shape.rot.y, now.total)) {
            thisx->world.pos.x = x;
            thisx->world.pos.z = z;
            moved = 1;
        } else if (this->yawVel != 0 &&
                   RsBoat_Improves(this, play, thisx->world.pos.x, thisx->world.pos.z, nextYaw, now.total)) {
            thisx->shape.rot.y = nextYaw;
        }
        this->blocked = touched;
        if (!moved) {
            this->speed = 0.0f;
        }
        this->freeTicks = 0;
        this->blockCount++;
        if (touched != this->markedBlock) {
            this->markedBlock = touched;
            RsBoat_Mark(this, "blocked");
        }
    }
}

// --- the wake (#268) ----------------------------------------------------------------------------
//
// Link's swim ring (func_8083D6EC: radius 100 growing to 500, one per 15 units his waist moves, jittered) scaled to a
// hull. Rings do not move once spawned (the ripple zeroes its velocity), so a trail of them is where the hull has
// been, and the oldest have grown the most: the bow wave's two lines widen behind the boat by themselves.

// z_effect_soft_sprite.c's, which no header declares: the table, and EffectSs_FindSlot's counts.
extern EffectSsInfo sEffectSsInfo;
extern s32 gEffectSsYielded;
extern s32 gEffectSsEvicted;
extern s32 gEffectSsRefused;
extern s32 gEffectSsPeak;

// Every wake effect spawns at the lowest priority there is, EFFECT_SS_PRIORITY_YIELD in z_effect_soft_sprite.c: on a full
// table EffectSs_FindSlot gives a wake effect's slot to any other spawn before it looks at anyone else's.
#define RS_BOAT_WAKE_PRIORITY 255

#define RS_BOAT_WAKE_RADIUS 150      // a ring's first radius (EffectSsGRipple's units) behind the skiff at size 1
#define RS_BOAT_WAKE_BEAM 51.0f      // the skiff's widest outerHw: a hull's rings scale with its own over this
#define RS_BOAT_WAKE_MIN_SCALE 0.67f // never smaller than Link's swim ring (100) at size 1: the raft's beam alone gives 71
#define RS_BOAT_WAKE_BEHIND 6.0f     // how far past the trailing end of the hull a ring starts
#define RS_BOAT_WAKE_QUARTER 0.6f    // with two lines, how far out each is, a share of the trailing end's half-width
#define RS_BOAT_WAKE_SHOULDER 0.25f  // where the bow wave starts, that share of the hull's length back from the bow
#define RS_BOAT_WAKE_BOW_SIZE 0.6f   // a bow-wave ring's size, a share of the trail's
#define RS_BOAT_WAKE_JITTER 8.0f     // the spread in x and z, half of it either way, at size 1 on the skiff (Link's: 10)
#define RS_BOAT_WAKE_MIN_SPEED 0.5f  // slower than this is drifting (a push off the bank), not under way
#define RS_BOAT_WAKE_FOAM_EVERY 3    // at foam speed, a splash with every third trail ring
#define RS_BOAT_WAKE_FOAM_SCALE 300  // the splash's scale behind the skiff at size 1 (Link's at a swim is ~250-350)

const EffectSs* RsBoat_EffectSlot(s32 index) {
    return (index >= 0 && index < sEffectSsInfo.tableSize && sEffectSsInfo.table[index].life != -1)
               ? &sEffectSsInfo.table[index]
               : NULL;
}

void RsBoat_EffectPool(RsBoatEffectPool* pool) {
    s32 i;

    memset(pool, 0, sizeof(*pool));
    pool->size = sEffectSsInfo.tableSize;
    for (i = 0; i < sEffectSsInfo.tableSize; i++) {
        const EffectSs* e = RsBoat_EffectSlot(i);

        if (e != NULL) {
            pool->used++;
            pool->ripples += e->type == EFFECT_SS_G_RIPPLE ? 1 : 0;
            pool->wake += e->priority == RS_BOAT_WAKE_PRIORITY ? 1 : 0;
        }
    }
    pool->yielded = gEffectSsYielded;
    pool->evicted = gEffectSsEvicted;
    pool->refused = gEffectSsRefused;
    pool->peak = gEffectSsPeak;
}

void RsBoat_EffectPoolResetPeak(void) {
    gEffectSsPeak = 0;
}

// 1 when the pool has more than the reserve free; else counts the effect as held back and returns 0. A wake effect
// that could only spawn by taking a slot is better not spawned (its own would be the one taken), and the reserve
// keeps a burst of other effects from having to evict the wake's to start.
static s32 RsBoat_WakeRoomElseHold(RsBoat* this) {
    RsBoatEffectPool pool;

    RsBoat_EffectPool(&pool);
    if (pool.size - pool.used > (s32)lroundf(RsBoat_WakeTune(RS_BOAT_WAKE_RESERVE))) {
        return 1;
    }
    this->wakeHeld++;
    return 0;
}

// Where a wake effect at (lx, lz) in boat space lands on the water, jittered; 0 when that is not the boat's water
// (a ring on the bank would draw on the ground).
static s32 RsBoat_WakePos(RsBoat* this, PlayState* play, f32 lx, f32 lz, f32 jitter, Vec3f* pos) {
    const Actor* thisx = &this->dyna.actor;

    RsBoat_LocalToWorld(thisx->world.pos.x, thisx->world.pos.z, thisx->shape.rot.y, lx + Rand_CenteredFloat(jitter),
                        lz + Rand_CenteredFloat(jitter), &pos->x, &pos->z);
    pos->y = this->surfaceY;
    return RsBoat_InOwnBox(this, play, pos->x, pos->z);
}

// EffectSsGRipple_Spawn's ring, at the wake's priority rather than its 128.
static void RsBoat_WakeRing(RsBoat* this, PlayState* play, f32 lx, f32 lz, f32 jitter, f32 radius, f32 grow) {
    EffectSsGRippleInitParams ring;

    if (RsBoat_WakePos(this, play, lx, lz, jitter, &ring.pos) && RsBoat_WakeRoomElseHold(this)) {
        ring.radius = (s16)radius;
        ring.radiusMax = (s16)MIN(radius * grow, 32000.0f);
        ring.life = 0;
        EffectSs_Spawn(play, EFFECT_SS_G_RIPPLE, RS_BOAT_WAKE_PRIORITY, &ring);
        this->wakeRings++;
    }
}

// EffectSsGSplash_Spawn's splash, the plain white one (type 0), at the wake's priority.
static void RsBoat_WakeSplash(RsBoat* this, PlayState* play, f32 lz, f32 jitter, f32 scale) {
    EffectSsGSplashInitParams splash;

    memset(&splash, 0, sizeof(splash));
    if (RsBoat_WakePos(this, play, 0.0f, lz, jitter, &splash.pos) && RsBoat_WakeRoomElseHold(this)) {
        splash.type = 0;
        splash.scale = (s16)scale;
        splash.customColor = false;
        EffectSs_Spawn(play, EFFECT_SS_G_SPLASH, RS_BOAT_WAKE_PRIORITY, &splash);
        this->wakeRings++;
    }
}

static f32 RsBoat_Beam(const RsBoatKind* kind) {
    const s32 n = RsBoat_NumStations(kind);
    f32 beam = 0.0f;
    s32 i;

    for (i = 0; i < n; i++) {
        beam = MAX(beam, kind->stations[i].outerHw);
    }
    return beam;
}

// After the tick's move: `moved` is how far the hull's centre went (xz), whatever pushed it.
static void RsBoat_Wake(RsBoat* this, PlayState* play, f32 moved) {
    const RsBoatKind* kind = &sRsBoatKinds[this->kind];
    const s32 n = RsBoat_NumStations(kind);
    const f32 spacing = RsBoat_WakeTune(RS_BOAT_WAKE_SPACING);
    const f32 foam = RsBoat_WakeTune(RS_BOAT_WAKE_FOAM);
    const s32 ahead = this->speed > 0.0f;
    const RsBoatStation* end = ahead ? &kind->stations[0] : &kind->stations[n - 1];
    f32 share;
    f32 scale;
    f32 radius;
    f32 grow;
    f32 endZ;

    if (RsBoat_WakeTune(RS_BOAT_WAKE_ON) < 0.5f || !this->onWater || fabsf(this->speed) < RS_BOAT_WAKE_MIN_SPEED) {
        this->wakeRun = 0.0f;
        return;
    }
    this->wakeRun += moved;
    if (this->wakeRun < spacing) {
        return;
    }
    // A lurch (pushed off a bank) owes one ring, not a burst.
    this->wakeRun = MIN(this->wakeRun - spacing, spacing);
    this->wakeSide = -this->wakeSide;

    share = CLAMP(fabsf(this->speed) / MAX(RsBoat_TopSpeed(this), 1.0f), 0.0f, 1.0f);
    scale = RsBoat_WakeTune(RS_BOAT_WAKE_SIZE) * MAX(RsBoat_Beam(kind) / RS_BOAT_WAKE_BEAM, RS_BOAT_WAKE_MIN_SCALE);
    radius = (f32)RS_BOAT_WAKE_RADIUS * scale;
    grow = 1.0f + (RsBoat_WakeTune(RS_BOAT_WAKE_GROW) - 1.0f) * (0.5f + 0.5f * share);

    // The trail, off the trailing end: the stern going ahead, the bow astern.
    endZ = ahead ? end->z - RS_BOAT_WAKE_BEHIND : end->z + RS_BOAT_WAKE_BEHIND;
    RsBoat_WakeRing(this, play,
                    lroundf(RsBoat_WakeTune(RS_BOAT_WAKE_LINES)) >= 2
                        ? (f32)this->wakeSide * end->outerHw * RS_BOAT_WAKE_QUARTER
                        : 0.0f,
                    endZ, RS_BOAT_WAKE_JITTER * scale, radius, grow);

    // The bow wave, going ahead: centred on the hull's side at the shoulder, its outer half on the open water.
    if (ahead && RsBoat_WakeTune(RS_BOAT_WAKE_BOW) >= 0.5f) {
        const f32 bowZ = kind->stations[n - 1].z - RS_BOAT_WAKE_SHOULDER * (kind->stations[n - 1].z - kind->stations[0].z);

        RsBoat_WakeRing(this, play, (f32)this->wakeSide * RsBoat_OuterHwAt(kind, bowZ), bowZ,
                        RS_BOAT_WAKE_JITTER * scale * RS_BOAT_WAKE_BOW_SIZE, radius * RS_BOAT_WAKE_BOW_SIZE, grow);
    }

    // Foam near top speed: a splash at the trailing end, sparingly.
    if (foam > 0.0f && share >= foam - 0.001f) {
        if (++this->wakeFoam % RS_BOAT_WAKE_FOAM_EVERY == 0) {
            RsBoat_WakeSplash(this, play, endZ, RS_BOAT_WAKE_JITTER * scale, RS_BOAT_WAKE_FOAM_SCALE * scale);
        }
    } else {
        this->wakeFoam = 0;
    }
}

// The draw cull (#293). An idle boat costs its whole draw every rendered frame wherever it is, behind the camera too:
// the interpreter walks and lights every vertex before it rejects a triangle off screen (~0.9 ms a frame for a sloop
// in Release). So RsBoat_Draw leaves out a boat nobody is aboard when no part of it can be on screen. Its update is
// never culled: it still bobs, keeps its collision, follows the save and stays boardable.
s32 RsBoat_CullApplies(const RsBoat* this) {
    return gRsBoatCull && !this->linkAboard && !this->helm && !gRsBoatTestWater.active;
}

s32 RsBoat_Drawn(const RsBoat* this) {
    return this->dyna.actor.isDrawn && !this->culled;
}

// Whether the sphere of the kind's reach around the boat is wholly outside this frame's view. Asked in the draw, so the
// view is this tick's (Play_Draw builds viewProjectionMtxF before Actor_DrawAll), and exactly: each of the six planes
// comes from the matrix itself (Gribb and Hartmann: in clip space the view is -w <= x, y, z <= w, so a plane is the w
// row plus or minus the x, y or z row). Not vanilla's culling volume, which measures one margin in clip space and so
// cannot hold a sphere: it assumes a 4:3 screen, and its top and bottom need reach / sin(fovy / 2), not the reach.
// Fast3D widens the 4:3 projection to the window, so the sides reach to the aspect over 4:3 times w, as SoH's own
// widescreen culling reads it (Ship_CalcShouldDrawAndUpdate). Every edge is padded by RS_BOAT_CULL_EDGE_PAD for the
// frames interpolated between ticks, which turn the camera from this tick's view toward the next.
static s32 RsBoat_OffScreen(const RsBoat* this, PlayState* play) {
    static const s8 sRow[6] = { 0, 0, 1, 1, 2, 2 }; // left, right (x); bottom, top (y); near, far (z)
    const MtxF* m = &play->viewProjectionMtxF;
    const Actor* a = &this->dyna.actor;
    const f32 rows[4][4] = { { m->xx, m->xy, m->xz, m->xw },
                             { m->yx, m->yy, m->yz, m->yw },
                             { m->zx, m->zy, m->zz, m->zw },
                             { m->wx, m->wy, m->wz, m->ww } };
    // Actor_Draw's origin: the position plus the shape's lift.
    const f32 at[3] = { a->world.pos.x, a->world.pos.y + a->shape.yOffset * a->scale.y, a->world.pos.z };
    const f32 reach = RsBoat_KindReach(this->kind);
    const f32 wide = MAX(OTRGetAspectRatio() / (4.0f / 3.0f), 1.0f) * (1.0f + RS_BOAT_CULL_EDGE_PAD);
    const f32 tall = 1.0f + RS_BOAT_CULL_EDGE_PAD;
    s32 i;

    for (i = 0; i < 6; i++) {
        const f32* row = rows[sRow[i]];
        const f32 sign = (i & 1) ? -1.0f : 1.0f;
        const f32 w = i < 2 ? wide : (i < 4 ? tall : 1.0f);
        const f32 nx = w * rows[3][0] + sign * row[0];
        const f32 ny = w * rows[3][1] + sign * row[1];
        const f32 nz = w * rows[3][2] + sign * row[2];
        const f32 side = nx * at[0] + ny * at[1] + nz * at[2] + w * rows[3][3] + sign * row[3];

        if (side < -reach * sqrtf(SQ(nx) + SQ(ny) + SQ(nz))) {
            return 1;
        }
    }
    return 0;
}

void RsBoat_Update(Actor* thisx, PlayState* play) {
    RsBoat* this = (RsBoat*)thisx;
    const RsBoatHull* hull = &sHulls[this->kind];
    Player* player = GET_PLAYER(play);
    Input* input = &play->state.input[0];
    f32 top;
    f32 rate;
    f32 throttle = 0.0f;
    f32 turn = 0.0f;
    s32 letGo = 0;
    f32 target;
    f32 bob;
    s16 nextYaw;
    s32 aDown = (input->cur.button & BTN_A) != 0;

    if (this->sinkTicks > 0) {
        RsBoat_Sink(this, play);
        return;
    }
    // No lag to make up for when drawing: DynaPoly_Setup runs between the BG and Player categories and takes the
    // hull's transform as this tick left it, so Player carries Link by this tick's move, not last tick's.
    this->timer++;
    // Read before Player's update this tick, so it is where Link stood last tick: Player asks when he leaves the
    // ground whether the floor he left was a boat (RsBoat_LinkWasAboard).
    this->linkAboard = RsBoat_LinkOnDeck(this, player);
    // The hazard waters under its helm (#285): their slowdown is in this tick's top speed, and their hits land now.
    RsBoatHazard_Tick(this, play);
    if (this->sinkTicks > 0) {
        return; // a hit capsized it
    }
    top = RsBoat_TopSpeed(this);
    if (sHulls[this->kind].interiorHands != (CVarGetInteger(CVAR_RS_BOAT_INTERIOR_CLIMB, RS_BOAT_INTERIOR_CLIMB_DEFAULT) != 0)) {
        RsBoat_SetInteriorClimb(&sHulls[this->kind], CVarGetInteger(CVAR_RS_BOAT_INTERIOR_CLIMB, RS_BOAT_INTERIOR_CLIMB_DEFAULT) != 0);
    }
    // A facility fitted or taken off since last tick (`boat fit`) puts its box in or out of the hull's collision, and
    // the dyna pool takes it next tick (func_8003EE6C marks it stale, as Bg_Sst_Floor does after changing its own).
    if (RsBoat_FitFacilityBoxes(this->kind)) {
        func_8003EE6C(play, &play->colCtx.dyna);
    }
    RsBoat_CountRailPush(this, play, player);

    // The tiller is targetable while the helm is free: the arrow and the lock-on ride over the post at head
    // height. Off at the helm, so the Z search skips it and the leash drops a lock held through the take.
    if (this->helm) {
        thisx->flags &= ~ACTOR_FLAG_ATTENTION_ENABLED;
    } else {
        thisx->flags |= ACTOR_FLAG_ATTENTION_ENABLED;
    }
    RsBoat_HelmPos(this, &thisx->focus.pos);
    thisx->focus.pos.y += 40.0f;
    thisx->focus.rot = thisx->shape.rot;
    // Attention reads its distance and its "in front of Link" angle off these, which Actor_UpdateAll measured
    // from the hull's centre - so walking toward the stern put the centre behind him and the tiller dropped
    // out of the Z search, while turning away from it brought it back. Measured from the tiller instead; the
    // attention search and the lock-on leash run after every actor's update. Nothing else here reads them.
    {
        Vec3f tiller;

        RsBoat_HelmPos(this, &tiller);
        thisx->xzDistToPlayer = Math_Vec3f_DistXZ(&tiller, &player->actor.world.pos);
        thisx->yDistToPlayer = player->actor.world.pos.y - tiller.y;
        thisx->xyzDistToPlayerSq = SQ(thisx->xzDistToPlayer) + SQ(thisx->yDistToPlayer);
        thisx->yawTowardsPlayer = Math_Vec3f_Yaw(&tiller, &player->actor.world.pos);
    }

    // Take the helm: a fresh A press with the tiller in reach (on deck, free to, close enough or locked on),
    // and no textbox wanting the A.
    if (!this->helm && aDown && !this->helmPress && RsBoat_TillerReachable(this, player) &&
        Message_GetState(&play->msgCtx) == TEXT_STATE_NONE) {
        RsBoat_SetHelm(this, play, 1);
    }
    this->helmPress = aDown;

    if (this->helm) {
        Vec3f helm;

        RsBoat_ReadHelm(this, play, &throttle, &turn, &letGo);
        // Hurt, dead, or shoved off the tiller (a bomb's blast moves him even with his input off): any of
        // them lets go, as falling off the deck does.
        RsBoat_HelmPos(this, &helm);
        if (letGo || RsSteer_Knocked(player, &helm, RS_BOAT_HELM_KNOCKED) || !RsBoat_LinkOnDeck(this, player)) {
            RsBoat_SetHelm(this, play, 0);
            throttle = 0.0f;
            turn = 0.0f;
        }
    }
    this->throttle = throttle;

    // Speed toward the throttle's target: braking while the stick opposes the way the boat moves, gaining toward a
    // higher target, coasting toward a lower one. The tiller eases toward the stick, and turns harder with way on.
    target = throttle > 0.0f ? throttle * top
                             : throttle * top *
                                   (RsBoat_Tune(RS_BOAT_TUNE_REVERSE) > 0.0f ? RsBoat_Tune(RS_BOAT_TUNE_REVERSE)
                                                                            : sRsBoatKinds[this->kind].reverseShare);
    if ((this->speed > 0.0f && target < 0.0f) || (this->speed < 0.0f && target > 0.0f)) {
        rate = RsBoat_Tune(RS_BOAT_TUNE_BRAKE);
    } else if (fabsf(target) > fabsf(this->speed)) {
        RsBoatFitStats fit;
        RsBoatFit_Stats(this->kind, &fit); // its sails' acceleration, when a tier sets one; else the knob's
        rate = fit.accel > 0.0f ? fit.accel : RsBoat_Tune(RS_BOAT_TUNE_ACCEL);
    } else {
        rate = RsBoat_Tune(RS_BOAT_TUNE_DRAG);
    }
    Math_StepToF(&this->speed, target, rate);
    this->tiller += (turn - this->tiller) * RS_BOAT_TILLER_EASE;
    this->rudder += ((this->speed < -RS_BOAT_RUDDER_ASTERN ? -this->tiller : this->tiller) - this->rudder) *
                    RS_BOAT_RUDDER_EASE;
    this->yawVel = (s16)(this->tiller * RsBoat_TurnRate(this, this->speed));

    // The surface under the hull's centre. Off the water the boat does not move, and settles on whatever is
    // under its keel (beached; or Lake Hylia drained under it).
    if (this->onWater && RsBoat_InOwnBox(this, play, thisx->world.pos.x, thisx->world.pos.z)) {
        this->surfaceY = (f32)play->colCtx.colHeader->waterBoxes[this->waterBox].ySurface;
    } else {
        this->onWater = RsBoat_SurfaceBox(play, thisx->world.pos.x, thisx->world.pos.z, &this->surfaceY, thisx,
                                          &this->waterBox);
    }
    if (!this->onWater) {
        Vec3f above = thisx->world.pos;
        CollisionPoly* poly = NULL;
        s32 bgId = BGCHECK_SCENE;
        f32 groundY;

        above.y += RsBoat_DeckY(this) + RS_BOAT_HEADROOM;
        groundY = BgCheck_EntityRaycastFloor4(&play->colCtx, &poly, &bgId, thisx, &above);
        if (groundY > BGCHECK_Y_MIN) {
            thisx->world.pos.y = groundY - RS_BOAT_KEEL_Y;
        }
        this->speed = 0.0f;
    }

    nextYaw = (s16)(thisx->shape.rot.y + this->yawVel);
    {
        const f32 fromX = thisx->world.pos.x;
        const f32 fromZ = thisx->world.pos.z;

        if (this->onWater && (this->speed != 0.0f || this->yawVel != 0)) {
            RsBoat_Move(this, play, thisx->world.pos.x + Math_SinS(nextYaw) * this->speed,
                        thisx->world.pos.z + Math_CosS(nextYaw) * this->speed, nextYaw);
        }
        RsBoat_Wake(this, play, sqrtf(SQ(thisx->world.pos.x - fromX) + SQ(thisx->world.pos.z - fromZ)));
    }
    thisx->world.rot.y = thisx->shape.rot.y;
    if (this->helm) {
        RsBoat_CamUpdate(this, play, player);
    }

    // Float: the surface plus the bob, and the lift that keeps the rocking floor out of the water. Only the hull
    // moves; the water stays flat.
    this->roll = (s16)(sinf((f32)this->timer * (2.0f * (f32)M_PI / RS_BOAT_ROCK_PERIOD)) * hull->rollAmp);
    this->pitch = (s16)(cosf((f32)this->timer * (2.0f * (f32)M_PI / RS_BOAT_ROCK_PERIOD) * 0.7f) * hull->pitchAmp);
    // The rock tilts the collision too (#262): DynaPoly_Setup takes the hull's whole shape.rot, after this update and
    // before Player's, so the deck under Link rises and falls with the drawn one this same tick.
    thisx->shape.rot.x = this->pitch;
    thisx->shape.rot.z = this->roll;
    bob = sinf((f32)this->timer * (2.0f * (f32)M_PI / RS_BOAT_BOB_PERIOD)) * RS_BOAT_BOB_AMP;
    if (gRsBoatStill) {
        this->roll = this->pitch = 0;
        thisx->shape.rot.x = thisx->shape.rot.z = 0;
        bob = 0.0f;
    }
    this->lift = gRsBoatSmoothFloat && !gRsBoatStill ? RsBoat_SmoothLift(this)
                                                     : MAX(0.0f, RS_BOAT_FLOAT_MARGIN - RsBoat_FloorLow(this, bob));
    this->floorLow = RsBoat_FloorLow(this, bob) + this->lift;
    if (this->onWater) {
        thisx->world.pos.y = this->surfaceY + bob + this->lift;
    }
}

static void RsBoat_DrawBox(GraphicsContext* gfxCtx, Vtx* vtx, u8 r, u8 g, u8 b, u8 topR, u8 topG, u8 topB) {
    OPEN_DISPS(gfxCtx);

    gSPVertex(POLY_OPA_DISP++, (uintptr_t)vtx, RS_BOAT_BOX_VTX, 0);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, topR, topG, topB, 255);
    gSP2Triangles(POLY_OPA_DISP++, 0, 1, 2, 0, 0, 2, 3, 0);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, r, g, b, 255);
    gSP2Triangles(POLY_OPA_DISP++, 4, 5, 6, 0, 4, 6, 7, 0);
    gSP2Triangles(POLY_OPA_DISP++, 8, 9, 10, 0, 8, 10, 11, 0);
    gSP2Triangles(POLY_OPA_DISP++, 12, 13, 14, 0, 12, 14, 15, 0);
    gSP2Triangles(POLY_OPA_DISP++, 16, 17, 18, 0, 16, 18, 19, 0);
    gSP2Triangles(POLY_OPA_DISP++, 20, 21, 22, 0, 20, 22, 23, 0);

    CLOSE_DISPS(gfxCtx);
}

// How far under the test waterbox's surface its sheet is drawn (RsBoat_DrawTestWater).
#define RS_BOAT_TEST_WATER_SINK 2.0f

// The test waterbox's surface: one flat translucent quad in world space, unlit. Every boat draws it, so two boats
// draw it twice; a test fixture can live with that.
static Vtx sTestWaterVtx[4];

static void RsBoat_DrawTestWater(GraphicsContext* gfxCtx) {
    const s16 x0 = (s16)CLAMP(gRsBoatTestWater.x0, -32000.0f, 32000.0f);
    const s16 x1 = (s16)CLAMP(gRsBoatTestWater.x1, -32000.0f, 32000.0f);
    const s16 z0 = (s16)CLAMP(gRsBoatTestWater.z0, -32000.0f, 32000.0f);
    const s16 z1 = (s16)CLAMP(gRsBoatTestWater.z1, -32000.0f, 32000.0f);
    // RS_BOAT_TEST_WATER_SINK under the surface, not on it: the water rings (EffectSsGRipple, the wake's and Link's)
    // draw at the waterbox's surface, and level with this sheet they lost the depth test on about a third of frames,
    // all at once, so a moving boat's wake flickered (sturdy-bassoon#289; 14 of 40 frames blank, 0 of 40 at 2 under).
    const s16 y = (s16)CLAMP(gRsBoatTestWater.y - RS_BOAT_TEST_WATER_SINK, -32000.0f, 32000.0f);

    RsBoat_SetVtx(&sTestWaterVtx[0], x0, y, z0, 0, 127, 0);
    RsBoat_SetVtx(&sTestWaterVtx[1], x1, y, z0, 0, 127, 0);
    RsBoat_SetVtx(&sTestWaterVtx[2], x1, y, z1, 0, 127, 0);
    RsBoat_SetVtx(&sTestWaterVtx[3], x0, y, z1, 0, 127, 0);

    OPEN_DISPS(gfxCtx);

    Gfx_SetupDL_25Xlu(gfxCtx);
    Matrix_Translate(0.0f, 0.0f, 0.0f, MTXMODE_NEW);
    gSPMatrix(POLY_XLU_DISP++, MATRIX_NEWMTX(gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING);
    gDPSetCombineMode(POLY_XLU_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 40, 96, 150, 150);
    gSPVertex(POLY_XLU_DISP++, (uintptr_t)sTestWaterVtx, 4, 0);
    gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 0, 2, 3, 0);
    gSPSetGeometryMode(POLY_XLU_DISP++, G_CULL_BACK | G_LIGHTING);

    CLOSE_DISPS(gfxCtx);
}

_Static_assert(sizeof(Gfx) * 2 == RS_BOAT_RECOLOUR_STRIDE, "a recolour slot is two Gfx (generate_props' RECOLOUR_STRIDE)");

// The textured material a picture's slot calls (#287): the picture lerped over the slot's colour by its alpha (so a
// transparent pixel shows the pattern), then lit by the shade, as the cloth's own PRIMITIVE * SHADE is; the cloth's
// material is two-cycle (generate_props refuses an image on one that is not). An RGBA32 square loaded whole with the
// wide load block, which carries a texel count past the N64's 4096 (the interpreter keeps no TMEM limit), clamped.
// The render tile's shift doubles the cloth's S/T, which are stored at half (RS_BOAT_SAIL_ST_SHIFT). The prim colour
// is set only when the slot recolours: else the cloth's own stays in force. Every material the list calls after it
// sets its own combiner and prim colour (generate_props' look_unreset). Written into `mat`, RS_BOAT_PICTURE_GFX long.
#define RS_BOAT_PICTURE_GFX 14
static void RsBoat_WritePictureMaterial(Gfx* mat, const u8* pixels, s32 coloured, const u8 rgb[3]) {
    Gfx* g = mat;

    gDPPipeSync(g++);
    if (coloured) {
        gDPSetPrimColor(g++, 0, 0, rgb[0], rgb[1], rgb[2], 255);
    }
    gDPSetCombineLERP(g++, TEXEL0, PRIMITIVE, TEXEL0_ALPHA, PRIMITIVE, 0, 0, 0, 1, COMBINED, 0, SHADE, 0, 0, 0, 0,
                      COMBINED);
    gSPTexture(g++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetTextureImage(g++, G_IM_FMT_RGBA, G_IM_SIZ_32b, RS_BOAT_SAIL_SIZE, pixels);
    gDPSetTile(g++, G_IM_FMT_RGBA, G_IM_SIZ_32b, 0, 0, G_TX_LOADTILE, 0, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK,
               G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
    gDPLoadSync(g++);
    gDPLoadBlockWide(g, G_TX_LOADTILE, 0, 0, RS_BOAT_SAIL_SIZE * RS_BOAT_SAIL_SIZE - 1, 0);
    g += 2;
    gDPPipeSync(g++);
    // An RGBA32 tile's line is in 64-bit words of its 16-bit half, as gDPLoadTextureBlock writes it.
    gDPSetTile(g++, G_IM_FMT_RGBA, G_IM_SIZ_32b, (RS_BOAT_SAIL_SIZE * 2 + 7) >> 3, 0, G_TX_RENDERTILE, 0,
               G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, RS_BOAT_SAIL_ST_SHIFT, G_TX_NOMIRROR | G_TX_CLAMP,
               G_TX_NOMASK, RS_BOAT_SAIL_ST_SHIFT);
    gDPSetTileSize(g++, G_TX_RENDERTILE, 0, 0, (RS_BOAT_SAIL_SIZE - 1) << G_TEXTURE_IMAGE_FRAC,
                   (RS_BOAT_SAIL_SIZE - 1) << G_TEXTURE_IMAGE_FRAC);
    gSPEndDisplayList(g++);
}

// The picture materials held for the static bake (#339): one for each picture buffer and the colour under it, so a
// boat's colour table calls the same material every tick and the bake holds its copy (RigidBake_Hold). A material is
// never rewritten: a held copy's table calls it, and a tick's display list is replayed for the frames after it. A
// picture keeps RS_BOAT_PICTURE_PER materials, the most recently drawn: a new colour under it retires the one drawn
// longest ago, and a replaced picture retires all of its own (RsBoat_RetirePicture). RigidBake_Retire drops every copy
// calling a retired material and frees both a few frames later; the next draw makes a new one. So a player can change
// sails as often as they like in a session and the boat stays baked. Two, not one, so that two slots drawing one
// picture in different colours (no boat does today) would each keep theirs rather than evict the other every tick. The
// pixels a material loads are freed as late (RsBoatSail.cpp's kRetireFrames). Only with every slot taken (more than
// any boat's sails need) or the bake switched off is a material built in graph memory each tick, which the bake
// refuses.
#define RS_BOAT_PICTURE_HELD 24
#define RS_BOAT_PICTURE_PER 2

typedef struct {
    const u8* pixels; // NULL: a free slot
    s32 coloured;
    u8 rgb[3];
    u32 used; // sPictureUse when last drawn
    Gfx* mat; // the bake's from RigidBake_Hold on: retired, never freed here
} RsBoatHeldPicture;

static RsBoatHeldPicture sHeldPictures[RS_BOAT_PICTURE_HELD];
static u32 sPictureUse;

static void RsBoat_RetireHeld(RsBoatHeldPicture* h) {
    RigidBake_Retire(h->mat);
    h->pixels = NULL;
    h->mat = NULL;
}

void RsBoat_RetirePicture(const u8* pixels) {
    for (s32 i = 0; i < RS_BOAT_PICTURE_HELD; i++) {
        if (pixels != NULL && sHeldPictures[i].pixels == pixels) {
            RsBoat_RetireHeld(&sHeldPictures[i]);
        }
    }
}

static Gfx* RsBoat_PictureMaterial(GraphicsContext* gfxCtx, const u8* pixels, s32 coloured, const u8 rgb[3]) {
    s32 slot = -1;
    s32 oldest = -1;
    s32 forPixels = 0;
    Gfx* mat = NULL;

    sPictureUse++;
    for (s32 i = 0; i < RS_BOAT_PICTURE_HELD; i++) {
        RsBoatHeldPicture* h = &sHeldPictures[i];

        if (h->pixels == NULL) {
            slot = slot < 0 ? i : slot;
            continue;
        }
        if (h->pixels != pixels) {
            continue;
        }
        // The colour counts only when the slot recolours: else the material carries none.
        if (h->coloured == coloured &&
            (!coloured || (h->rgb[0] == rgb[0] && h->rgb[1] == rgb[1] && h->rgb[2] == rgb[2]))) {
            h->used = sPictureUse;
            return h->mat;
        }
        forPixels++;
        if (oldest < 0 || h->used < sHeldPictures[oldest].used) {
            oldest = i;
        }
    }
    if (forPixels >= RS_BOAT_PICTURE_PER) {
        RsBoat_RetireHeld(&sHeldPictures[oldest]); // drawn longest ago: the colour this picture had before
        slot = oldest;
    }
    if (slot >= 0 && RigidBake_IsOn()) {
        mat = malloc(RS_BOAT_PICTURE_GFX * sizeof(Gfx));
    }
    if (mat == NULL) {
        // Every slot taken, the bake off, or no memory: this tick's own, which the bake refuses to hold.
        mat = Graph_Alloc(gfxCtx, RS_BOAT_PICTURE_GFX * sizeof(Gfx));
        RsBoat_WritePictureMaterial(mat, pixels, coloured, rgb);
        return mat;
    }
    RsBoat_WritePictureMaterial(mat, pixels, coloured, rgb);
    sHeldPictures[slot].pixels = pixels;
    sHeldPictures[slot].coloured = coloured;
    sHeldPictures[slot].rgb[0] = coloured ? rgb[0] : 0;
    sHeldPictures[slot].rgb[1] = coloured ? rgb[1] : 0;
    sHeldPictures[slot].rgb[2] = coloured ? rgb[2] : 0;
    sHeldPictures[slot].used = sPictureUse;
    sHeldPictures[slot].mat = mat;
    RigidBake_Hold(mat);
    return mat;
}

// What fills RS_BOAT_LOOK_SEGMENT for one of the kind's lists (#283): a slot a recoloured material, each a SetPrimColor
// (or a no-op, to leave the material's own colour) and an end. A slot's colour is its look's chosen option when that
// recolours (the sail pattern over the cloth; the jib's, or the sail's when it matches), else its part's fitted tier's,
// the last tier the list knows for one past it. A slot drawing a picture (#287) calls its material instead, which sets
// the same colour under it. With no recolour file (an archive from before tiers) slot 0 is the sail pattern's. Every
// slot the segment can hold is written, the ones past the file's as no-ops, so a list whose file was refused calls
// nothing out of bounds.
static Gfx* RsBoat_RecolourList(GraphicsContext* gfxCtx, s32 kind, const RsBoatRecolour* rc) {
    static const RsBoatRecolourSlot sPatternOnly = { -1, RS_BOAT_LOOK_SAIL_PATTERN, 0, { { 0 } }, -1 };
    static const RsBoatRecolourSlot sNone = { -1, -1, 0, { { 0 } }, -1 };
    Gfx* list = Graph_Alloc(gfxCtx, RS_BOAT_RECOLOUR_MAX_SLOTS * RS_BOAT_RECOLOUR_STRIDE);
    Gfx* g = list;

    for (s32 i = 0; i < RS_BOAT_RECOLOUR_MAX_SLOTS; i++) {
        const RsBoatRecolourSlot* slot =
            rc != NULL ? (i < rc->count ? &rc->slots[i] : &sNone) : (i == 0 ? &sPatternOnly : &sNone);
        u8 rgb[3];
        s32 drawnAs = slot->look;
        const s32 option = slot->look >= 0 ? RsBoatFit_LookDrawn(kind, slot->look, &drawnAs) : 0;
        s32 coloured = slot->look >= 0 && RsBoatFit_LookColour(kind, drawnAs, option, rgb);
        // The picture its cloth's texture coordinates are for (#287), or none: RsBoatSail_DrawnPixels.
        const u8* picture = slot->image >= 0 ? RsBoatSail_DrawnPixels(slot->image) : NULL;

        if (!coloured && slot->part >= 0 && slot->tierCount > 0) {
            // The file's colours start at the part's first tier: a facility's is 1, its 0 an empty hotspot (#288).
            s32 tier = RsBoatFit_TierOf(kind, slot->part) - (RsBoatFit_SlotIsCore(slot->part) ? 0 : 1);

            tier = CLAMP(tier, 0, slot->tierCount - 1);
            rgb[0] = slot->rgb[tier][0], rgb[1] = slot->rgb[tier][1], rgb[2] = slot->rgb[tier][2];
            coloured = 1;
        }
        if (picture != NULL) {
            gSPDisplayList(g++, RsBoat_PictureMaterial(gfxCtx, picture, coloured, rgb));
        } else if (coloured) {
            gDPSetPrimColor(g++, 0, 0, rgb[0], rgb[1], rgb[2], 255);
        } else {
            gDPNoOp(g++);
        }
        gSPEndDisplayList(g++);
    }
    return list;
}

// What to draw for one of the boat's lists (#338), `colours` in RS_BOAT_LOOK_SEGMENT: the static bake's held copy of
// it (RigidBake.h), or the list itself with `staticbake rigid off`. A faded draw takes the copy too: the bake
// interprets any list drawn under a gSPFade. `detail` is a literal for the report (".xlu", " pose").
static Gfx* RsBoat_Bakeable(Gfx* list, const char* path, const char* detail, Gfx* colours) {
    if (list == NULL || list == gEmptyDL) {
        return list;
    }
    return RigidBake_List(list, RsBoat_ListLength(list), path, detail, RS_BOAT_LOOK_SEGMENT, colours,
                          RS_BOAT_RECOLOUR_MAX_SLOTS * RS_BOAT_RECOLOUR_STRIDE / sizeof(Gfx));
}

// The boat's own lists - hull, rudder, fitted facilities - under the matrix already set: once, opaque, or faded
// (`fade` > 0, gSPFade) in the translucent pass, twice: a depth pass, then the faded colour where it matches, so a
// faded hull shows its outside rather than its insides through it. `passes` keeps one of the two alone (`boat fade`).
static void RsBoat_DrawLists(RsBoat* this, PlayState* play, Gfx* model, s32 fade, s32 passes) {
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    RsBoatHull* hull = &sHulls[this->kind];
    s32 pass;

    OPEN_DISPS(gfxCtx);

    RsBoat_SetupDL(gfxCtx, fade);
    for (pass = 0; pass < (fade > 0 ? 2 : 1); pass++) {
        Gfx** dl = fade > 0 ? &POLY_XLU_DISP : &POLY_OPA_DISP;

        if (fade > 0) {
            if ((pass == 0 && passes == RS_BOAT_FADE_COLOUR) || (pass == 1 && passes == RS_BOAT_FADE_DEPTH)) {
                continue;
            }
            gSPFade((*dl)++, fade | (pass == 0 ? G_FADE_DEPTH : 0));
        }
        // Actor_Draw has set the hull's matrix: its position and shape.rot, the rock included, as its collision has it.
        if (model != NULL) {
            // The fit-out's colours (sturdy-bassoon#283): the kind's list calls a slot of this segment straight after
            // each material its tiers or the sail pattern recolour (the `tiers` and `look` in
            // rs_boat_<kind>_props.json).
            Gfx* colours = RsBoat_RecolourList(gfxCtx, this->kind,
                                               RsBoat_Recolour(this->kind, sRsBoatKinds[this->kind].list));

            gSPSegment((*dl)++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)colours);

            // The kind's model, in its own model space: its floor on the deck, centred on the collision. Its list
            // carries its own materials (lit, RS's base colours as prim colours), so the state is set up again
            // after it.
            Matrix_Push();
            Matrix_Translate(0.0f, sRsBoatKinds[this->kind].modelY, sRsBoatKinds[this->kind].modelZ, MTXMODE_APPLY);
            {
                Mtx* mtx = MATRIX_NEWMTX(gfxCtx);

                FrameInterpolation_WatchTilt(mtx, hull->bowZ); // `boat sway`
                FrameInterpolation_WatchShade(Lights_LastBound(), play->state.frames); // `boat shade`
                gSPMatrix((*dl)++, mtx, G_MTX_MODELVIEW | G_MTX_LOAD);
            }
            gSPDisplayList((*dl)++, RsBoat_Bakeable(model, sRsBoatKinds[this->kind].list, NULL, colours));
            Matrix_Pop();
            RsBoat_SetupDL(gfxCtx, fade);
        }
        if (model != NULL && sRsBoatKinds[this->kind].rudder.list != NULL) {
            const RsBoatRudder* rudder = &sRsBoatKinds[this->kind].rudder;
            Gfx* rudderModel = RsBoat_ModelList(rudder->list);

            if (rudderModel != NULL) {
                // The rudder is the helm's: its own list's slots, coloured by the helm's tier.
                Gfx* rudderColours =
                    RsBoat_RecolourList(gfxCtx, this->kind, RsBoat_Recolour(this->kind, rudder->list));

                gSPSegment((*dl)++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)rudderColours);
                rudderModel = RsBoat_Bakeable(rudderModel, rudder->list, NULL, rudderColours);
                Matrix_Push();
                Matrix_Translate(rudder->pin[0], sRsBoatKinds[this->kind].modelY + rudder->pin[1],
                                 sRsBoatKinds[this->kind].modelZ + rudder->pin[2], MTXMODE_APPLY);
                // A left turn ahead swings the handle to starboard, which is -x looking at the bow (astern, port).
                Matrix_RotateY(BINANG_TO_RAD(-this->rudder * RS_BOAT_RUDDER_YAW), MTXMODE_APPLY);
                gSPMatrix((*dl)++, MATRIX_NEWMTX(gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
                gSPDisplayList((*dl)++, rudderModel);
                Matrix_Pop();
                RsBoat_SetupDL(gfxCtx, fade);
            }
        }
        if (model != NULL) {
            // The fitted facilities (#288), each its own list in the kind's model space, in its tier's colours through
            // its own slots. A list's faded faces are its `.xlu`, drawn in the translucent pass under the same matrix.
            // A list's flipbook copies (#291: an active catcher's cups and swirl) draw the pose the clock picks after
            // it, from their own pose lists in the same space and colours; what never moves stays in the list itself.
            // A turned part (a hook's anchor, a catcher's mote) draws last, under its own matrix (RsBoatPart).
            s32 i;

            for (i = 0; i < RS_BOAT_MAX_FACILITIES; i++) {
                const char* path = RsBoat_FacilityList(this->kind, i);
                Gfx* list = (hull->facilities & (1 << i)) ? RsBoat_ModelList(path) : NULL;
                const ArchivePropsAnimCopy* copies[RS_BOAT_FACILITY_POSE_COPIES];
                s32 poses[RS_BOAT_FACILITY_POSE_COPIES];
                s32 copyCount = 0;
                const RsBoatPart* part;
                Gfx* partList = NULL;
                Gfx* partXlu = NULL;
                Gfx* partColours = NULL;
                Mtx* partMtx = NULL;
                Gfx* xlu;
                Gfx* colours;
                Mtx* mtx;
                s32 c;

                if (list == NULL) {
                    continue;
                }
                while (copyCount < RS_BOAT_FACILITY_POSE_COPIES &&
                       (copies[copyCount] = RsBoat_AnimCopy(path, copyCount)) != NULL) {
                    poses[copyCount] = RsBoat_FacilityPose(copies[copyCount]);
                    this->facilityPose[i][copyCount] = (s16)poses[copyCount];
                    copyCount++;
                }
                xlu = RsBoat_TranslucentList(path);
                colours = RsBoat_RecolourList(gfxCtx, this->kind, RsBoat_Recolour(this->kind, path));
                Matrix_Push();
                Matrix_Translate(0.0f, sRsBoatKinds[this->kind].modelY, sRsBoatKinds[this->kind].modelZ, MTXMODE_APPLY);
                mtx = MATRIX_NEWMTX(gfxCtx);
                Matrix_Pop();
                gSPSegment((*dl)++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)colours);
                gSPMatrix((*dl)++, mtx, G_MTX_MODELVIEW | G_MTX_LOAD);
                gSPDisplayList((*dl)++, RsBoat_Bakeable(list, path, NULL, colours));
                for (c = 0; c < copyCount; c++) {
                    gSPDisplayList((*dl)++, RsBoat_Bakeable(copies[c]->lists[poses[c]][ARCHIVE_PROPS_PASS_OPA], path,
                                                            " pose", colours));
                }
                RsBoat_SetupDL(gfxCtx, fade);
                // Its moving part (#291), turned about its pivot under a matrix of its own, in its own list's colours.
                part = RsBoat_FacilityPart(this->kind, i, path);
                partList = part != NULL ? RsBoat_ModelList(part->list) : NULL;
                if (partList != NULL) {
                    const f64 cycles = RsBoat_PartCycles(path);

                    this->facilityPart[i] = (f32)cycles;
                    partXlu = RsBoat_TranslucentList(part->list);
                    partColours = RsBoat_RecolourList(gfxCtx, this->kind, RsBoat_Recolour(this->kind, part->list));
                    Matrix_Push();
                    Matrix_Translate(0.0f, sRsBoatKinds[this->kind].modelY, sRsBoatKinds[this->kind].modelZ,
                                     MTXMODE_APPLY);
                    RsBoat_PartTurn(part, cycles);
                    partMtx = MATRIX_NEWMTX(gfxCtx);
                    Matrix_Pop();
                    gSPSegment((*dl)++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)partColours);
                    gSPMatrix((*dl)++, partMtx, G_MTX_MODELVIEW | G_MTX_LOAD);
                    gSPDisplayList((*dl)++, RsBoat_Bakeable(partList, part->list, NULL, partColours));
                    RsBoat_SetupDL(gfxCtx, fade);
                }
                // A facility's translucent faces are not the constant-1 alpha a fade takes: they go as the hull sinks.
                if (fade > 0) {
                    continue;
                }
                // A pose may fade a face its list has none of (the gale catcher's haze): the pass then opens on an
                // empty list.
                for (c = 0; c < copyCount && xlu == NULL; c++) {
                    xlu = copies[c]->lists[poses[c]][ARCHIVE_PROPS_PASS_XLU] != NULL ? gEmptyDL : NULL;
                }
                if (xlu != NULL) {
                    Gfx_SetupDL_25Xlu(gfxCtx);
                    gSPSegment(POLY_XLU_DISP++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)colours);
                    gSPMatrix(POLY_XLU_DISP++, mtx, G_MTX_MODELVIEW | G_MTX_LOAD);
                    gSPDisplayList(POLY_XLU_DISP++, RsBoat_Bakeable(xlu, path, ".xlu", colours));
                    for (c = 0; c < copyCount; c++) {
                        if (copies[c]->lists[poses[c]][ARCHIVE_PROPS_PASS_XLU] != NULL) {
                            gSPDisplayList(POLY_XLU_DISP++,
                                           RsBoat_Bakeable(copies[c]->lists[poses[c]][ARCHIVE_PROPS_PASS_XLU], path,
                                                           " pose.xlu", colours));
                        }
                    }
                    gSPSegment(POLY_XLU_DISP++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)gCullBackDList);
                }
                if (partXlu != NULL) {
                    Gfx_SetupDL_25Xlu(gfxCtx);
                    gSPSegment(POLY_XLU_DISP++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)partColours);
                    gSPMatrix(POLY_XLU_DISP++, partMtx, G_MTX_MODELVIEW | G_MTX_LOAD);
                    gSPDisplayList(POLY_XLU_DISP++, RsBoat_Bakeable(partXlu, part->list, ".xlu", partColours));
                    gSPSegment(POLY_XLU_DISP++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)gCullBackDList);
                }
            }
        }
    }
    if (model != NULL) {
        // Player leaves Link's cull list in 0x0C and an actor drawn later may still call it (AlwaysOnFixes.cpp's
        // Item_Shield fix), so it goes back once the boat's lists are done with the segment.
        Gfx** tail = fade > 0 ? &POLY_XLU_DISP : &POLY_OPA_DISP;

        gSPSegment((*tail)++, RS_BOAT_LOOK_SEGMENT, (uintptr_t)gCullBackDList);
    }
    if (fade > 0) {
        gSPFade(POLY_XLU_DISP++, 0);
    }

    CLOSE_DISPS(gfxCtx);
}

// The hull's matrix for its drawing, the actor's own moved by (dx, dz). With `boat smoothrock` on, from exact sines.
// Matrix_SetTranslateRotateYXZ, which Actor_Draw uses, takes Math_SinS's: a table of 4096 angles a turn, 0.088 degrees
// apart. The sloop pitches 0.8 degrees each way, so the table gives it 19 tilts in all, and the in-between frames,
// which put their angle through the same table, drew the hull held at one and then snapped to the next.
static void RsBoat_SetHullMatrix(const Actor* a, f32 dx, f32 dz) {
    const f32 y = a->world.pos.y + a->shape.yOffset * a->scale.y;

    if (gRsBoatSmoothRock) {
        Matrix_Translate(a->world.pos.x + dx, y, a->world.pos.z + dz, MTXMODE_NEW);
        Matrix_RotateY(BINANG_TO_RAD(a->shape.rot.y), MTXMODE_APPLY);
        Matrix_RotateX(BINANG_TO_RAD(a->shape.rot.x), MTXMODE_APPLY);
        Matrix_RotateZ(BINANG_TO_RAD(a->shape.rot.z), MTXMODE_APPLY);
    } else {
        Vec3s rot = a->shape.rot;

        Matrix_SetTranslateRotateYXZ(a->world.pos.x + dx, y, a->world.pos.z + dz, &rot);
    }
    Matrix_Scale(a->scale.x, a->scale.y, a->scale.z, MTXMODE_APPLY);
}

// Around everything that draws the hull, inside the actor's interpolation scope. In world space (#254), the in-between
// frames blend the two ticks' finished matrices, anchored to the actor's position. In the actor's space they would
// rebuild its rotation from the table, and the steps would be back.
static void RsBoat_HullMatrixBegin(const Actor* a) {
    if (gRsBoatSmoothRock) {
        FrameInterpolation_RecordWorldSpaceBegin();
        Matrix_Push();
        RsBoat_SetHullMatrix(a, 0.0f, 0.0f);
    }
}

static void RsBoat_HullMatrixEnd(void) {
    if (gRsBoatSmoothRock) {
        Matrix_Pop();
        FrameInterpolation_RecordWorldSpaceEnd();
    }
}

// Whom `boat footing` watches: Link, or the first live copy of the actor it was given.
static const Actor* RsBoat_FootingRider(PlayState* play) {
    const Actor* a;
    s32 i;

    if (gRsBoatFooting.actorId == ACTOR_PLAYER) {
        return &GET_PLAYER(play)->actor;
    }
    for (i = 0; i < ACTORCAT_MAX; i++) {
        for (a = play->actorCtx.actorLists[i].head; a != NULL; a = a->next) {
            if (a->id == gRsBoatFooting.actorId && a->update != NULL) {
                return a;
            }
        }
    }
    return NULL;
}

// `boat footing`: where the rider stands in the space of the matrix this hull is drawn with, the stack's top. Standing
// still, he should not move in it at all.
static void RsBoat_WatchFooting(const RsBoat* this, PlayState* play) {
    RsBoatFooting* f = &gRsBoatFooting;
    const Actor* rider;
    MtxF hull;
    MtxF inverse;
    Vec3f world;
    Vec3f at;
    Vec3f table;
    Vec3f floor;
    f32 v[RS_BOAT_FOOTING_AXES];
    s32 i;

    if (!f->on || (rider = RsBoat_FootingRider(play)) == NULL || !(rider->bgCheckFlags & BGCHECKFLAG_GROUND) ||
        RsBoat_HullOf(play, rider->floorBgId) != this) {
        return;
    }
    Matrix_Get(&hull);
    if (SkinMatrix_Invert(&hull, &inverse) != 0) {
        return;
    }
    world = rider->world.pos;
    SkinMatrix_Vec3fMtxFMultXYZ(&inverse, &world, &at);
    world.y = RsBoat_FloorYBy(play, rider->floorPoly, rider->floorBgId, world.x, world.z, world.y, 0);
    SkinMatrix_Vec3fMtxFMultXYZ(&inverse, &world, &table);
    world.y = rider->floorHeight;
    SkinMatrix_Vec3fMtxFMultXYZ(&inverse, &world, &floor);
    v[RS_BOAT_FOOTING_X] = at.x;
    v[RS_BOAT_FOOTING_Y] = at.y;
    v[RS_BOAT_FOOTING_Z] = at.z;
    v[RS_BOAT_FOOTING_TABLE_Y] = table.y;
    v[RS_BOAT_FOOTING_FLOOR_Y] = floor.y;
    for (i = 0; i < RS_BOAT_FOOTING_AXES; i++) {
        f->lo[i] = f->ticks == 0 ? v[i] : MIN(f->lo[i], v[i]);
        f->hi[i] = f->ticks == 0 ? v[i] : MAX(f->hi[i], v[i]);
    }
    f->ticks++;
}

// How far a boat is faded now, and with which passes: a sinking hull's fade, else `boat fade`'s (0: whole).
static s32 RsBoat_Fade(const RsBoat* this, s32* passes) {
    *passes = this->sinkTicks > 0 ? RS_BOAT_FADE_BOTH : gRsBoatFadeTest.passes;
    return this->sinkTicks > 0 ? RsBoat_SinkFade(this) : gRsBoatFadeTest.amount;
}

void RsBoat_DrawFaded(PlayState* play) {
    Actor* a;

    for (a = play->actorCtx.actorLists[ACTORCAT_BG].head; a != NULL; a = a->next) {
        RsBoat* boat = (RsBoat*)a;
        s32 passes;
        s32 fade;
        Gfx* model;

        // Left out as its own draw is when unseen (#293): RsBoat_Draw has decided this frame's `culled` already.
        if (a->id != ACTOR_RS_BOAT || a->update == NULL || boat->culled || (fade = RsBoat_Fade(boat, &passes)) == 0) {
            continue;
        }
        model = RsBoat_ModelList(sRsBoatKinds[boat->kind].list);
        // Actor_Draw's own matrix and interpolation key, as the boat's draw would have had them.
        FrameInterpolation_RecordOpenChild(a, 0);
        FrameInterpolation_RecordActorPosRotMatrix();
        Matrix_SetTranslateRotateYXZ(a->world.pos.x, a->world.pos.y + a->shape.yOffset * a->scale.y, a->world.pos.z,
                                     &a->shape.rot);
        Matrix_Scale(a->scale.x, a->scale.y, a->scale.z, MTXMODE_APPLY);
        RsBoat_HullMatrixBegin(a);
        RsBoat_DrawLists(boat, play, model, fade, passes);
        RsBoat_HullMatrixEnd();
        FrameInterpolation_RecordCloseChild();
    }
}

void RsBoat_Draw(Actor* thisx, PlayState* play) {
    RsBoat* this = (RsBoat*)thisx;
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    RsBoatHull* hull = &sHulls[this->kind];
    Gfx* model = RsBoat_ModelList(sRsBoatKinds[this->kind].list);
    s32 passes;

    // First, before anything goes into a list: an unseen boat costs nothing to draw (#293).
    this->culled = RsBoat_CullApplies(this) && RsBoat_OffScreen(this, play);
    // No facility pose or part drawn until one is below; the cull leaves them all out, so an unseen boat picks none
    // (#291).
    memset(this->facilityPose, 0xFF, sizeof(this->facilityPose));
    for (s32 r = 0; r < RS_BOAT_FACILITY_POSE_ROWS; r++) {
        this->facilityPart[r] = -1.0f;
    }
    if (this->culled) {
        return;
    }
    RsBoat_HullMatrixBegin(thisx);
    RsBoat_WatchFooting(this, play);
    // Faded (sinking, #284), its lists are drawn at the frame's end instead (RsBoat_DrawFaded): after every water,
    // the scene's, an actor's (Lake Hylia's is Bg_Spot06_Objects) and the scene water's sheet, so the faded hull
    // blends over the water rather than the water drawing over it or, behind its depth, leaving a hole.
    if (RsBoat_Fade(this, &passes) == 0) {
        RsBoat_DrawLists(this, play, model, 0, passes);
        // A test aid (`boat copies`, #338): the same lists again, each copy further along the world's x and z,
        // under the actor's own matrix moved there. Drawing only: no collision, no actor, no cull of their own.
        for (s32 k = 1; k <= gRsBoatCopiesTest.count; k++) {
            FrameInterpolation_RecordOpenChild(thisx, k);
            Matrix_Push();
            RsBoat_SetHullMatrix(thisx, gRsBoatCopiesTest.dx * k, gRsBoatCopiesTest.dz * k);
            RsBoat_DrawLists(this, play, model, 0, passes);
            Matrix_Pop();
            FrameInterpolation_RecordCloseChild();
        }
    }

    OPEN_DISPS(gfxCtx);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    // PRIMITIVE * SHADE: the part's colour, lit by the scene through each face's normal.
    gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, 0, SHADE, 0, 0, 0, 0, PRIMITIVE, PRIMITIVE, 0, SHADE, 0, 0, 0, 0,
                      PRIMITIVE);

    CLOSE_DISPS(gfxCtx);

    // The placeholder box only when the kind's archive is not mounted; the tiller post, as the thing Link
    // targets and steers from, unless the archive carries the kind's own helm (Sailing's helm is a separate loc).
    if (model == NULL) {
        RsBoat_DrawBox(gfxCtx, hull->hullBox, 96, 62, 34, 168, 128, 80);
        RsBoat_DrawBox(gfxCtx, hull->prowBox, 120, 80, 44, 150, 104, 60);
    }
    if (model == NULL || !sRsBoatKinds[this->kind].helmInModel) {
        RsBoat_DrawBox(gfxCtx, hull->tillerBox, 60, 38, 20, 60, 38, 20);
    }

    OPEN_DISPS(gfxCtx);
    gSPSetGeometryMode(POLY_OPA_DISP++, G_CULL_BACK);
    CLOSE_DISPS(gfxCtx);

    RsBoat_HullMatrixEnd();

    if (gRsBoatTestWater.active) {
        RsBoat_DrawTestWater(gfxCtx);
    }
    // Last: its own render state, after the hull it lies on.
    {
        const RsVehicleShadowSource shadow = {
            &this->dyna.actor, this->dyna.bgId, this->linkAboard,
            RsVehicleDeck_FromArchive(sRsBoatKinds[this->kind].list, sRsBoatDeckSkip), sRsBoatKinds[this->kind].modelY,
            sRsBoatKinds[this->kind].modelZ, this->kind,
        };

        RsVehicleShadow_Draw(play, &shadow);
    }
}

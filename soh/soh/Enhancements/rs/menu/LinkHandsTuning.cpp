/*
 * LinkHandsTuning.cpp - the scroll hands' numbers (sturdy-bassoon#334, split out of LinkHands.cpp).
 *
 * One block per variant: the adult's and what both ages share, the child's, the gauntlets'. Below them, how each is
 * read. The numbers were tuned look by look with the owner, and that history is in two run records, named here by
 *   issue: #299 = sturdy-bassoon docs/test-runs/2026-11-07-issue-299-link-hands/README.md
 *   #317 = sturdy-bassoon docs/test-runs/2026-11-11-issue-317-hand-regions/README.md
 * Where the two disagree the later one wins, and within one, the later section. Read the section a number points to
 * before changing it: most were swept, and the values either side of them fail in a way the record shows.
 *
 * Fixes to the vanilla meshes, and their numbers, are in LinkHandsPatches.cpp.
 */

#include "LinkHandsTuning.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <libultraship/bridge/consolevariablebridge.h>

#include "LinkHandsDraw.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
}

namespace RsHands {

// --- both ages -------------------------------------------------------------------------------------------------------
// What the child has no value of his own for. Tuned on the bare-handed adult's open hand.

// Fingers up the screen, a straight wrist and elbow, each hand's back to the screen's outer edge. #299 Owner session 1.
static const RsLinkHandPose kDefaultPose = { { 0.0f, -90.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f, 90.0f }, 0.0f, 0.0f,
                                              0.0f };
// Where each grip sits, game units in the hand's own frame, which turns with the roll. Asymmetric on purpose. #299 Look
// 4; the right's -6 is look 8 (look8-hand-tuned-tables.txt).
static const float kDefaultOffset[2][2] = { { 0.0f, 25.0f }, { -6.0f, 25.0f } };
// The wrist bend mid-turn: off on both sides. #299 Reach and the turn bend, then Look 9.
static const float kDefaultTurnBend[2] = { 0.0f, 0.0f };

// THE KEY TABLES: each hand's offset and paper by tick of the level gesture. The DOWN table is the source; an up tick t
// defaults to down 24 - t, the same pose. The offsets serve keys mode, and their two ends are where THE ANCHOR's points
// come from; paper serves both modes. #299 Look 5 (left), Look 8's saved tables and Look 9 (right).
static const float kDefaultKeyLeft[kKeyTicks][2] = {
    { 0, 25 }, { 0, 25 }, { 0, 25 }, { 0, 25 }, { 0, 25 }, { 0, 25 }, { 0, 25 }, { 0, 25 }, { 0, 25 },
    { 0, 25 }, { 2, 25 }, { 2, 17 }, { 2, 10 }, { 2, 7 },  { 2, 6 },  { 2, 6 },  { 2, 6 },  { 2, 6 },
    { 2, 6 },  { 2, 6 },  { 2, 6 },  { 2, 6 },  { 2, 6 },  { 2, 6 },  { 2, 6 },
};
static const float kDefaultKeyRight[kKeyTicks][2] = {
    { -6, 25 },        { -6, 25 },       { -6, 25 },       { -6, 25 },       { -6, 25 },       { -6, 25 },
    { -6, 25 },        { -6, 25 },       { -6, 25 },       { -6, 25 },       { -8, 26 },       { -9.2f, 24.4f },
    { -11.7f, 19.6f }, { -14.1f, 11.6f }, { -5.6f, 8.4f }, { -5.6f, 8.4f }, { -5.6f, 8.4f }, { -5.6f, 8.4f },
    { -5.6f, 8.4f },   { -5.6f, 8.4f },  { -5.6f, 8.4f },  { -5.6f, 8.4f },  { -5.6f, 8.4f },  { -5.6f, 8.4f },
    { -5.6f, 8.4f },
};
// Paper: how far the hand sits back from the scroll's plane. 14 keeps the fingers behind the bottom roll; the step is
// at
// 13 on both sides, because at 12 it flickered both hands for a frame. #299 Look 6, then Look 10.
static const float kDefaultKeyPaperLeft[kKeyTicks] = { 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
                                                       14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14 };
static const float kDefaultKeyPaperRight[kKeyTicks] = { 8,  8,  8,  8,  8,  8,  8,  8,  8,  8,  8,  8,  8,
                                                        14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14 };
// Reported and settable, but every tick has a table entry, so the tables above are what is drawn. #299 Look 5.
constexpr float kDefaultPaper = 8.0f;
// THE ROUND ROLL: how far the rolls' depth bulges toward the viewer. Off: any bulge ate the palms at rest. #299 Look 5,
// then Look 6.
constexpr float kDefaultRollRadius = 0.0f;
// THE ANCHOR on both sides: the grip pinned to a point in its roll's frame, for a smooth path. #299 Look 9 and Look 10.
static const int32_t kDefaultAnchorMode[2] = { 1, 1 };

// THE NUDGE, added to the anchor's offset (game units, y down the roll). 13 closes a sliver of roll at the thumb; 16 on
// tucks a small hole at the thumb's base behind the roll, and 15 ramps into it. #299 Look 10, and its last pass.
static void SharedNudge(int32_t side, int32_t tick, float out[2]) {
    if (tick == 13) {
        out[1] = side == 0 ? 2.0f : 1.7f;
    } else if (tick == 15) {
        out[1] = -0.5f;
    } else if (tick >= 16) {
        out[1] = -1.0f;
    }
}

// THE THUMB, in front of the roll in every pose, and its glove-covered root: 16-17 left, 18-19 right. #299 Look 6, Look
// 7 and Look 9. A set or grip with no entry was never mapped; only `parts tris` reads these.
const uint64_t kThumbTris[2][kGripCount][2] = {
    { { 0, 0 }, { (0x3FULL << 36) | (1ULL << 16) | (1ULL << 17), (0x3FULL << 36) | (1ULL << 18) | (1ULL << 19) } },
    { { 0, 0 }, { 0, 0 } },
};
// THE FINGERS, always behind it: 25, 28, 30 and 34 on both hands. #299 Look 7.
const uint64_t kFingerTris[2][kGripCount] = {
    { 0, (1ULL << 25) | (1ULL << 28) | (1ULL << 30) | (1ULL << 34) },
    { 0, 0 },
};
// Far enough back that a finger loses to the scroll wherever it is. #299 Look 7.
const float kFingerBias = 200.0f;
// THE KNUCKLE, the brown face between the index finger and the palm, behind with the fingers. #299 Look 8 (left), Look
// 9 (right: auto left a notch, front popped a wedge over the roll).
const int32_t kKnuckleTri[2] = { 5, 7 };
static const int32_t kDefaultKnuckle[2] = { kKnuckleBack, kKnuckleBack };

// THE SCROLL'S EDGE: point sampled, the art and its depth occluder end on the same pixel, so the other two stay at no
// change. #299 Look 8 and Look 9.
constexpr int32_t kDefaultScrollPoint = 1;
constexpr int32_t kDefaultCutAlpha = 8;
constexpr float kDefaultRollInset = 0.0f;

static const float kDefaultLight[3] = { -40.0f, 60.0f, 90.0f }; // from the upper left front. #299 How it is drawn
constexpr int32_t kDefaultAmbient = 90;

// --- the adult -------------------------------------------------------------------------------------------------------

static const RsHandVariant kAdult = {
    { { 0.0f, 340.0f, -20.0f }, { 35.0f, 430.0f, 40.0f } }, // the fist's and the palm's middle. #299 What was measured
    { CVAR_RS_HAND("ScaleAdult"), 0.07f },                  // #299 How it is drawn
    // No arm is stretched or thickened. #317 Adult Link unstretched. If a notch shows at the wrist after the grips
    // move, girth 1.1 is the lever: #299 Look 4 swept it with the overlap.
    { CVAR_RS_HAND("Reach"), 1.0f },
    { CVAR_RS_HAND("ForeReachAdult"), 1.0f },
    { CVAR_RS_HAND("Girth"), 1.0f },
    { CVAR_RS_HAND("Overlap"), 40.0f }, // fills the hand's open wrist. #299 Look 4
    { CVAR_RS_HAND("ArmBackAdult"), 0.0f },
    { nullptr, -1.0e9f }, // his heel never showed the child's fault
    // Read off the triangle map: the root is 16-17 / 18-19 (y 310; palm side 129 / 192 left, 130 / 194 right), the
    // thumb
    // 36-41 (y 475 and up). #317 What changed; rootPalm, Owner look 2.
    { 175.0f, 250.0f, 20.0f, 440.0f, 160.0f, 500.0f },
};

// --- the child ------------------------------------------------------------------------------------------------------
// Young Link's own, all #317 ("these new values we're working on are for child link, only"). While his set is drawn
// these replace the shared ones, under their own keys; the adult never reads them.

static const RsHandVariant kChild = {
    { { -5.0f, 250.0f, -15.0f }, { 32.0f, 275.0f, 18.0f } }, // #299 What was measured
    { CVAR_RS_HAND("ScaleChild"), 0.09f },                   // #299 How it is drawn
    // Both arms at their model's own length and thickness. #317 Young Link's arms at their own length: baked.
    { CVAR_RS_HAND("ReachChild"), 1.0f },
    { CVAR_RS_HAND("ForeReachChild"), 1.0f },
    { CVAR_RS_HAND("GirthChild"), 1.0f },
    // THE ARM BEHIND THE HAND, so the wrist seam is the hand's own outline. #317 The wrist seam, then Centre back as
    // the default, and the arm behind the hand again.
    { CVAR_RS_HAND("OverlapChild"), 22.8f },
    { CVAR_RS_HAND("ArmBackChild"), 10.0f },
    // THE HEEL: the hand's wrist end in front of the roll that runs down through his fist. #317 Young Link's own
    // values, and three fixes.
    { CVAR_RS_HAND("HeelYChild"), 130.0f },
    // The adult's times 0.72, his hand's length to the adult's; checked. #317 Young Link under the region rule.
    { 126.0f, 180.0f, 14.0f, 317.0f, 115.0f, 360.0f },
};

// His pose at the flat rest: each hand turned 10 degrees on screen, the wrist turned back the same. A field not listed
// is shared. #317 Young Link's own values, then Centre back as the default (the wrists).
struct RsChildField {
    const char* field;
    float value[2]; // left, right
};
static const RsChildField kChildFields[] = {
    { "RotX", { 0.0f, 0.0f } },          { "RotY", { -90.0f, -90.0f } },      { "RotZ", { -10.0f, 10.0f } },
    { "WristX", { 0.0f, 0.0f } },        { "WristY", { -10.0f, 10.0f } },     { "WristZ", { 90.0f, 90.0f } },
    { "AnchorFlatAlong", { 13.0f, 13.0f } }, { "AnchorFlatIn", { -5.75f, -2.5f } },
};

// His nudges, left hand only, down ticks (+x right, +y DOWN on screen); any other tick is the shared one. #317 The
// owner's level-change values for the child.
struct RsNudgeRow {
    int32_t tick;
    float d[2];
};
static const RsNudgeRow kChildNudgeLeft[] = {
    { 9, { -0.5f, 0.0f } }, { 10, { -2.75f, 0.0f } }, { 11, { -6.0f, -2.5f } }, { 12, { 0.0f, 0.0f } }, { 13, { 0.0f, 0.5f } },
};

// THE CHILD'S TRIANGLE PASSES, open hand: finger faces the mixed cut sent in front of a roll that was turning toward
// the camera. Triangles as `menu hand tris` numbers them, down ticks inclusive. #317 The index finger popping in front,
// then The owner's level-change values for the child.
struct RsTriPassRow {
    int32_t side;
    int32_t index;
    int32_t fromDown;
    int32_t toDown;
    int32_t pass;
};
static const RsTriPassRow kChildTriPasses[] = {
    { 0, 30, 11, 24, kSplitFingers }, { 0, 28, 12, 24, kSplitFingers }, { 0, 29, 12, 24, kSplitFingers },
    { 1, 11, 10, 24, kSplitFingers }, { 1, 13, 13, 24, kSplitFingers },
};

// --- the gauntlets --------------------------------------------------------------------------------------------------
// Silver and golden share their meshes, so one set of values covers both. The hand under them is the adult's.

// THE OVERLAY'S PAPER: the hand set further back while a plate is worn, so the plate's tip goes behind the roll. 4
// sinks the palm at the flat rest, and before tick 14 it opens a wedge at the thumb. #317 Owner look 1, then Owner look
// 3.
constexpr float kDefaultOverlayPaper = 2.0f;
const int32_t kOverlayPaperTick = 14;
// THE PLATE'S CUFF: the plate's wrist end drawn this much nearer, over the forearm. Its six wrist triangles have their
// centroids at y 80-152 and the next is at 255. #317 The hand plate and the forearm at the left wrist.
constexpr float kDefaultPlateCuff = 6.0f;
const float kPlateCuffY = 200.0f;
// THE PLATE'S DEPTH is on by default. #317 Owner look 4.
constexpr int32_t kDefaultPlateDepth = 1;

// --- reading them: which hands --------------------------------------------------------------------------------------

int32_t ForcedAge() {
    return std::clamp(CVarGetInteger(CVAR_RS_HAND("Age"), -1), -1, 1);
}
int32_t ForcedStrength() {
    return std::clamp(CVarGetInteger(CVAR_RS_HAND("Strength"), -1), -1, (int32_t)PLAYER_STR_GOLD_G);
}
int32_t HandSet() {
    const int32_t forced = ForcedAge();
    return forced >= 0 ? forced : (LINK_IS_ADULT ? 0 : 1);
}
int32_t Strength() {
    const int32_t forced = ForcedStrength();
    return forced >= 0 ? forced : (int32_t)CUR_UPG_VALUE(UPG_STRENGTH);
}

// --- one age's values -----------------------------------------------------------------------------------------------

const RsHandVariant& Variant(int32_t set) {
    return set == 1 ? kChild : kAdult;
}
static float AgeFloat(const RsAgeValue& v) {
    return v.key != nullptr ? CVarGetFloat(v.key, v.value) : v.value;
}
float SetScale(int32_t set) {
    return AgeFloat(Variant(set).scale);
}
float HeelY(int32_t set) {
    return AgeFloat(Variant(set).heel);
}
float Reach() {
    return std::max(0.1f, AgeFloat(Variant(HandSet()).reach));
}
float ForeReach() {
    return std::clamp(AgeFloat(Variant(HandSet()).foreReach), 0.5f, 4.0f);
}
float Girth() {
    return std::clamp(AgeFloat(Variant(HandSet()).girth), 0.5f, 2.0f);
}
float Overlap() {
    return AgeFloat(Variant(HandSet()).overlap);
}
float ArmBack() {
    return std::clamp(AgeFloat(Variant(HandSet()).armBack), 0.0f, 200.0f);
}
float SideReach(int32_t side, const char* field, float shared, float lo, float hi) {
    if (HandSet() != 1) {
        return shared;
    }
    char name[96];
    std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[side], field);
    return std::clamp(CVarGetFloat(name, shared), lo, hi);
}

// --- the pose -------------------------------------------------------------------------------------------------------

static const RsChildField* ChildField(const char* field) {
    for (const RsChildField& f : kChildFields) {
        if (std::strcmp(f.field, field) == 0) {
            return &f;
        }
    }
    return nullptr;
}

float SideFloat(int32_t side, const char* field, float fallback) {
    char name[96];
    const RsChildField* child = HandSet() == 1 ? ChildField(field) : nullptr;
    if (child != nullptr) {
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[side], field);
        return CVarGetFloat(name, child->value[side]);
    }
    std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.%s"), kSideKey[side], field);
    return CVarGetFloat(name, fallback);
}

void SetSideFloat(int32_t side, const char* field, float value) {
    char name[96];
    if (HandSet() == 1 && ChildField(field) != nullptr) {
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[side], field);
    } else {
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.%s"), kSideKey[side], field);
    }
    CVarSetFloat(name, value);
}

RsLinkHandPose ReadPose(int32_t side) {
    RsLinkHandPose p;
    static const char* const kRot[3] = { "RotX", "RotY", "RotZ" };
    static const char* const kWrist[3] = { "WristX", "WristY", "WristZ" };
    for (int32_t i = 0; i < 3; i++) {
        p.rot[i] = SideFloat(side, kRot[i], kDefaultPose.rot[i]);
        p.wrist[i] = SideFloat(side, kWrist[i], kDefaultPose.wrist[i]);
    }
    p.offset[0] = SideFloat(side, "OffsetX", kDefaultOffset[side][0]);
    p.offset[1] = SideFloat(side, "OffsetY", kDefaultOffset[side][1]);
    p.elbow = SideFloat(side, "Elbow", kDefaultPose.elbow);
    p.vturn = SideFloat(side, "VTurn", kDefaultPose.vturn);
    p.turnBend = SideFloat(side, "TurnBend", kDefaultTurnBend[side]);
    return p;
}

int32_t Grip() {
    return std::clamp(CVarGetInteger(CVAR_RS_HAND("Grip"), kDefaultGrip), 0, kGripCount - 1);
}
bool AnchorMode(int32_t side) {
    return SideFloat(side, "Anchor", (float)kDefaultAnchorMode[side]) != 0.0f;
}
float AnchorCurve(int32_t side) {
    return std::clamp(SideFloat(side, "AnchorCurve", 1.0f), 0.1f, 10.0f);
}

// One key-table entry's CVar: L.KeyD12X, R.KeyU03P.
static float KeyCVar(int32_t side, bool up, int32_t tick, char comp) {
    char field[16];
    std::snprintf(field, sizeof(field), "Key%c%02d%c", up ? 'U' : 'D', tick, comp);
    return SideFloat(side, field, NAN);
}
void SetKeyCVar(int32_t side, bool up, int32_t tick, char comp, float v) {
    char field[16];
    std::snprintf(field, sizeof(field), "Key%c%02d%c", up ? 'U' : 'D', tick, comp);
    SetSideFloat(side, field, v);
}

void KeyAt(int32_t side, bool up, int32_t tick, const RsLinkHandPose& pose, float out[4]) {
    tick = std::clamp(tick, 0, kKeyTicks - 1);
    if (up) {
        KeyAt(side, false, kKeyTicks - 1 - tick, pose, out);
    } else if (side == 0) {
        out[0] = kDefaultKeyLeft[tick][0];
        out[1] = kDefaultKeyLeft[tick][1];
        out[2] = kDefaultKeyPaperLeft[tick];
    } else {
        out[0] = kDefaultKeyRight[tick][0];
        out[1] = kDefaultKeyRight[tick][1];
        out[2] = kDefaultKeyPaperRight[tick];
    }
    (void)pose;
    if (!up) {
        out[3] = RollRadius();
    }
    static const char kComp[4] = { 'X', 'Y', 'P', 'R' };
    for (int32_t i = 0; i < 4; i++) {
        const float v = KeyCVar(side, up, tick, kComp[i]);
        if (!std::isnan(v)) {
            out[i] = v;
        }
    }
}

static void DefaultNudge(int32_t side, int32_t tick, float out[2]) {
    out[0] = 0.0f;
    out[1] = 0.0f;
    if (HandSet() == 1 && side == 0) {
        for (const RsNudgeRow& r : kChildNudgeLeft) {
            if (r.tick == tick) {
                out[0] = r.d[0];
                out[1] = r.d[1];
                return;
            }
        }
    }
    SharedNudge(side, tick, out);
}
static void NudgeName(char* name, size_t size, int32_t side, bool up, int32_t tick, char comp) {
    std::snprintf(name, size, HandSet() == 1 ? CVAR_RS_HAND("C.%s.Nudge%c%02d%c") : CVAR_RS_HAND("%s.Nudge%c%02d%c"),
                  kSideKey[side], up ? 'U' : 'D', tick, comp);
}
static float NudgeCVar(int32_t side, bool up, int32_t tick, char comp) {
    char name[96];
    NudgeName(name, sizeof(name), side, up, tick, comp);
    return CVarGetFloat(name, NAN);
}
void SetNudgeCVar(int32_t side, bool up, int32_t tick, char comp, float v) {
    char name[96];
    NudgeName(name, sizeof(name), side, up, tick, comp);
    CVarSetFloat(name, v);
}
void NudgeAt(int32_t side, bool up, int32_t tick, float out[2]) {
    tick = std::clamp(tick, 0, kKeyTicks - 1);
    if (up) {
        NudgeAt(side, false, kKeyTicks - 1 - tick, out);
    } else {
        DefaultNudge(side, tick, out);
    }
    static const char kComp[2] = { 'X', 'Y' };
    for (int32_t i = 0; i < 2; i++) {
        const float v = NudgeCVar(side, up, tick, kComp[i]);
        if (!std::isnan(v)) {
            out[i] = v;
        }
    }
}

// --- the layering's settings ----------------------------------------------------------------------------------------

bool UseBoxes() {
    return CVarGetInteger(CVAR_RS_HAND("Boxes"), 0) != 0;
}
bool Upper() {
    return CVarGetInteger(CVAR_RS_HAND("Upper"), 1) != 0;
}
bool UpperTwoSided() {
    return CVarGetInteger(CVAR_RS_HAND("C.UpperTwoSided"), 0) != 0;
}
bool Occlude() {
    return CVarGetInteger(CVAR_RS_HAND("Occlude"), 1) != 0;
}
int32_t Cut() {
    return std::clamp(CVarGetInteger(CVAR_RS_HAND("Cut"), kCutMixed), kCutTris, kCutMixed);
}
int32_t CutAlpha() {
    return CVarGetInteger(CVAR_RS_HAND("CutAlpha"), kDefaultCutAlpha);
}
float Paper() {
    return CVarGetFloat(CVAR_RS_HAND("Paper"), kDefaultPaper);
}
float RollRadius() {
    return std::max(0.0f, CVarGetFloat(CVAR_RS_HAND("Roll"), kDefaultRollRadius));
}
bool PartsByRegion() {
    return CVarGetInteger(CVAR_RS_HAND("Parts"), 1) != 0;
}
bool ThumbFront() {
    return CVarGetInteger(CVAR_RS_HAND("Thumb"), 1) != 0;
}
bool FingersBack() {
    return CVarGetInteger(CVAR_RS_HAND("Fingers"), 1) != 0;
}
int32_t KnuckleClass(int32_t side) {
    return std::clamp((int32_t)SideFloat(side, "Knuckle", (float)kDefaultKnuckle[side]), kKnuckleAuto, kKnuckleBack);
}
int32_t SkipTri() {
    return CVarGetInteger(CVAR_RS_HAND("Skip"), -1);
}
void ReadLight(float dir[3], int32_t* ambient) {
    dir[0] = CVarGetFloat(CVAR_RS_HAND("LightX"), kDefaultLight[0]);
    dir[1] = CVarGetFloat(CVAR_RS_HAND("LightY"), kDefaultLight[1]);
    dir[2] = CVarGetFloat(CVAR_RS_HAND("LightZ"), kDefaultLight[2]);
    *ambient = std::clamp(CVarGetInteger(CVAR_RS_HAND("Ambient"), kDefaultAmbient), 0, 255);
}

int32_t TriOverride(int32_t set, int32_t grip, int32_t side, int32_t index, int32_t downTick) {
    if (set != 1 || grip != 1) {
        return kTriNone;
    }
    char name[96];
    std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02d"), kSideKey[side], index);
    const int32_t mode = CVarGetInteger(name, 0);
    if (mode == 0) {
        for (const RsTriPassRow& r : kChildTriPasses) {
            if (r.side == side && r.index == index && downTick >= r.fromDown && downTick <= r.toDown) {
                return r.pass;
            }
        }
        return kTriNone;
    }
    if (mode < 1 || mode > 3) {
        return kTriNone;
    }
    std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02dFrom"), kSideKey[side], index);
    const int32_t from = CVarGetInteger(name, 0);
    std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02dTo"), kSideKey[side], index);
    const int32_t to = CVarGetInteger(name, 24);
    return downTick >= from && downTick <= to ? mode - 1 : kTriNone; // the saved mode is the pass plus one
}

// --- the gauntlets' -------------------------------------------------------------------------------------------------

float OverlayPaper() {
    return CVarGetFloat(CVAR_RS_HAND("OverlayPaper"), kDefaultOverlayPaper);
}
float PlateCuff() {
    return std::clamp(CVarGetFloat(CVAR_RS_HAND("PlateCuff"), kDefaultPlateCuff), 0.0f, 100.0f);
}
bool PlateDepth() {
    return CVarGetInteger(CVAR_RS_HAND("PlateDepth"), kDefaultPlateDepth) != 0;
}

// --- reset ----------------------------------------------------------------------------------------------------------

void ClearTuning() {
    static const char* const kFields[] = { "RotX",   "RotY",   "RotZ",    "WristX",  "WristY",
                                           "WristZ", "OffsetX", "OffsetY", "Elbow",   "VTurn",
                                           "TurnBend", "Knuckle", "Anchor", "AnchorRigid", "AnchorCurve",
                                           "AnchorFlatAlong", "AnchorFlatIn", "AnchorUpAlong", "AnchorUpIn" };
    for (int32_t side = 0; side < 2; side++) {
        for (const char* f : kFields) {
            char name[96];
            std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.%s"), kSideKey[side], f);
            CVarClear(name);
        }
        for (const RsChildField& f : kChildFields) {
            char name[96];
            std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[side], f.field);
            CVarClear(name);
        }
        CVarClear(CVAR_RS_HAND("C.UpperTwoSided"));
        CVarClear(CVAR_RS_HAND("C.SleeveCap"));
        for (const char* f : { "ForeReach", "Reach" }) {
            char name[96];
            std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[side], f);
            CVarClear(name);
        }
        for (int32_t t = 0; t < 64; t++) {
            for (const char* suffix : { "", "From", "To" }) {
                char name[96];
                std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02d%s"), kSideKey[side], t, suffix);
                CVarClear(name);
            }
        }
        for (int32_t up = 0; up < 2; up++) {
            for (int32_t t = 0; t < kKeyTicks; t++) {
                for (char c : { 'X', 'Y', 'P', 'R' }) {
                    char name[96];
                    std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.Key%c%02d%c"), kSideKey[side], up ? 'U' : 'D', t,
                                  c);
                    CVarClear(name);
                }
                for (char c : { 'X', 'Y' }) {
                    char name[96];
                    std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.Nudge%c%02d%c"), kSideKey[side], up ? 'U' : 'D',
                                  t, c);
                    CVarClear(name);
                    std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Nudge%c%02d%c"), kSideKey[side],
                                  up ? 'U' : 'D', t, c);
                    CVarClear(name);
                }
            }
        }
    }
    for (const char* name : { CVAR_RS_HAND("Grip"), CVAR_RS_HAND("Upper"), CVAR_RS_HAND("ScaleAdult"),
                              CVAR_RS_HAND("ScaleChild"), CVAR_RS_HAND("LightX"), CVAR_RS_HAND("LightY"),
                              CVAR_RS_HAND("LightZ"), CVAR_RS_HAND("Ambient"), CVAR_RS_HAND("Boxes"),
                              CVAR_RS_HAND("Occlude"), CVAR_RS_HAND("Paper"), CVAR_RS_HAND("Trim"),
                              CVAR_RS_HAND("Cut"), CVAR_RS_HAND("Reach"), CVAR_RS_HAND("Overlap"), CVAR_RS_HAND("Girth"),
                              CVAR_RS_HAND("ForeReachAdult"), CVAR_RS_HAND("ForeReachChild"), CVAR_RS_HAND("HeelYChild"),
                              CVAR_RS_HAND("ReachChild"), CVAR_RS_HAND("GirthChild"),
                              CVAR_RS_HAND("OverlapChild"), CVAR_RS_HAND("ArmBackAdult"), CVAR_RS_HAND("ArmBackChild"),
                              CVAR_RS_HAND("Roll"), CVAR_RS_HAND("Thumb"),
                              CVAR_RS_HAND("Fingers"), CVAR_RS_HAND("Skip"),
                              CVAR_RS_HAND("CutAlpha"), CVAR_RS_HAND("ScrollPoint"), CVAR_RS_HAND("RollInset"),
                              CVAR_RS_HAND("Age"), CVAR_RS_HAND("Strength"), CVAR_RS_HAND("Parts"),
                              CVAR_RS_HAND("OverlayPaper"), CVAR_RS_HAND("PlateDepth"), CVAR_RS_HAND("Web"),
                              CVAR_RS_HAND("SleeveCapAdult"), CVAR_RS_HAND("GemFixed"),
                              CVAR_RS_HAND("PlateCuff") }) {
        CVarClear(name);
    }
}

} // namespace RsHands

// --- the settings RsMenu.cpp reads ----------------------------------------------------------------------------------

using namespace RsHands;

bool RsLinkHands_Enabled() {
    return !UseBoxes();
}
bool RsLinkHands_Rigid(int32_t side) {
    return SideFloat(side, "AnchorRigid", 0.0f) != 0.0f;
}
bool RsLinkHands_ScrollPoint() {
    return CVarGetInteger(CVAR_RS_HAND("ScrollPoint"), kDefaultScrollPoint) != 0;
}
float RsLinkHands_RollInset() {
    return std::clamp(CVarGetFloat(CVAR_RS_HAND("RollInset"), kDefaultRollInset), 0.0f, 5.0f);
}
float RsLinkHands_RollRadius(int32_t side, int32_t keyTick, bool keyUp) {
    float key[4];
    KeyAt(side, keyUp, keyTick, ReadPose(side), key);
    return std::max(0.0f, key[3]);
}

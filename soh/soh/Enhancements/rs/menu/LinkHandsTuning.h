#ifndef SOH_RS_MENU_LINK_HANDS_TUNING_H
#define SOH_RS_MENU_LINK_HANDS_TUNING_H
// The scroll hands' numbers and settings (sturdy-bassoon#334), for the LinkHands*.cpp files only. The values and why
// each is what it is are in LinkHandsTuning.cpp; what is here is how the drawing and the console read them. Every
// setting is a CVar under `RsMenuHand.` with its tuned default, so `menu hand` changes it live and a restart keeps it.
#include <stdint.h>

#include "LinkHands.h"
#include "soh/cvar_prefixes.h"

#define CVAR_RS_HAND(name) CVAR_ENHANCEMENT("RsMenuHand." name)

namespace RsHands {

// --- what the numbers are indexed by -------------------------------------------------------------------------------
// A SET is an age: 0 adult, 1 child. A SIDE is the SCREEN side, 0 left, 1 right; screen left is Link's left.

constexpr int32_t kGripCount = 2; // 0 fist, 1 open
inline constexpr const char* kGripNames[kGripCount] = { "fist", "open" };
constexpr int32_t kDefaultGrip = 1;
inline constexpr const char* kSideKey[2] = { "L", "R" };
constexpr int32_t kKeyTicks = 25; // the level gesture's ticks, 0 to 24

// The pass a hand triangle is drawn in.
constexpr int32_t kSplitFront = 0;
constexpr int32_t kSplitBack = 1;
constexpr int32_t kSplitFingers = 2;
constexpr int32_t kSplitSkip = -1; // drawn in no pass (`menu hand skip`)
constexpr int32_t kSplitFree = -2; // no rule forces it: the cut decides

constexpr int32_t kCutTris = 0;  // the hand split by triangle at the flat plane
constexpr int32_t kCutPixel = 1; // the hand cut by depth per pixel
constexpr int32_t kCutMixed = 2; // wholly in front of the roll's bulge by triangle, the rest per pixel (default)

constexpr int32_t kKnuckleAuto = 0;
constexpr int32_t kKnuckleFront = 1;
constexpr int32_t kKnuckleBack = 2;

// --- which hands are drawn -----------------------------------------------------------------------------------------

// THE VARIANT OVERRIDES (#317): `menu hand age` and `menu hand strength` draw the hands as another age or with other
// arm equipment WITHOUT touching the save. -1 reads the save. Only the hands follow them: Link, the portrait and the
// equipment page still follow the save.
int32_t ForcedAge();
int32_t ForcedStrength();
int32_t HandSet(); // the set drawn
int32_t Strength();

// --- one age's values ----------------------------------------------------------------------------------------------

struct RsAgeValue {
    const char* key; // its CVar; null for a value that age does not have
    float value;     // the tuned default
};
// THE REGIONS (#317): where a triangle's centroid is in the hand limb's model space says which part it is. The rule
// that reads these is in RsLinkHands_Draw.
struct RsHandRegion {
    float thumbX;
    float thumbY;
    float thumbPalm;
    float thumbTipY;
    float rootPalm; // the root's palm-side half (deeper than this) stays in front even with an overlay worn
    float fingerY;
};
struct RsHandVariant {
    float gripPoint[kGripCount][3]; // the point of the hand, in its own model units, that sits on the grip
    RsAgeValue scale;               // model units to game units
    RsAgeValue reach;               // the upper arm's length, times its own
    RsAgeValue foreReach;           // the forearm's
    RsAgeValue girth;               // the forearm's thickness, times its own
    RsAgeValue overlap;             // the forearm slid into the hand along its own axis, model units
    RsAgeValue armBack;             // the arm drawn this far behind the hand, game units; 0 skips it
    RsAgeValue heel;                // the hand below this y is drawn in front whole
    RsHandRegion regions;
};
const RsHandVariant& Variant(int32_t set);

float SetScale(int32_t set);
float HeelY(int32_t set);
// The drawn age's own.
float Reach();
float ForeReach();
float Girth();
float Overlap();
float ArmBack();
// One of the child's arms at its own length, over `shared`; the adult reads `shared`.
float SideReach(int32_t side, const char* field, float shared, float lo, float hi);

// --- the pose ------------------------------------------------------------------------------------------------------

// One side's field; the child's own where he has one, else shared between the ages.
float SideFloat(int32_t side, const char* field, float fallback);
void SetSideFloat(int32_t side, const char* field, float value);
void ClearSideFloat(int32_t side, const char* field); // back to the drawn age's default
RsLinkHandPose ReadPose(int32_t side);
int32_t Grip();
bool AnchorMode(int32_t side);
float AnchorCurve(int32_t side);
// The offset x, y, paper and roll depth for one side at one tick of one direction.
void KeyAt(int32_t side, bool up, int32_t tick, float out[4]);
void SetKeyCVar(int32_t side, bool up, int32_t tick, char comp, float v);
// The per-tick offset added to the anchor's.
void NudgeAt(int32_t side, bool up, int32_t tick, float out[2]);
void SetNudgeCVar(int32_t side, bool up, int32_t tick, char comp, float v);

// --- the layering's settings ---------------------------------------------------------------------------------------

bool UseBoxes();
bool Upper();
bool UpperTwoSided();
bool Occlude();
int32_t Cut();
int32_t CutAlpha();
float RollRadius();
bool PartsByRegion();
bool ThumbFront();
bool FingersBack();
int32_t KnuckleClass(int32_t side);
int32_t SkipTri();
void ReadLight(float dir[3], int32_t* ambient);

extern const float kFingerBias; // how far back THE FINGERS' matrix is pushed, game units

// The adult open hand's parts by triangle index, for `menu hand parts tris`. Bit n = the list's nth triangle.
extern const uint64_t kThumbTris[2][kGripCount][2];
extern const uint64_t kFingerTris[2][kGripCount];
extern const int32_t kKnuckleTri[2];

// THE CHILD'S TRIANGLE PASSES: the pass set by hand for one triangle at one down tick, or kTriNone.
constexpr int32_t kTriNone = -100;
int32_t TriOverride(int32_t set, int32_t grip, int32_t side, int32_t index, int32_t downTick);

// --- the gauntlets' ------------------------------------------------------------------------------------------------

float OverlayPaper();
extern const int32_t kOverlayPaperTick; // the down tick it starts at
float PlateCuff();
extern const float kPlateCuffY; // the hand limb's y below which a plate triangle is its cuff
bool PlateDepth();

// Every setting above back to its default.
void ClearTuning();

} // namespace RsHands

#endif // SOH_RS_MENU_LINK_HANDS_TUNING_H

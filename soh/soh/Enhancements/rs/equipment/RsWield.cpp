// RsWield.cpp - an RS item in Link's hand (sturdy-bassoon#340). RsWield.h says how it is drawn and where it comes from.

#include "RsWield.h"
#include "RsArrows.h"
#include "RsGear.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <vector>

#include <fast/resource/type/DisplayList.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/resource/archive/ArchiveManager.h>
#include <spdlog/spdlog.h>

#include "objects/object_link_boy/object_link_boy.h"
#include "objects/object_link_child/object_link_child.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/frame_interpolation.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"
#include "overlays/actors/ovl_En_Arrow/z_en_arrow.h"
f32 Player_PutAwayShare(Player* player); // z_player.c
}

using ConsoleSink::Addf;

namespace {

constexpr int kAges = 2; // LINK_AGE_ADULT, LINK_AGE_CHILD: the order of the arrays below
constexpr s16 kStringHalf = 10; // half the string's width in limb units, vanilla's own
constexpr float kStringPast = 0.05f; // how far past its rest a loosed string swings, in draws
constexpr s16 kStringLong = 1000; // sStringHalf's length: the matrix scales it to the half's

// The rolls about the grip: equip_fit.py's ROLLS, in its order. One for each way he holds the item, then the
// bowstring's lower end while aimed: off the bottom of the screen, it swings further than the bow to keep the string
// out of his hand.
enum RollName { kCarried, kAimed, kDrawn, kString, kRolls };
const char* const kRollNames[kRolls] = { "carried", "aimed", "drawn", "string" };

// How first person reshapes the item: equip_fit.py's SHAPE, in its order. Percent longer along the grip, and degrees
// each arm is turned back toward him, percent narrower across, and
// degrees its top is tipped toward the palm's side. The last is his, not the item's: how far both arms and all
// they hold are drawn to his left, in limb units.
enum ShapeName { kStretch, kBend, kSlim, kLean, kLeft, kShapes };
const char* const kShapeNames[kShapes] = { "stretch", "bend", "slim", "lean", "left" };
constexpr float kShapeMost = 45.0f;
constexpr float kLeftMost = 600.0f;

// How the first-person arm's thumb folds round the item: equip_fit.py's THUMB, in its order.
struct Thumb {
    float turn, lean, start, end;
    Vec3f about;
    float mostY;
};

// An arrow a gear bow nocks and shoots (#366).
struct ArrowModel {
    std::string token;
    std::shared_ptr<Fast::DisplayList> list; // held, as Wield's is
    bool hasFit = false;
    MtxF fit = {}; // its model space to vanilla's arrow mesh's

    bool Ready() const {
        return list != nullptr && hasFit;
    }
};

struct Wield {
    std::shared_ptr<Fast::DisplayList> list; // held: its address is stable only while the resource lives
    std::string shoots;                      // the arrow it shoots when the unlocked tier's is not in mods/, or empty
    bool left = false;                       // for his left hand: a sword
    bool hasFit[kAges] = {};
    MtxF fit[kAges] = {};
    bool hasBack[kAges] = {};
    MtxF back[kAges] = {}; // a left-hand item's: its model space to the sheath limb's, put away
    bool hasString[kAges] = {};
    Vec3f string[kAges][3] = {}; // the two nocks and the point it is drawn back to, in the hand limb's space
    bool hasArrow[kAges] = {};
    float arrowY[kAges] = {}; // a nocked arrow passes the wood at this limb y,
    float arrowZ[kAges] = {}; // and no nearer the wood than this limb z
    float roll[kAges][kRolls] = {}; // degrees the item is turned about the grip,
    float gripY[kAges] = {}; // which runs along limb x through here
    float gripZ[kAges] = {};
    float shape[kAges][kShapes] = {};
    float armsFrom[kAges] = {}; // how far along limb x from the grip the arms start
    Vec3f first[kAges] = {};  // what moves all of it into the first-person arm's hand
    bool hasThumb[kAges] = {};
    Thumb thumb[kAges] = {};

    bool Ready() const {
        return list != nullptr && hasFit[LINK_AGE_ADULT] && hasFit[LINK_AGE_CHILD] &&
               (!left || (hasBack[LINK_AGE_ADULT] && hasBack[LINK_AGE_CHILD]));
    }
};

// By token, once each: an entry that is not Ready is one already looked for and not found.
std::map<std::string, std::unique_ptr<Wield>> sWields;
std::map<std::string, std::unique_ptr<ArrowModel>> sArrowModels;

struct {
    int32_t fists = 0;
    int32_t firstPerson = 0;
    int32_t strings = 0;
    int32_t arrows = 0;
    int32_t swords = 0; // left fists with a sword, in play
    int32_t backs = 0;  // and swords put away on his back
    int32_t portraits = 0; // and either, on the scroll's Link
    int32_t arrowModels = 0; // arrows drawn as the bow's own, held or loosed
    Vec3f arrowAt = {};      // where the last nocked arrow passed the wood before it was slid, in the limb's space
    float arrowMoved = 0.0f; // and how far that moved it to the palm's side,
    float arrowUp = 0.0f;    // and up along the grip
    Vec3f arrowMet = {};     // where the last one loosed met something, in the world
} sDrawn;

// The rolls `wield roll` is trying in place of the fit's own, and the ones drawn now, the item's and the string's lower
// end's. Drawn hands run once a tick, so each closes on its own by a share a draw, gently at the end: a drawn bow
// takes about half a second to straighten.
bool sTryingRoll[kRolls] = {};
float sTriedRoll[kRolls] = {};
bool sTryingShape[kShapes] = {}; // the same for `wield stretch`, `bend`, `slim`, `lean` and `left`
float sTriedShape[kShapes] = {};
bool sTryingArrow = false; // and for `wield arrow`
float sTriedArrow = 0.0f;
constexpr float kArrowMost = 600.0f;
float sRoll = 0.0f;
float sLowerRoll = 0.0f;
Vec3f sGrip = {}; // where the bow's grip was last drawn, in the world
Vec3f sShifted = {}; // and how far ShiftLeft had moved it, in the world's units
constexpr float kRollShare = 0.25f;
constexpr float kRollMost = 12.0f;
constexpr float kRollLeast = 0.5f;

int AgeOf(const std::string& name) {
    return name == "adult" ? LINK_AGE_ADULT : name == "child" ? LINK_AGE_CHILD : -1;
}

// One string half lying along x: four sides and two ends, so it is solid from any side.
#define STRING_VERTEX(x, y, z) { { { x, y, z }, 0, { 0, 0 }, { 255, 255, 255, 255 } } }
Vtx sStringHalf[] = {
    STRING_VERTEX(0, -kStringHalf, 0), STRING_VERTEX(0, 0, -kStringHalf),
    STRING_VERTEX(0, kStringHalf, 0), STRING_VERTEX(0, 0, kStringHalf),
    STRING_VERTEX(kStringLong, -kStringHalf, 0), STRING_VERTEX(kStringLong, 0, -kStringHalf),
    STRING_VERTEX(kStringLong, kStringHalf, 0), STRING_VERTEX(kStringLong, 0, kStringHalf),
};

int NumbersOf(const std::string& what) {
    static const std::map<std::string, int> sCounts = { { "fit", 12 }, { "back", 12 },  { "string", 9 }, { "arrow", 2 },
                                                        { "roll", kRolls + 2 }, { "first", 3 },  { "thumb", 8 },
                                                        { "shape", kShapes + 1 } };
    auto found = sCounts.find(what);
    return found == sCounts.end() ? 0 : found->second;
}

// Three rows of four, as equip_fit.py writes a matrix.
MtxF MatrixOf(const float (&n)[12]) {
    MtxF m = {};
    m.xx = n[0], m.xy = n[1], m.xz = n[2], m.xw = n[3];
    m.yx = n[4], m.yy = n[5], m.yz = n[6], m.yw = n[7];
    m.zx = n[8], m.zy = n[9], m.zz = n[10], m.zw = n[11];
    m.ww = 1.0f;
    return m;
}

// equip_fit.py's .fit, whose docstring says what each line is.
bool ReadFit(Wield& w, const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream in(line);
        std::string what, name;
        if (!(in >> what >> name)) {
            continue;
        }
        if (what == "hand") {
            if (name != "right" && name != "left") {
                return false;
            }
            w.left = name == "left";
            continue;
        }
        if (what == "shoots") {
            if (!(in >> w.shoots)) {
                return false;
            }
            continue;
        }
        const int age = AgeOf(name);
        const int count = NumbersOf(what);
        if (age < 0 || count == 0) {
            return false;
        }
        float n[12];
        for (int i = 0; i < count; i++) {
            if (!(in >> n[i])) {
                return false;
            }
        }
        if (what == "string") {
            for (int i = 0; i < 3; i++) {
                w.string[age][i] = { n[i * 3], n[i * 3 + 1], n[i * 3 + 2] };
            }
            w.hasString[age] = true;
            continue;
        }
        if (what == "arrow") {
            w.arrowY[age] = n[0];
            w.arrowZ[age] = n[1];
            w.hasArrow[age] = true;
            continue;
        }
        if (what == "roll") {
            for (int i = 0; i < kRolls; i++) {
                w.roll[age][i] = n[i];
            }
            w.gripY[age] = n[kRolls];
            w.gripZ[age] = n[kRolls + 1];
            continue;
        }
        if (what == "shape") {
            for (int i = 0; i < kShapes; i++) {
                w.shape[age][i] = n[i];
            }
            w.armsFrom[age] = n[kShapes];
            continue;
        }
        if (what == "first") {
            w.first[age] = { n[0], n[1], n[2] };
            continue;
        }
        if (what == "thumb") {
            w.thumb[age] = { n[0], n[1], n[2], n[3], { n[4], n[5], n[6] }, n[7] };
            w.hasThumb[age] = true;
            continue;
        }
        if (what == "back") {
            w.back[age] = MatrixOf(n);
            w.hasBack[age] = true;
            continue;
        }
        w.fit[age] = MatrixOf(n);
        w.hasFit[age] = true;
    }
    return w.hasFit[LINK_AGE_ADULT] && w.hasFit[LINK_AGE_CHILD];
}

// An arrow's .fit is one line: shot both <12 numbers>.
bool ReadShot(ArrowModel& a, const std::string& text) {
    std::istringstream in(text);
    std::string what, both;
    float n[12];
    if (!(in >> what >> both) || what != "shot") {
        return false;
    }
    for (float& v : n) {
        if (!(in >> v)) {
            return false;
        }
    }
    a.fit = MatrixOf(n);
    a.hasFit = true;
    return true;
}

// The text of an archive's file, or nothing.
std::string TextOf(const std::string& path) {
    auto file = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->LoadFile(path);
    if (file == nullptr || file->Buffer == nullptr || file->Buffer->size() <= file->BufferOffset) {
        return {};
    }
    return std::string(file->Buffer->data() + file->BufferOffset, file->Buffer->size() - file->BufferOffset);
}

std::unique_ptr<ArrowModel> LoadArrow(const std::string& token) {
    auto a = std::make_unique<ArrowModel>();
    a->token = token;
    const std::string path = "objects/rs_props/rs_arrow_" + token + "/props";
    auto resources = Ship::Context::GetRawInstance()->GetResourceManager();
    auto archives = resources->GetArchiveManager();
    if (!archives->HasFile(path) || !archives->HasFile(path + ".fit")) {
        SPDLOG_WARN("[rs_wield] {} and its .fit are in no mounted archive: no bow can shoot it", path);
        return a;
    }
    auto list = std::dynamic_pointer_cast<Fast::DisplayList>(resources->LoadResource(path, true));
    if (list == nullptr || list->Instructions.empty() || !ReadShot(*a, TextOf(path + ".fit"))) {
        SPDLOG_ERROR("[rs_wield] {} or its .fit does not read: no bow can shoot it", path);
        return a;
    }
    a->list = list;
    SPDLOG_INFO("[rs_wield] Link can shoot {}", path);
    return a;
}

// That arrow, or null when mods/ has no such one. It lives as long as the game does.
const ArrowModel* ArrowModelOf(const std::string& token) {
    if (token.empty()) {
        return nullptr;
    }
    auto found = sArrowModels.find(token);
    if (found == sArrowModels.end()) {
        found = sArrowModels.emplace(token, LoadArrow(token)).first;
    }
    return found->second->Ready() ? found->second.get() : nullptr;
}

// The arrow this bow shoots, the unlocked tier's (RsArrows.h) before its list's own, or null for vanilla's.
const ArrowModel* ArrowOf(const Wield& w) {
    const ArrowModel* unlocked = ArrowModelOf(RsArrows_Tier()->token);
    return unlocked != nullptr ? unlocked : ArrowModelOf(w.shoots);
}

std::unique_ptr<Wield> Load(const std::string& token) {
    auto w = std::make_unique<Wield>();
    const std::string path = "objects/rs_props/rs_wield_" + token + "/props";
    auto resources = Ship::Context::GetRawInstance()->GetResourceManager();
    auto archives = resources->GetArchiveManager();
    if (!archives->HasFile(path) || !archives->HasFile(path + ".fit")) {
        SPDLOG_WARN("[rs_wield] {} and its .fit are in no mounted archive: Link holds vanilla's", path);
        return w;
    }
    if (!ReadFit(*w, TextOf(path + ".fit"))) {
        SPDLOG_ERROR("[rs_wield] {}.fit does not read: Link holds vanilla's", path);
        return std::make_unique<Wield>();
    }
    auto list = std::dynamic_pointer_cast<Fast::DisplayList>(resources->LoadResource(path, true));
    if (list == nullptr || list->Instructions.empty()) {
        SPDLOG_ERROR("[rs_wield] {} is not a display list: Link holds vanilla's", path);
        return w;
    }
    w->list = list;
    SPDLOG_INFO("[rs_wield] Link can hold {}", path);
    return w;
}

const Wield* WieldOf(const std::string& token) {
    auto found = sWields.find(token);
    if (found == sWields.end()) {
        found = sWields.emplace(token, Load(token)).first;
    }
    return found->second->Ready() ? found->second.get() : nullptr;
}

// The gear bow in this player's hand, or null: another item, another player, or no archive for it.
const Wield* HeldBow(Player* player, PlayState* play) {
    if (player != GET_PLAYER(play) || (player->rightHandType != PLAYER_MODELTYPE_RH_BOW_SLINGSHOT &&
                                       player->rightHandType != PLAYER_MODELTYPE_RH_BOW_SLINGSHOT_2)) {
        return nullptr;
    }
    const RsGearDef* gear = RsGear_HeldBy(player);
    const Wield* w = gear != nullptr ? WieldOf(gear->token) : nullptr;
    return w != nullptr && !w->left ? w : nullptr;
}

// The gear sword on his B button, drawn or put away, or null: a vanilla one is there, or no archive for it.
const Wield* SwordOnB() {
    const RsGearDef* gear = RsGear_SwordOnB();
    const Wield* w = gear != nullptr ? WieldOf(gear->token) : nullptr;
    return w != nullptr && w->left ? w : nullptr;
}

bool IsFirstPerson(const Player* player) {
    return player->unk_6AD == 2;
}

// equip_fit.py's fold_thumb, which the offline render uses: the thumb's tip turns the whole way, its root none.
void FoldThumb(const Thumb& t, Vtx& v) {
    const float x = v.v.ob[0], y = v.v.ob[1];
    if (x <= t.start || y > t.mostY) {
        return;
    }
    const float turn = (float)DEG_TO_RAD(t.turn) * fminf(1.0f, (x - t.start) / (t.end - t.start));
    const float s = sinf(turn), c = cosf(turn);
    const float ty = cosf((float)DEG_TO_RAD(t.lean)), tz = sinf((float)DEG_TO_RAD(t.lean));
    const auto fold = [&](Vec3f p) {
        const float to = p.y * ty + p.z * tz;
        const float more = p.x * s + to * c - to;
        return Vec3f{ p.x * c - to * s, p.y + more * ty, p.z + more * tz };
    };
    const Vec3f at = fold({ x - t.about.x, y - t.about.y, v.v.ob[2] - t.about.z });
    v.v.ob[0] = (s16)lroundf(at.x + t.about.x);
    v.v.ob[1] = (s16)lroundf(at.y + t.about.y);
    v.v.ob[2] = (s16)lroundf(at.z + t.about.z);
    const Vec3f normal = fold({ (float)v.n.n[0], (float)v.n.n[1], (float)v.n.n[2] });
    v.n.n[0] = (s8)CLAMP(lroundf(normal.x), -127, 127);
    v.n.n[1] = (s8)CLAMP(lroundf(normal.y), -127, 127);
    v.n.n[2] = (s8)CLAMP(lroundf(normal.z), -127, 127);
}

// Points a copied vertex load at a copy with the thumb folded. The interpreter takes an offset this large for a
// pointer.
void FoldThumbOf(PlayState* play, Gfx* load, const Thumb& thumb) {
    const int count = (load[0].words.w0 >> 12) & 0xFF;
    const uintptr_t at = load[0].words.w1;
    const Vtx* from = (const Vtx*)at;
    if (at <= 0xFFFFF) {
        const uint64_t hash = ((uint64_t)load[1].words.w0 << 32) + load[1].words.w1;
        const char* first =
            (const char*)Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceRawPointer(hash);
        if (first == nullptr) {
            return;
        }
        from = (const Vtx*)(first + at);
    }
    Vtx* folded = (Vtx*)Graph_Alloc(play->state.gfxCtx, count * sizeof(Vtx));
    for (int i = 0; i < count; i++) {
        folded[i] = from[i];
        FoldThumb(thumb, folded[i]);
    }
    load[0].words.w1 = (uintptr_t)folded;
}

// A vanilla list that draws an item together with something to keep, less the item: a copy with the triangles from
// `from` up to `to` blanked. Copied for each draw: a kept copy would hold vertex pointers the interpreter resolved into it,
// past an unload of the list they came from. A list with another count than `total` is not vanilla's (a pack's own mesh):
// null. `thumb`, if any, is folded.
struct Cut {
    const char* path;
    int from;
    int to;
    int total;
};
constexpr int kCutMost = 400; // commands; vanilla's longest here is 176

Gfx* CutCopy(PlayState* play, const Cut& cut, const Thumb* thumb = nullptr) {
    const Gfx* from = ResourceMgr_LoadGfxByName(cut.path);
    if (from == nullptr) {
        return nullptr;
    }
    Gfx* copy = (Gfx*)Graph_Alloc(play->state.gfxCtx, kCutMost * sizeof(Gfx));
    const Gfx blank = gsDPPipeSync();
    int tris = 0;
    for (int i = 0; i < kCutMost - 1; i++) {
        const uint8_t op = (uint8_t)(from[i].words.w0 >> 24);
        const int here = op == (uint8_t)G_TRI1 ? 1 : op == (uint8_t)G_TRI2 ? 2 : 0;
        copy[i] = here != 0 && tris >= cut.from && tris < cut.to ? blank : from[i];
        tris += here;
        if (op == (uint8_t)G_ENDDL) {
            return tris == cut.total ? copy : nullptr;
        }
        // These carry a path's hash in a second word, which is no command.
        if (op == (uint8_t)G_SETTIMG_OTR_HASH || op == (uint8_t)G_VTX_OTR_HASH || op == (uint8_t)G_DL_OTR_HASH ||
            op == (uint8_t)G_MARKER) {
            i++;
            copy[i] = from[i];
            if (op == (uint8_t)G_VTX_OTR_HASH && thumb != nullptr) {
                FoldThumbOf(play, &copy[i - 1], *thumb);
            }
        }
    }
    return nullptr;
}

// Vanilla's first-person arm without its weapon, by age. Its lists draw the weapon's triangles first and then the hand
// (the child's, his whole arm), finer than the third-person fist. When null, the fist stands in.
Gfx* FirstPersonArmOf(PlayState* play, const Wield& w) {
    static const Cut sArms[kAges] = {
        { gLinkAdultRightHandHoldingBowFirstPersonDL, 0, 62, 172 },
        { gLinkChildRightArmStretchedSlingshotDL, 0, 22, 196 },
    };
    const int age = gSaveContext.linkAge;
    return CutCopy(play, sArms[age], w.hasThumb[age] ? &w.thumb[age] : nullptr);
}

// The shield on his back without the scabbard vanilla draws it with, or null where he has none there.
Gfx* ShieldOnBack(PlayState* play, int shield) {
    static const Cut sAdultHylian = { gLinkAdultHylianShieldAndSheathNearDL, 0, 16, 38 };
    static const Cut sAdultMirror = { gLinkAdultMirrorShieldAndSheathNearDL, 28, 44, 50 };
    static const Cut sChildHylian = { gLinkChildHylianShieldAndSheathNearDL, 0, 17, 33 };
    const Cut* cut = nullptr;
    if (shield == PLAYER_SHIELD_HYLIAN) {
        cut = LINK_IS_ADULT ? &sAdultHylian : &sChildHylian;
    } else if (shield == PLAYER_SHIELD_MIRROR && LINK_IS_ADULT) {
        cut = &sAdultMirror;
    } else if (shield == PLAYER_SHIELD_DEKU && LINK_IS_CHILD) {
        return ResourceMgr_LoadGfxByName(gLinkChildDekuShieldWithMatrixDL); // vanilla's own, for a child with no sword
    }
    if (cut == nullptr) {
        return nullptr;
    }
    Gfx* alone = CutCopy(play, *cut);
    return alone != nullptr ? alone : ResourceMgr_LoadGfxByName(cut->path);
}

float RollOf(const Wield& w, int name) {
    return sTryingRoll[name] ? sTriedRoll[name] : w.roll[gSaveContext.linkAge][name];
}

// A point of the hand limb's space turned about the grip: equip_fit.py's roll_about. With `turnOnly` it is a
// direction, which has no place to turn about.
Vec3f Roll(const Wield& w, float degrees, const Vec3f& p, bool turnOnly = false) {
    const int age = gSaveContext.linkAge;
    const float a = (float)DEG_TO_RAD(degrees);
    const float s = sinf(a), c = cosf(a);
    const float y = turnOnly ? 0.0f : w.gripY[age], z = turnOnly ? 0.0f : w.gripZ[age];
    const float dy = p.y - y, dz = p.z - z;
    return { p.x, y + c * dy + s * dz, z - s * dy + c * dz };
}

float ShapeOf(const Wield& w, int name) {
    return sTryingShape[name] ? sTriedShape[name] : w.shape[gSaveContext.linkAge][name];
}

// Half the width of his fist along the grip: where a list's `shape` starts the arms, equip_fit.py's GRIP_HALF.
float GripHalf(const Wield& w) {
    const float given = w.armsFrom[gSaveContext.linkAge];
    return given > 0.0f ? given : LINK_IS_ADULT ? 200.0f : 145.0f;
}

// The item's shape in first person, or as RS made it. In the hand limb's space, before any roll: equip_fit.py's reshape.
struct Shape {
    float stretch = 1.0f, s = 0.0f, c = 1.0f, armsFrom = 0.0f, gripY = 0.0f, across = 1.0f, gripZ = 0.0f, leanS = 0.0f,
          leanC = 1.0f;
    bool changes = false;
};

Shape ShapeNow(const Wield& w, bool firstPerson) {
    const float stretch = ShapeOf(w, kStretch), bend = ShapeOf(w, kBend), slim = ShapeOf(w, kSlim),
                lean = (float)DEG_TO_RAD(ShapeOf(w, kLean));
    if (!firstPerson || (stretch == 0.0f && bend == 0.0f && slim == 0.0f && lean == 0.0f)) {
        return {};
    }
    const int age = gSaveContext.linkAge;
    const float a = (float)DEG_TO_RAD(bend);
    return { 1.0f + stretch / 100.0f, sinf(a), cosf(a), GripHalf(w), w.gripY[age],
             1.0f - slim / 100.0f, w.gripZ[age], sinf(lean), cosf(lean), true };
}

// The last of it: the whole item tipped across the line he aims along.
Vec3f Lean(const Shape& to, const Vec3f& p, float z) {
    const float dz = p.z - z;
    return { p.x * to.leanC - dz * to.leanS, p.y, z + p.x * to.leanS + dz * to.leanC };
}

Vec3f Reshape(const Shape& to, const Vec3f& p, Vec3f* normal = nullptr) {
    const float side = p.x < 0.0f ? -1.0f : 1.0f;
    const float x = fabsf(p.x) * to.stretch, out = x - to.armsFrom;
    const float z = to.gripZ + (p.z - to.gripZ) * to.across;
    if (normal != nullptr) {
        normal->z /= to.across;
    }
    if (normal != nullptr && out > 0.0f) {
        const float nx = side * normal->x, ny = normal->y;
        normal->x = side * (nx * to.c + ny * to.s);
        normal->y = ny * to.c - nx * to.s;
    }
    if (normal != nullptr) {
        *normal = Lean(to, *normal, 0.0f);
    }
    if (!to.changes || out <= 0.0f) {
        return Lean(to, { side * x, p.y, z }, to.gripZ);
    }
    const float dy = p.y - to.gripY;
    return Lean(to, { side * (to.armsFrom + out * to.c + dy * to.s), to.gripY - out * to.s + dy * to.c, z }, to.gripZ);
}

// A copy of one of the item's triangle lists whose vertices are in the hand limb's space, reshaped: the archive's own
// are whole RS units, too coarse to bend. Null when the list loads no vertices (a material), which is drawn as it is.
// Copied for each draw, as FirstPersonArmOf's is.
Gfx* ReshapedTriangles(PlayState* play, const Wield& w, const Shape& to, const char* path) {
    auto resources = Ship::Context::GetRawInstance()->GetResourceManager();
    auto list = std::dynamic_pointer_cast<Fast::DisplayList>(resources->LoadResource(path, true));
    if (list == nullptr) {
        return nullptr;
    }
    const auto& from = list->Instructions;
    const auto isLoad = [](const Gfx& g) { return (uint8_t)(g.words.w0 >> 24) == (uint8_t)G_VTX_OTR_FILEPATH; };
    if (std::none_of(from.begin(), from.end(), isLoad)) {
        return nullptr;
    }
    const MtxF& m = w.fit[gSaveContext.linkAge];
    Gfx* copy = (Gfx*)Graph_Alloc(play->state.gfxCtx, from.size() * sizeof(Gfx));
    for (size_t i = 0; i < from.size(); i++) {
        copy[i] = from[i];
        if (!isLoad(from[i]) || i + 1 == from.size()) {
            continue;
        }
        // Two commands: the path, then how many, where they go and which is the first.
        const Vtx* vertices = (const Vtx*)resources->GetResourceRawPointer((const char*)from[i].words.w1);
        const Gfx& what = from[i + 1];
        const int count = (int)what.words.w0, into = (int)(what.words.w1 >> 16);
        const Gfx skip = gsDPPipeSync();
        copy[i] = skip;
        copy[++i] = skip;
        if (vertices == nullptr) {
            continue;
        }
        vertices += what.words.w1 & 0xFFFF;
        Vtx* moved = (Vtx*)Graph_Alloc(play->state.gfxCtx, count * sizeof(Vtx));
        for (int k = 0; k < count; k++) {
            moved[k] = vertices[k];
            const auto& p = vertices[k].v.ob;
            const auto& n = vertices[k].n.n;
            Vec3f normal = { m.xx * n[0] + m.xy * n[1] + m.xz * n[2], m.yx * n[0] + m.yy * n[1] + m.yz * n[2],
                             m.zx * n[0] + m.zy * n[1] + m.zz * n[2] };
            const Vec3f at = Reshape(to, { m.xx * p[0] + m.xy * p[1] + m.xz * p[2] + m.xw,
                                           m.yx * p[0] + m.yy * p[1] + m.yz * p[2] + m.yw,
                                           m.zx * p[0] + m.zy * p[1] + m.zz * p[2] + m.zw }, &normal);
            const float size = sqrtf(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            const float unit = size > 0.0f ? 127.0f / size : 0.0f;
            moved[k].v.ob[0] = (s16)lroundf(at.x);
            moved[k].v.ob[1] = (s16)lroundf(at.y);
            moved[k].v.ob[2] = (s16)lroundf(at.z);
            moved[k].n.n[0] = (s8)lroundf(normal.x * unit);
            moved[k].n.n[1] = (s8)lroundf(normal.y * unit);
            moved[k].n.n[2] = (s8)lroundf(normal.z * unit);
        }
        Gfx* load = &copy[i];
        gSPVertex(load, (uintptr_t)moved, count, into);
    }
    return copy;
}

// The item's own list, its triangle lists swapped for reshaped ones.
Gfx* ReshapedItem(PlayState* play, const Wield& w, const Shape& to) {
    const auto& from = w.list->Instructions;
    Gfx* copy = (Gfx*)Graph_Alloc(play->state.gfxCtx, from.size() * sizeof(Gfx));
    for (size_t i = 0; i < from.size(); i++) {
        copy[i] = from[i];
        if ((uint8_t)(from[i].words.w0 >> 24) == (uint8_t)G_DL_OTR_FILEPATH) {
            Gfx* triangles = ReshapedTriangles(play, w, to, (const char*)from[i].words.w1);
            if (triangles != nullptr) {
                Gfx* call = &copy[i];
                gSPDisplayList(call, triangles);
            }
        }
    }
    return copy;
}

// What a limb draws of its own, if anything, then the item at `at`. The item's materials set modes the limbs after it do
// not reset, so the setup every limb starts from is put back behind it.
//
// The frames between two ticks move a matrix from where the same call put it the tick before. `place` tells his hand from
// his back: without it a sword just put away would start from how it lay in his hand.
Gfx* LimbWithItem(PlayState* play, Gfx* limb, Gfx* item, MtxF& at, s32 place) {
    Mtx* fit = (Mtx*)Graph_Alloc(play->state.gfxCtx, sizeof(Mtx));
    FrameInterpolation_RecordOpenChild("RsWield", place);
    Matrix_MtxFToMtx(&at, fit);
    FrameInterpolation_RecordCloseChild();
    Gfx* list = (Gfx*)Graph_Alloc(play->state.gfxCtx, 16 * sizeof(Gfx));
    Gfx* p = list;
    if (limb != nullptr) {
        gSPDisplayList(p++, limb);
    }
    gSPMatrix(p++, fit, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    gSPDisplayList(p++, item);
    gSPPopMatrix(p++, G_MTX_MODELVIEW);
    p = Gfx_SetupDL(p, SETUPDL_25);
    gSPEndDisplayList(p++);
    return list;
}

// The hand, then the item under its fit, turned `roll` degrees about the grip, and by `turn` after that.
Gfx* HandWithItem(PlayState* play, Gfx* hand, const Wield& w, const Vec3f& moved, const Shape& shape, float roll,
                  const MtxF* turn = nullptr) {
    MtxF at = w.fit[gSaveContext.linkAge];
    if (shape.changes) { // its vertices are already where the fit puts them
        at = {};
        at.xx = at.yy = at.zz = at.ww = 1.0f;
    }
    const Vec3f x = Roll(w, roll, { at.xx, at.yx, at.zx }, true), y = Roll(w, roll, { at.xy, at.yy, at.zy }, true),
                z = Roll(w, roll, { at.xz, at.yz, at.zz }, true), o = Roll(w, roll, { at.xw, at.yw, at.zw });
    at.xx = x.x, at.yx = x.y, at.zx = x.z;
    at.xy = y.x, at.yy = y.y, at.zy = y.z;
    at.xz = z.x, at.yz = z.y, at.zz = z.z;
    at.xw = o.x + moved.x, at.yw = o.y + moved.y, at.zw = o.z + moved.z;
    if (turn != nullptr) {
        MtxF by = *turn, before = at;
        SkinMatrix_MtxFMtxFMult(&by, &before, &at);
    }
    return LimbWithItem(play, hand, shape.changes ? ReshapedItem(play, w, shape) : (Gfx*)w.list->Instructions.data(), at,
                        PLAYER_LIMB_L_HAND);
}

// Where a limb is in his upper body's space, by way of the limbs between: from the pose alone, whatever is drawn.
MtxF InUpperBody(const Player* player, std::initializer_list<s32> limbs) {
    MtxF at;
    SkinMatrix_Clear(&at);
    for (const s32 limb : limbs) {
        const LodLimb* bone = (const LodLimb*)SEGMENTED_TO_VIRTUAL(player->skelAnime.skeleton[limb - 1]);
        const Vec3s& rot = player->skelAnime.jointTable[limb];
        MtxF own, before = at;
        SkinMatrix_SetTranslateRotateZYX(&own, rot.x, rot.y, rot.z, bone->jointPos.x, bone->jointPos.y, bone->jointPos.z);
        SkinMatrix_MtxFMtxFMult(&before, &own, &at);
    }
    return at;
}

// Turning about an axis through the origin, which need not be a unit long.
MtxF TurnAbout(const Vec3f& axis, float radians) {
    const float size = sqrtf(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
    MtxF turn;
    SkinMatrix_Clear(&turn);
    if (size > 0.0001f) {
        SkinMatrix_SetRotateAxis(&turn, (s16)(s32)(radians * (32768.0f / (float)M_PI)), axis.x / size, axis.y / size,
                                 axis.z / size);
    }
    return turn;
}

Vec3f Cross(const Vec3f& a, const Vec3f& b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

float Dot(const Vec3f& a, const Vec3f& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// As he puts a sword away, what turns it in his fist, in the hand limb's space, so that it leaves his hand lying as it will
// on his back. His hand comes to his shoulder with the blade's other side out: vanilla's swords are the same on both sides,
// and a curved one was seen to flip over (#367). The blade is rolled over about its own length and, by the last tick,
// swung the rest of the way. False while he is not putting it away.
bool TurnPuttingAway(Player* player, const Wield& w, MtxF* turn) {
    const float share = Player_PutAwayShare(player);
    if (share <= 0.0f) {
        return false;
    }
    const int age = gSaveContext.linkAge;
    MtxF hand = InUpperBody(player, { PLAYER_LIMB_L_SHOULDER, PLAYER_LIMB_L_FOREARM, PLAYER_LIMB_L_HAND });
    MtxF sheath = InUpperBody(player, { PLAYER_LIMB_SHEATH });
    MtxF fit = w.fit[age], back = w.back[age], held, put;
    SkinMatrix_MtxFMtxFMult(&hand, &fit, &held);
    SkinMatrix_MtxFMtxFMult(&sheath, &back, &put);
    // The archive's z runs down the blade and its y toward an edge.
    const auto unit = [](float x, float y, float z) {
        const float size = sqrtf(x * x + y * y + z * z);
        return Vec3f{ x / size, y / size, z / size };
    };
    const Vec3f blade = unit(held.xz, held.yz, held.zz), to = unit(put.xz, put.yz, put.zz);
    const Vec3f edge = unit(held.xy, held.yy, held.zy), toEdge = unit(put.xy, put.yy, put.zy);
    const Vec3f axis = Cross(blade, to);
    const float swing = acosf(CLAMP(Dot(blade, to), -1.0f, 1.0f));
    MtxF all = TurnAbout(axis, swing);
    Vec3f from = edge, swung;
    SkinMatrix_Vec3fMtxFMultXYZ(&all, &from, &swung);
    float roll = atan2f(Dot(Cross(swung, toEdge), to), Dot(swung, toEdge));
    // About half a turn, so it must go the same way round on every tick.
    if (roll < -(float)M_PI / 2.0f) {
        roll += 2.0f * (float)M_PI;
    }
    MtxF rolled = TurnAbout(blade, roll * share), swinging = TurnAbout(axis, swing * share), inBody, step, toHand, inHand;
    SkinMatrix_MtxFMtxFMult(&swinging, &rolled, &inBody);
    // To the hand limb's space, about the middle of his fist.
    hand.xw = hand.yw = hand.zw = 0.0f;
    SkinMatrix_Invert(&hand, &toHand);
    SkinMatrix_MtxFMtxFMult(&inBody, &hand, &step);
    SkinMatrix_MtxFMtxFMult(&toHand, &step, &inHand);
    Vec3f fist = { 0.0f, w.gripY[age], w.gripZ[age] }, moved;
    SkinMatrix_Vec3fMtxFMultXYZ(&inHand, &fist, &moved);
    *turn = inHand;
    turn->xw = fist.x - moved.x;
    turn->yw = fist.y - moved.y;
    turn->zw = fist.z - moved.z;
    return true;
}

// A sword in his left fist.
Gfx* FistWithSword(PlayState* play, const Wield& w, const MtxF* turn = nullptr) {
    Gfx* fist = ResourceMgr_LoadGfxByName(LINK_IS_ADULT ? gLinkAdultLeftHandClosedNearDL : gLinkChildLeftFistNearDL);
    return HandWithItem(play, fist, w, {}, {}, RollOf(w, kCarried), turn);
}

// What his back shows with a gear sword on B, in place of vanilla's one list of scabbard, sword and shield: the shield if it
// is there, and the sword if it is put away. Never vanilla's scabbard, which no gear fits. Null for nothing.
Gfx* BackWithSword(PlayState* play, const Wield& w, int shield, bool shieldThere, bool swordThere) {
    Gfx* alone = shieldThere ? ShieldOnBack(play, shield) : nullptr;
    if (!swordThere) {
        return alone;
    }
    MtxF at = w.back[gSaveContext.linkAge];
    return LimbWithItem(play, alone, (Gfx*)w.list->Instructions.data(), at, PLAYER_LIMB_SHEATH);
}

// Moves an arm, and so all it holds, to his left, before its shoulder is placed. The body and the head stay, and with the
// head the view. The arrow's true place is put back in SlideArrow, so it flies from where it did.
void ShiftLeft(const Wield& w, const Player* player) {
    const float left = ShapeOf(w, kLeft) * player->actor.scale.x;
    const s16 yaw = player->actor.shape.rot.y;
    sShifted = { Math_CosS(yaw) * left, 0.0f, -Math_SinS(yaw) * left };
    MtxF m;
    Matrix_Get(&m);
    const auto along = [&](float x, float y, float z) {
        return (sShifted.x * x + sShifted.y * y + sShifted.z * z) / (x * x + y * y + z * z);
    };
    Matrix_Translate(along(m.xx, m.yx, m.zx), along(m.xy, m.yy, m.zy), along(m.xz, m.yz, m.zz), MTXMODE_APPLY);
}

// A gear sword, in his hand or on his back. Vanilla's first person hides both, and a null list stays so.
void DrawSword(s32 limb, Gfx** dList, Player* player, PlayState* play) {
    if (player != GET_PLAYER(play) || IsFirstPerson(player)) {
        return;
    }
    if (limb == PLAYER_LIMB_L_HAND && *dList != nullptr && player->leftHandType == PLAYER_MODELTYPE_LH_SWORD &&
        RsGear_HoldsSword(player)) {
        const Wield* w = SwordOnB();
        if (w != nullptr) {
            MtxF turn;
            *dList = FistWithSword(play, *w, TurnPuttingAway(player, *w, &turn) ? &turn : nullptr);
            sDrawn.swords++;
        }
    }
    // The list may be null here: vanilla gives young Link no scabbard without the Kokiri Sword on B.
    const int sheath = player->sheathType;
    if (limb == PLAYER_LIMB_SHEATH && sheath >= PLAYER_MODELTYPE_SHEATH_16 && sheath <= PLAYER_MODELTYPE_SHEATH_19) {
        const Wield* w = SwordOnB();
        if (w != nullptr) {
            const bool put = sheath == PLAYER_MODELTYPE_SHEATH_16 || sheath == PLAYER_MODELTYPE_SHEATH_18;
            *dList = BackWithSword(play, *w, player->currentShield,
                                   sheath == PLAYER_MODELTYPE_SHEATH_18 || sheath == PLAYER_MODELTYPE_SHEATH_19, put);
            sDrawn.backs += put;
        }
    }
}

// The same for the scroll's Link, who always has his sword drawn (Player_OverrideLimbDrawPause, PauseLink.cpp).
void DrawPortraitSword(s32 limb, Gfx** dList, PlayState* play) {
    // With SoH's Triforce pose his hands are empty.
    if ((limb != PLAYER_LIMB_L_HAND && limb != PLAYER_LIMB_SHEATH) ||
        CVarGetInteger(CVAR_GENERAL("PauseMenuAnimatedLinkTriforce"), 0)) {
        return;
    }
    const Wield* w = SwordOnB();
    if (w == nullptr) {
        return;
    }
    const int shield = SHIELD_EQUIP_TO_PLAYER(CUR_EQUIP_VALUE(EQUIP_TYPE_SHIELD));
    *dList = limb == PLAYER_LIMB_L_HAND
                 ? FistWithSword(play, *w)
                 : BackWithSword(play, *w, shield, LINK_IS_CHILD && shield == PLAYER_SHIELD_HYLIAN, false);
    sDrawn.portraits++;
}

void DrawLimb(s32 limb, Gfx** dList, Player* player, PlayState* play) {
    DrawSword(limb, dList, player, play);
    const Wield* w = HeldBow(player, play);
    if (w == nullptr) {
        return;
    }
    const bool firstPerson = IsFirstPerson(player);
    // Vanilla draws the child no left arm here: a slingshot shows none. With a bow it is what brings the arrow. This
    // is his third-person one: large blocks this close, but closed. His right arm's first-person mesh, mirrored, has a
    // hole where the slingshot's handle goes, and with only an arrow in it that shows.
    if (firstPerson && LINK_IS_CHILD && (limb == PLAYER_LIMB_L_FOREARM || limb == PLAYER_LIMB_L_HAND)) {
        *dList = ResourceMgr_LoadGfxByName(limb == PLAYER_LIMB_L_HAND ? gLinkChildLeftFistNearDL
                                                                     : gLinkChildLeftForearmNearDL);
        return;
    }
    if (firstPerson && (limb == PLAYER_LIMB_L_SHOULDER || limb == PLAYER_LIMB_R_SHOULDER)) {
        ShiftLeft(*w, player);
    }
    if (limb != PLAYER_LIMB_R_HAND || *dList == nullptr) {
        return;
    }
    const int pose = (player->stateFlags1 & PLAYER_STATE1_READY_TO_FIRE) ? kDrawn : firstPerson ? kAimed : kCarried;
    Math_SmoothStepToF(&sRoll, RollOf(*w, pose), kRollShare, kRollMost, kRollLeast);
    if (firstPerson) {
        // By how far the string is back, not by time: as he starts to draw, and just after a shot, it still runs by his
        // hand and would cross it.
        const float back = CLAMP(player->unk_858, 0.0f, 1.0f);
        sLowerRoll = RollOf(*w, kString) + (RollOf(*w, kDrawn) - RollOf(*w, kString)) * back;
    } else {
        Math_SmoothStepToF(&sLowerRoll, RollOf(*w, pose), kRollShare, kRollMost, kRollLeast);
    }
    Gfx* hand = firstPerson ? FirstPersonArmOf(play, *w) : nullptr;
    const Vec3f moved = hand != nullptr ? w->first[gSaveContext.linkAge] : Vec3f{};
    if (hand == nullptr) {
        hand = ResourceMgr_LoadGfxByName(LINK_IS_ADULT ? gLinkAdultRightHandClosedNearDL
                                                       : gLinkChildRightHandClosedNearDL);
    }
    *dList = HandWithItem(play, hand, *w, moved, ShapeNow(*w, firstPerson), sRoll);
    sDrawn.fists++;
    sDrawn.firstPerson += firstPerson;
}

// An arrow being held or in flight, and how far aside of its true place it is drawn, in the world's units. Only the
// drawing moves: where the arrow is, where it flies and what it hits stay Player's and its own.
struct AsideArrow {
    Actor* actor = nullptr; // compared, never followed: it may be long gone
    const ArrowModel* model = nullptr; // what it is drawn as: the bow's that nocked it, or vanilla's
    bool plain = false; // drawn where it is, for the rest of its life
    Vec3f by = {};
    Vec3f drawnBy = {};  // when it was last drawn
    bool placed = false; // since then
    bool loosed = false;
    Vec3f from = {}; // where it was loosed
    float reach = 0.0f; // and how far it is to what it will meet
    Vec3f grip = {};    // where the bow was then
    Vec3f moved = {};   // and how far it has gone since
    // Its trail's points on its true line, and how much of the way aside each is drawn.
    struct {
        Vec3f tip, base;
        float share;
    } trail[16];
    int trailed = 0;
    u32 trailedAt = 0; // the tick of the last
};
// More than are ever about: one is loosed about every second, and stays for 12 ticks of flight and up to 60 in a wall.
AsideArrow sArrows[16];
int sNextArrow = 0;
const AsideArrow* sDrawing = nullptr; // the one EnArrow's own draw is running for
ActorFunc sArrowDraw = nullptr; // EnArrow's own, the same for all of them

AsideArrow* AsideOf(const Actor* arrow) {
    for (AsideArrow& aside : sArrows) {
        if (aside.actor == arrow) {
            return &aside;
        }
    }
    return nullptr;
}

// EnArrow's own draw, which asks for the model through VB_EN_ARROW_DRAW_MODEL.
void DrawArrowAs(const AsideArrow& aside, PlayState* play) {
    sDrawing = &aside;
    sArrowDraw(aside.actor, play);
    sDrawing = nullptr;
}

// How far up the grip a nocked arrow passes at least, in halves of the fist's width. With his hands together it is over
// the fist and still in his other hand, higher and its feathers come out of the back of that. Drawn back it is over the
// fingertips too, where the adult's reach 1.8, and just under where a fully drawn arrow lies, 2.27.
constexpr float kArrowAboveTogether = 1.5f;
constexpr float kArrowAboveDrawn = 2.25f;
constexpr float kArrowDrawn = 400.0f; // how far behind the wood its origin is by then, in the limb's units
constexpr float kFollowMost = 5.0f; // how far the near end of its line follows the bow
constexpr float kArrowRange = 2700.0f; // as far as an arrow flies: 12 ticks at 225

// How far ahead of a loosed arrow the first floor or wall on its line is.
float ReachOf(Actor* arrow, PlayState* play) {
    const Vec3s& rot = arrow->world.rot;
    Vec3f from = arrow->world.pos, hit;
    Vec3f to = { from.x + Math_SinS(rot.y) * Math_CosS(rot.x) * kArrowRange, from.y - Math_SinS(rot.x) * kArrowRange,
                 from.z + Math_CosS(rot.y) * Math_CosS(rot.x) * kArrowRange };
    CollisionPoly* poly = nullptr;
    s32 bgId;
    const bool met = BgCheck_ProjectileLineTest(&play->colCtx, &from, &to, &hit, &poly, true, true, true, true, &bgId);
    return met ? fmaxf(1.0f, Math_Vec3f_DistXYZ(&from, &hit)) : kArrowRange;
}

// How far aside the near end of a loosed arrow's line is now. As he relaxes after a shot the bow goes a few units
// sideways, and the line goes with it, or it no longer comes from where the arrow lay. Not once he reaches for the next:
// his arm swings then.
Vec3f LineAside(AsideArrow& aside, PlayState* play) {
    Player* player = GET_PLAYER(play);
    if (IsFirstPerson(player) && !(player->stateFlags1 & PLAYER_STATE1_READY_TO_FIRE)) {
        const Vec3f moved = { sGrip.x - aside.grip.x, sGrip.y - aside.grip.y, sGrip.z - aside.grip.z };
        const float size = sqrtf(moved.x * moved.x + moved.y * moved.y + moved.z * moved.z);
        const float keep = size > kFollowMost ? kFollowMost / size : 1.0f;
        aside.moved = { moved.x * keep, moved.y * keep, moved.z * keep };
    }
    return { aside.by.x + aside.moved.x, aside.by.y + aside.moved.y, aside.by.z + aside.moved.z };
}

// Lays a loosed arrow's whole trail again along the line it is on now. The effect keeps whole units, cut off rather than
// rounded, which alone puts it up to one to the side; this rounds.
//
// `had` is how many points the effect had before this draw. One a tick: a draw again within it, with the game held still
// and his eye not, would add another in the same place, and the piece that fades the trail in would have no length.
void LayTrail(AsideArrow& aside, const EnArrow& arrow, EffectBlure* trail, int had, const Vec3f& line, float share,
              u32 tick) {
    const WeaponInfo& now = arrow.weaponInfo;
    const Vec3f tip = { now.tip.x - line.x * share, now.tip.y - line.y * share, now.tip.z - line.z * share };
    const Vec3f base = { now.base.x - line.x * share, now.base.y - line.y * share, now.base.z - line.z * share };
    if (trail->numElements > had) {
        if (aside.trailed > 0 && aside.trailedAt == tick) {
            trail->elements[had].state = 2; // unused, as the effect marks it
            trail->numElements = (u8)had;
            aside.trail[aside.trailed - 1] = { tip, base, share };
        } else if (aside.trailed < (int)std::size(aside.trail)) {
            aside.trail[aside.trailed++] = { tip, base, share };
        }
        aside.trailedAt = tick;
    }
    // From the newest back: the oldest are the first to go.
    const auto put = [&](Vec3s& to, const Vec3f& at, float part) {
        to = { (s16)lroundf(at.x + line.x * part), (s16)lroundf(at.y + line.y * part),
               (s16)lroundf(at.z + line.z * part) };
    };
    for (int e = trail->numElements - 1, i = aside.trailed - 1; e >= 0 && i >= 0; e--, i--) {
        put(trail->elements[e].p1, aside.trail[i].tip, aside.trail[i].share);
        put(trail->elements[e].p2, aside.trail[i].base, aside.trail[i].share);
    }
}

// Beside the wood while nocked. Once loosed the distance closes evenly all the way to what it meets, so it is seen to fly
// one straight line from the bow to there. Closed any sooner its trail bends, young Link's plainly: his is slid the
// furthest.
void DrawArrowAside(Actor* actor, PlayState* play) {
    AsideArrow* aside = AsideOf(actor);
    EnArrow* arrow = (EnArrow*)actor;
    if (aside == nullptr) {
        actor->draw = sArrowDraw;
        sArrowDraw(actor, play);
        return;
    }
    aside->plain |= actor->parent != nullptr && !aside->placed;
    if (aside->plain) {
        DrawArrowAs(*aside, play);
        return;
    }
    float share = 1.0f;
    Vec3f by = aside->by;
    if (actor->parent == nullptr) {
        if (!aside->loosed) {
            aside->loosed = true;
            aside->grip = sGrip;
            aside->from = actor->world.pos;
            aside->reach = ReachOf(actor, play);
        }
        share = fmaxf(0.0f, 1.0f - Math_Vec3f_DistXYZ(&aside->from, &actor->world.pos) / aside->reach);
        if (arrow->touchedPoly || arrow->hitFlags != 0) {
            share = 0.0f; // it sticks where it is
            sDrawn.arrowMet = actor->world.pos;
        }
        by = LineAside(*aside, play);
    }
    aside->placed = false;
    MtxF m;
    Matrix_Get(&m);
    const Vec3f line = by;
    by = { line.x * share, line.y * share, line.z * share };
    const auto along = [&](float x, float y, float z) {
        return (by.x * x + by.y * y + by.z * z) / (x * x + y * y + z * z);
    };
    Matrix_Translate(along(m.xx, m.yx, m.zx), along(m.xy, m.yy, m.zy), along(m.xz, m.yz, m.zz), MTXMODE_APPLY);
    EffectBlure* trail =
        actor->params <= ARROW_LIGHT ? (EffectBlure*)Effect_GetByIndex(arrow->effectIndex) : nullptr;
    const int had = trail != nullptr ? trail->numElements : 0;
    DrawArrowAs(*aside, play);
    // EnArrow sets what it hits with from its drawing: this tick's place and the last one's. Put both back.
    Vec3f* quad = arrow->collider.dim.quad;
    const WeaponInfo& now = arrow->weaponInfo;
    if (now.active && quad[0].x == now.base.x && quad[0].y == now.base.y && quad[0].z == now.base.z) {
        const Vec3f& last = aside->drawnBy;
        Vec3f a = { quad[0].x - by.x, quad[0].y - by.y, quad[0].z - by.z };
        Vec3f b = { quad[1].x - by.x, quad[1].y - by.y, quad[1].z - by.z };
        Vec3f c = { quad[2].x - last.x, quad[2].y - last.y, quad[2].z - last.z };
        Vec3f d = { quad[3].x - last.x, quad[3].y - last.y, quad[3].z - last.z };
        Collider_SetQuadVertices(&arrow->collider, &a, &b, &c, &d);
    }
    aside->drawnBy = by;
    if (aside->loosed && trail != nullptr) {
        LayTrail(*aside, *arrow, trail, had, line, share, play->gameplayFrames);
    }
}

float ArrowZOf(const Wield& w) {
    return sTryingArrow ? w.gripZ[gSaveContext.linkAge] + sTriedArrow : w.arrowZ[gSaveContext.linkAge];
}

// Slides a nocked arrow, tip and tail alike, toward the palm's side until it passes beside the wood. Vanilla's lies near
// the middle of the hand, where vanilla's thin bow only just clears it. As his other hand first brings it to the bow,
// vanilla's also runs through the fist, so it is slid up along the grip until it is above that. The matrix is the hand
// limb's, moved to `limbAt`, and the arrow has already been put in his other hand, which draws first. Returns how far, in the limb's units.
float SlideArrow(Player* player, const Wield& w, const Vec3f& limbAt) {
    const int age = gSaveContext.linkAge;
    Actor* arrow = player->heldActor;
    if (!w.hasArrow[age] || !(player->stateFlags1 & PLAYER_STATE1_READY_TO_FIRE) || arrow == nullptr ||
        arrow->id != ACTOR_EN_ARROW || arrow->params > ARROW_0E || arrow->draw == nullptr) {
        return 0.0f;
    }
    MtxF m;
    Matrix_Get(&m);
    const Vec3f axes[3] = { { m.xx, m.yx, m.zx }, { m.xy, m.yy, m.zy }, { m.xz, m.yz, m.zz } };
    const auto toLimb = [&](const Vec3f& v) {
        float out[3];
        for (int i = 0; i < 3; i++) {
            const Vec3f& a = axes[i];
            out[i] = (v.x * a.x + v.y * a.y + v.z * a.z) / (a.x * a.x + a.y * a.y + a.z * a.z);
        }
        return Vec3f{ out[0], out[1], out[2] };
    };
    const Vec3s& rot = arrow->world.rot;
    const Vec3f way = toLimb({ Math_SinS(rot.y) * Math_CosS(rot.x), -Math_SinS(rot.x),
                               Math_CosS(rot.y) * Math_CosS(rot.x) });
    Vec3f at = toLimb({ arrow->world.pos.x - m.xw, arrow->world.pos.y - m.yw, arrow->world.pos.z - m.zw });
    at.x += limbAt.x;
    at.y += limbAt.y;
    at.z += limbAt.z;
    const Vec3f moved = IsFirstPerson(player) ? w.first[age] : Vec3f{};
    const float woodY = w.arrowY[age] + moved.y;
    // Where its line passes the wood, ahead of its origin or, before it is drawn back, behind. On its way from the
    // quiver it does not point past the bow yet, and is left where it is. It is still drawn through DrawArrowAside: the
    // frames between two ticks need the same matrix calls in both.
    float up = 0.0f, aside = 0.0f;
    if (way.y > 0.5f * sqrtf(way.x * way.x + way.y * way.y + way.z * way.z)) {
        const float ahead = (woodY - at.y) / way.y;
        sDrawn.arrowAt = { at.x + way.x * ahead, woodY, at.z + way.z * ahead };
        const float drawn = CLAMP((woodY - at.y) / kArrowDrawn, 0.0f, 1.0f);
        const float above = kArrowAboveTogether + (kArrowAboveDrawn - kArrowAboveTogether) * drawn;
        up = fmaxf(0.0f, above * GripHalf(w) + moved.x - sDrawn.arrowAt.x);
        aside = fmaxf(0.0f, ArrowZOf(w) + moved.z - sDrawn.arrowAt.z);
    }
    sDrawn.arrowUp = up;
    sDrawn.arrowMoved = aside;
    const Vec3f shifted = IsFirstPerson(player) ? sShifted : Vec3f{};
    arrow->world.pos = { arrow->world.pos.x - shifted.x, arrow->world.pos.y - shifted.y,
                         arrow->world.pos.z - shifted.z };
    AsideArrow* mine = AsideOf(arrow);
    if (mine == nullptr) {
        mine = &sArrows[sNextArrow];
        sNextArrow = (sNextArrow + 1) % (int)std::size(sArrows);
    }
    if (arrow->draw != DrawArrowAside) {
        sArrowDraw = arrow->draw;
        arrow->draw = DrawArrowAside;
        *mine = {};
    } else if (mine->plain) {
        *mine = {};
    }
    mine->actor = arrow;
    mine->model = ArrowOf(w);
    mine->loosed = false;
    mine->placed = true;
    mine->by = { shifted.x + m.xx * up + m.xz * aside, shifted.y + m.yx * up + m.yz * aside,
                 shifted.z + m.zx * up + m.zz * aside };
    sDrawn.arrows += aside > 0.0f;
    return aside;
}

} // namespace

// In vanilla's arrow skeleton, in place of its mesh, near or far. So it has all that the skeleton does: the tremble when
// it sticks, the tumble when it glances off.
static s32 ArrowLimb(PlayState* play, s32 limb, Gfx** dList, Vec3f* pos, Vec3s* rot, void* arg) {
    if (*dList == nullptr) {
        return false;
    }
    Mtx* fit = (Mtx*)Graph_Alloc(play->state.gfxCtx, sizeof(Mtx));
    MtxF at = sDrawing->model->fit;
    Matrix_MtxFToMtx(&at, fit);
    Gfx* list = (Gfx*)Graph_Alloc(play->state.gfxCtx, 16 * sizeof(Gfx));
    Gfx* p = list;
    gSPMatrix(p++, fit, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    gSPDisplayList(p++, (Gfx*)sDrawing->model->list->Instructions.data());
    gSPPopMatrix(p++, G_MTX_MODELVIEW);
    p = Gfx_SetupDL(p, SETUPDL_25);
    gSPEndDisplayList(p++);
    *dList = list;
    return false;
}

static bool DrawArrowModel(EnArrow* arrow, PlayState* play, s32 lod) {
    if (sDrawing == nullptr || sDrawing->actor != &arrow->actor || sDrawing->model == nullptr) {
        return false;
    }
    SkelAnime_DrawLod(play, arrow->skelAnime.skeleton, arrow->skelAnime.jointTable, ArrowLimb, NULL, arrow, lod);
    sDrawn.arrowModels++;
    return true;
}

// In place of vanilla's string, which is as long as vanilla's bow. The matrix is the hand limb's, moved to where
// vanilla's string is (`vanillaAt`). At file scope, as OPEN_DISPS declares a C function where it is used.
static bool DrawString(Player* player, PlayState* play, const Vec3f& vanillaAt) {
    const Wield* w = HeldBow(player, play);
    if (w == nullptr) {
        return false;
    }
    MtxF at;
    Matrix_Get(&at);
    sGrip = { at.xw, at.yw, at.zw };
    const float aside = SlideArrow(player, *w, vanillaAt);
    const int age = gSaveContext.linkAge;
    if (!w->hasString[age]) {
        return true;
    }
    // The ends go with the bow's arms and turn with them. The middle, where his other hand holds it, goes with the arrow.
    const Shape shape = ShapeNow(*w, IsFirstPerson(player));
    const Vec3f nocks[2] = { Roll(*w, sLowerRoll, Reshape(shape, w->string[age][0])),
                             Roll(*w, sRoll, Reshape(shape, w->string[age][1])) };
    const Vec3f back = { w->string[age][2].x, w->string[age][2].y, w->string[age][2].z + aside };
    // Straight between the nocks at rest. Just loosed, vanilla's swings nearly half a draw past that, which would take
    // this one through his fist and the wood.
    const float drawn = fmaxf(player->unk_858, -kStringPast);
    const Vec3f rest = { (nocks[0].x + nocks[1].x) / 2, (nocks[0].y + nocks[1].y) / 2, (nocks[0].z + nocks[1].z) / 2 };
    const Vec3f held = { rest.x + (back.x - rest.x) * drawn, rest.y + (back.y - rest.y) * drawn,
                         rest.z + (back.z - rest.z) * drawn };
    const Vec3f moved = IsFirstPerson(player) ? w->first[age] : Vec3f{};
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL_25Xlu(play->state.gfxCtx);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BOTH | G_LIGHTING); // the fog stays: the blender reads it
    gSPTexture(POLY_XLU_DISP++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);
    gDPSetCombineMode(POLY_XLU_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 225, 220, 205, 255);
    for (int half = 0; half < 2; half++) {
        // Both halves run toward +x: neither angle is near the half turn, where a frame between two ticks would spin.
        const Vec3f& from = half == 0 ? nocks[0] : held;
        const Vec3f& to = half == 0 ? held : nocks[1];
        const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
        const float flat = sqrtf(dx * dx + dy * dy);
        Matrix_Push();
        Matrix_Translate(from.x + moved.x - vanillaAt.x, from.y + moved.y - vanillaAt.y,
                         from.z + moved.z - vanillaAt.z, MTXMODE_APPLY);
        Matrix_RotateZ(atan2f(dy, dx), MTXMODE_APPLY);
        Matrix_RotateY(-atan2f(dz, flat), MTXMODE_APPLY);
        Matrix_Scale(sqrtf(flat * flat + dz * dz) / kStringLong, 1.0f, 1.0f, MTXMODE_APPLY);
        gSPMatrix(POLY_XLU_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPVertex(POLY_XLU_DISP++, (uintptr_t)sStringHalf, ARRAY_COUNT(sStringHalf), 0);
        for (int side = 0; side < 4; side++) {
            const int next = (side + 1) % 4;
            gSP2Triangles(POLY_XLU_DISP++, side, next, next + 4, 0, side, next + 4, side + 4, 0);
        }
        gSP2Triangles(POLY_XLU_DISP++, 0, 1, 2, 0, 0, 2, 3, 0);
        gSP2Triangles(POLY_XLU_DISP++, 4, 5, 6, 0, 4, 6, 7, 0);
        Matrix_Pop();
    }
    CLOSE_DISPS(play->state.gfxCtx);
    sDrawn.strings++;
    return true;
}

namespace {

// Once: ShipInit functions re-run on every config and preset load.
void RegisterWield() {
    static bool sRegistered = false;
    if (sRegistered) {
        return;
    }
    sRegistered = true;
    // By filter, which runs after every hook registered by id: SoH's customequipment.cpp answers the same one for a
    // pack's own bow, and the gear in his hand has to win whichever registered first.
    GameInteractor::Instance->RegisterGameHookForFilter<GameInteractor::OnVanillaBehavior>(
        [](GIVanillaBehavior flag, bool*, va_list) { return flag == VB_PLAYER_OVERRIDE_LIMB_DRAW; },
        [](GIVanillaBehavior, bool*, va_list original) {
            va_list args;
            va_copy(args, original);
            s32 limb = va_arg(args, s32);
            Gfx** dList = va_arg(args, Gfx**);
            Player* player = (Player*)va_arg(args, void*);
            PlayState* play = va_arg(args, PlayState*);
            DrawLimb(limb, dList, player, play);
            va_end(args);
        });
    GameInteractor::Instance->RegisterGameHookForFilter<GameInteractor::OnVanillaBehavior>(
        [](GIVanillaBehavior flag, bool*, va_list) { return flag == VB_PLAYER_OVERRIDE_LIMB_DRAW_PAUSE; },
        [](GIVanillaBehavior, bool*, va_list original) {
            va_list args;
            va_copy(args, original);
            s32 limb = va_arg(args, s32);
            Gfx** dList = va_arg(args, Gfx**);
            va_arg(args, void*); // Link himself, who is not the one drawn
            PlayState* play = va_arg(args, PlayState*);
            DrawPortraitSword(limb, dList, play);
            va_end(args);
        });
    REGISTER_VB_SHOULD(VB_PLAYER_DRAW_BOW_STRING, {
        Player* player = va_arg(args, Player*);
        PlayState* play = va_arg(args, PlayState*);
        const Vec3f* pos = va_arg(args, Vec3f*);
        if (DrawString(player, play, *pos)) {
            *should = false;
        }
    });
    REGISTER_VB_SHOULD(VB_EN_ARROW_DRAW_MODEL, {
        EnArrow* arrow = va_arg(args, EnArrow*);
        PlayState* play = va_arg(args, PlayState*);
        const s32 lod = va_arg(args, s32);
        if (DrawArrowModel(arrow, play, lod)) {
            *should = false;
        }
    });
}
RegisterShipInitFunc wieldInit(RegisterWield);

} // namespace

int32_t RsWieldConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "status" : args[0];
    if (sub == "status") {
        Player* player = gPlayState != nullptr ? GET_PLAYER(gPlayState) : nullptr;
        const RsGearDef* gear = player == nullptr ? nullptr : RsGear_HoldsSword(player) ? RsGear_SwordOnB() : RsGear_HeldBy(player);
        const Wield* w = gear != nullptr ? WieldOf(gear->token) : nullptr;
        const ArrowModel* arrow = w != nullptr ? ArrowOf(*w) : nullptr;
        const auto shape = [&](int name) { return w != nullptr ? ShapeOf(*w, name) : 0.0f; };
        const auto roll = [&](int name) { return w != nullptr ? RollOf(*w, name) : 0.0f; };
        Addf(lines, "op=status result=ok held=%s loaded=%d fists=%d first_person=%d swords=%d backs=%d portraits=%d strings=%d arrows=%d "
             "shoots=%s arrow_models=%d "
             "arrow_at=%.0f,%.0f,%.0f arrow_moved=%.0f arrow_up=%.0f arrow_met=%.2f,%.2f,%.2f roll=%.0f,%.0f,%.0f,%.0f roll_now=%.0f stretch=%.0f bend=%.0f slim=%.0f lean=%.0f left=%.0f",
             gear != nullptr ? gear->token : "none", w != nullptr, sDrawn.fists,
             sDrawn.firstPerson, sDrawn.swords, sDrawn.backs, sDrawn.portraits, sDrawn.strings, sDrawn.arrows, arrow != nullptr ? arrow->token.c_str() : "vanilla",
             sDrawn.arrowModels, sDrawn.arrowAt.x, sDrawn.arrowAt.y, sDrawn.arrowAt.z,
             sDrawn.arrowMoved, sDrawn.arrowUp, sDrawn.arrowMet.x, sDrawn.arrowMet.y, sDrawn.arrowMet.z, roll(kCarried), roll(kAimed), roll(kDrawn), roll(kString), sRoll,
             shape(kStretch), shape(kBend), shape(kSlim), shape(kLean), shape(kLeft));
        return 0;
    }
    if (sub == "roll" && args.size() == 2 && args[1] == "list") {
        std::fill(std::begin(sTryingRoll), std::end(sTryingRoll), false);
        std::fill(std::begin(sTryingShape), std::end(sTryingShape), false);
        sTryingArrow = false;
        Addf(lines, "op=roll result=ok roll=list");
        return 0;
    }
    const auto name = args.size() == 3 ? std::find(std::begin(kRollNames), std::end(kRollNames), args[1])
                                       : std::end(kRollNames);
    if (sub == "roll" && name != std::end(kRollNames)) {
        float degrees = 0.0f;
        std::istringstream in(args[2]);
        if (!(in >> degrees) || !in.eof() || !(fabsf(degrees) <= 180.0f)) {
            Addf(lines, "op=roll result=error error=bad_degrees");
            return 1;
        }
        const auto at = name - std::begin(kRollNames);
        sTryingRoll[at] = true;
        sTriedRoll[at] = degrees;
        Addf(lines, "op=roll result=ok name=%s roll=%s", *name, args[2].c_str());
        return 0;
    }
    const auto shaped = std::find(std::begin(kShapeNames), std::end(kShapeNames), sub);
    if (shaped != std::end(kShapeNames) && args.size() == 2) {
        float by = 0.0f;
        std::istringstream in(args[1]);
        if (!(in >> by) || !in.eof() || !(fabsf(by) <= (sub == "left" ? kLeftMost : kShapeMost))) {
            Addf(lines, "op=%s result=error error=bad_number", sub.c_str());
            return 1;
        }
        const auto at = shaped - std::begin(kShapeNames);
        sTryingShape[at] = true;
        sTriedShape[at] = by;
        Addf(lines, "op=%s result=ok by=%s", sub.c_str(), args[1].c_str());
        return 0;
    }
    if (sub == "arrow" && args.size() == 2) {
        float by = 0.0f;
        std::istringstream in(args[1]);
        if (!(in >> by) || !in.eof() || !(fabsf(by) <= kArrowMost)) {
            Addf(lines, "op=arrow result=error error=bad_number");
            return 1;
        }
        sTryingArrow = true;
        sTriedArrow = by;
        Addf(lines, "op=arrow result=ok by=%s", args[1].c_str());
        return 0;
    }
    Addf(lines, "op=%s result=error error=usage usage=status|roll_<carried|aimed|drawn|string>_<degrees>|roll_list|stretch_<percent>|bend_<degrees>|slim_<percent>|lean_<degrees>|left_<units>|arrow_<units>",
         sub == "roll" || sub == "arrow" || shaped != std::end(kShapeNames) ? sub.c_str() : "unknown");
    return 1;
}

namespace {

const ConsoleSink::Command wieldCommand(
    "wield", RsWieldConsole_Run,
    "How the RS gear in Link's hand is drawn (sturdy-bassoon#340): status | "
    "roll carried|aimed|drawn|string <degrees> | roll list | stretch <percent> | bend <degrees> | "
    "slim <percent> | lean <degrees> | left <units> | arrow <units>. `gear equip` puts it on a button.",
    { { "status|roll|stretch|bend|slim|lean|left|arrow", Ship::ArgumentType::TEXT },
      { "carried|aimed|drawn|string|list", Ship::ArgumentType::TEXT, true },
      { "degrees", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints wieldHints("wield", R"(
status              what Link holds, and how often it drew
roll                turns the item about its grip, until a restart
  carried           in third person: then degrees
  aimed             in first person with no arrow: then degrees
  drawn             with an arrow drawn back: then degrees
  string            the bowstring's lower end while aimed: then degrees
  list              the item's own rolls, shape and arrow again
stretch             first person only, until a restart: percent longer
bend                first person only, until a restart: degrees each arm is turned back toward him
slim                first person only, until a restart: percent narrower across
lean                first person only, until a restart: degrees its top is tipped toward the palm's side
left                first person only, until a restart: how far both arms and all they hold are to his left
arrow               until a restart: how far to the side of his fist's middle a nocked arrow lies
)");

} // namespace

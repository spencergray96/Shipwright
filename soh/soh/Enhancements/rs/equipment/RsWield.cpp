// RsWield.cpp - an RS item in Link's hand (sturdy-bassoon#340). RsWield.h says how it is drawn and where it comes from.

#include "RsWield.h"

#include <cmath>
#include <map>
#include <memory>
#include <sstream>
#include <vector>

#include <fast/resource/type/DisplayList.h>
#include <libultraship/bridge/consolevariablebridge.h>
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
#include "soh/cvar_prefixes.h"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"
}

using ConsoleSink::Addf;

namespace {

constexpr int kAges = 2; // LINK_AGE_ADULT, LINK_AGE_CHILD: the order of the arrays below
constexpr int kStringVerts = 16;
constexpr float kStringHalf = 10.0f; // half the string's width in limb units, vanilla's own
constexpr float kStringLeast = 0.05f; // of a full draw: below it the string is not drawn, as RS draws none

struct Wield {
    std::shared_ptr<Fast::DisplayList> list; // held: its address is stable only while the resource lives
    bool hasFit[kAges] = {};
    MtxF fit[kAges] = {};
    bool hasString[kAges] = {};
    Vec3f stringAt[kAges] = {};              // the middle of the line between the nocks, in the hand limb's space
    Vtx string[kAges][kStringVerts] = {};    // about that point, at full draw: the matrix scales y by the draw

    bool Ready() const {
        return list != nullptr && hasFit[LINK_AGE_ADULT] && hasFit[LINK_AGE_CHILD];
    }
};

// By token, once each: an entry that is not Ready is one already looked for and not found.
std::map<std::string, std::unique_ptr<Wield>> sWields;

struct {
    int32_t fists = 0;
    int32_t firstPerson = 0;
    int32_t strings = 0;
} sDrawn;

int AgeOf(const std::string& name) {
    return name == "adult" ? LINK_AGE_ADULT : name == "child" ? LINK_AGE_CHILD : -1;
}

Vtx StringVertex(float x, float y, float z) {
    Vtx v = {};
    v.v.ob[0] = (s16)lroundf(x);
    v.v.ob[1] = (s16)lroundf(y);
    v.v.ob[2] = (s16)lroundf(z);
    v.v.cn[0] = v.v.cn[1] = v.v.cn[2] = v.v.cn[3] = 255;
    return v;
}

// Two crossed ribbons a half, from each nock to the point the string is drawn back to, so it shows from any side.
void BuildString(Wield& w, int age, const float n[9]) {
    Vec3f at = { (n[0] + n[3]) / 2, (n[1] + n[4]) / 2, (n[2] + n[5]) / 2 };
    w.stringAt[age] = at;
    const Vec3f back = { n[6] - at.x, n[7] - at.y, n[8] - at.z };
    Vtx* v = w.string[age];
    for (int half = 0; half < 2; half++) {
        const Vec3f nock = { n[half * 3] - at.x, n[half * 3 + 1] - at.y, n[half * 3 + 2] - at.z };
        for (int across = 0; across < 2; across++) {
            const float dx = across ? kStringHalf : 0.0f;
            const float dz = across ? 0.0f : kStringHalf;
            *v++ = StringVertex(nock.x - dx, nock.y, nock.z - dz);
            *v++ = StringVertex(nock.x + dx, nock.y, nock.z + dz);
            *v++ = StringVertex(back.x + dx, back.y, back.z + dz);
            *v++ = StringVertex(back.x - dx, back.y, back.z - dz);
        }
    }
    w.hasString[age] = true;
}

// equip_fit.py's .fit: `hand <right|left>`, `fit <age> <12, row-major 3x4>`, `string <age> <nock, nock, drawn back>`.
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
            if (name != "right") {
                return false; // only the bow's slot is drawn, and he holds that in his right
            }
            continue;
        }
        const int age = AgeOf(name);
        const int count = what == "fit" ? 12 : what == "string" ? 9 : 0;
        if (age < 0 || count == 0) {
            return false;
        }
        float n[12];
        for (int i = 0; i < count; i++) {
            if (!(in >> n[i])) {
                return false;
            }
        }
        if (count == 9) {
            BuildString(w, age, n);
            continue;
        }
        MtxF& m = w.fit[age];
        m.xx = n[0], m.xy = n[1], m.xz = n[2], m.xw = n[3];
        m.yx = n[4], m.yy = n[5], m.yz = n[6], m.yw = n[7];
        m.zx = n[8], m.zy = n[9], m.zz = n[10], m.zw = n[11];
        m.ww = 1.0f;
        w.hasFit[age] = true;
    }
    return w.hasFit[LINK_AGE_ADULT] && w.hasFit[LINK_AGE_CHILD];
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
    auto file = archives->LoadFile(path + ".fit");
    if (file == nullptr || file->Buffer == nullptr || file->Buffer->size() <= file->BufferOffset ||
        !ReadFit(*w, std::string(file->Buffer->data() + file->BufferOffset,
                                 file->Buffer->size() - file->BufferOffset))) {
        SPDLOG_ERROR("[rs_wield] {}.fit does not read, or is for his left hand: Link holds vanilla's", path);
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

// What this player holds in place of the bow or slingshot, or null: another item, another player, or vanilla's.
const Wield* HeldBow(Player* player, PlayState* play) {
    if (player != GET_PLAYER(play) || (player->rightHandType != PLAYER_MODELTYPE_RH_BOW_SLINGSHOT &&
                                       player->rightHandType != PLAYER_MODELTYPE_RH_BOW_SLINGSHOT_2)) {
        return nullptr;
    }
    const char* token = CVarGetString(CVAR_RS_WIELD_BOW, "");
    const Wield* w = token[0] != '\0' ? WieldOf(token) : nullptr;
    return w;
}

// Vanilla's first-person arm without its weapon, by age. Its lists draw the weapon's triangles first and then the hand
// (the child's, his whole arm), finer than the third-person fist, so a copy with the first `weapon` triangles blanked
// is the arm alone. Copied for each draw: a kept copy would hold vertex pointers the interpreter resolved into it, past
// an unload of the list they came from. A list with another count is not vanilla's (a pack's own mesh): null, and the fist
// stands in.
struct FirstPersonArm {
    const char* path;
    int weapon;
    int total;
};
constexpr int kArmMost = 400; // commands; vanilla's longer list is 176

Gfx* FirstPersonArmOf(PlayState* play) {
    static const FirstPersonArm sArms[kAges] = {
        { gLinkAdultRightHandHoldingBowFirstPersonDL, 62, 172 },
        { gLinkChildRightArmStretchedSlingshotDL, 22, 196 },
    };
    const FirstPersonArm& a = sArms[gSaveContext.linkAge];
    const Gfx* from = ResourceMgr_LoadGfxByName(a.path);
    if (from == nullptr) {
        return nullptr;
    }
    Gfx* arm = (Gfx*)Graph_Alloc(play->state.gfxCtx, kArmMost * sizeof(Gfx));
    const Gfx blank = gsDPPipeSync();
    int tris = 0;
    for (int i = 0; i < kArmMost - 1; i++) {
        const uint8_t op = (uint8_t)(from[i].words.w0 >> 24);
        const int here = op == (uint8_t)G_TRI1 ? 1 : op == (uint8_t)G_TRI2 ? 2 : 0;
        arm[i] = here != 0 && tris < a.weapon ? blank : from[i];
        tris += here;
        if (op == (uint8_t)G_ENDDL) {
            return tris == a.total ? arm : nullptr;
        }
        // These carry a path's hash in a second word, which is no command.
        if (op == (uint8_t)G_SETTIMG_OTR_HASH || op == (uint8_t)G_VTX_OTR_HASH || op == (uint8_t)G_DL_OTR_HASH ||
            op == (uint8_t)G_MARKER) {
            i++;
            arm[i] = from[i];
        }
    }
    return nullptr;
}

// The hand, then the item under its fit. The item's materials set modes the limbs after it do not reset, so the
// setup every limb starts from is put back behind it.
Gfx* HandWithItem(PlayState* play, Gfx* hand, const Wield& w) {
    Mtx* fit = (Mtx*)Graph_Alloc(play->state.gfxCtx, sizeof(Mtx));
    Matrix_MtxFToMtx((MtxF*)&w.fit[gSaveContext.linkAge], fit);
    Gfx* list = (Gfx*)Graph_Alloc(play->state.gfxCtx, 16 * sizeof(Gfx));
    Gfx* p = list;
    gSPDisplayList(p++, hand);
    gSPMatrix(p++, fit, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    gSPDisplayList(p++, (Gfx*)w.list->Instructions.data());
    gSPPopMatrix(p++, G_MTX_MODELVIEW);
    p = Gfx_SetupDL(p, SETUPDL_25);
    gSPEndDisplayList(p++);
    return list;
}

void DrawLimb(s32 limb, Gfx** dList, Player* player, PlayState* play) {
    const Wield* w = HeldBow(player, play);
    if (w == nullptr) {
        return;
    }
    if (limb != PLAYER_LIMB_R_HAND || *dList == nullptr) {
        return;
    }
    const bool firstPerson = player->unk_6AD == 2;
    Gfx* hand = firstPerson ? FirstPersonArmOf(play) : nullptr;
    if (hand == nullptr) {
        hand = ResourceMgr_LoadGfxByName(LINK_IS_ADULT ? gLinkAdultRightHandClosedNearDL
                                                       : gLinkChildRightHandClosedNearDL);
    }
    *dList = HandWithItem(play, hand, *w);
    sDrawn.fists++;
    sDrawn.firstPerson += firstPerson;
}

} // namespace

// In place of vanilla's string, which is as long as vanilla's bow. The matrix is the hand limb's, moved to where
// vanilla's string is (`vanillaAt`). At file scope, as OPEN_DISPS declares a C function where it is used.
static bool DrawString(Player* player, PlayState* play, const Vec3f& vanillaAt) {
    const Wield* w = HeldBow(player, play);
    if (w == nullptr) {
        return false;
    }
    const int age = gSaveContext.linkAge;
    const float drawn = player->unk_858;
    if (!w->hasString[age] || drawn < kStringLeast) {
        return true;
    }
    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Matrix_Translate(w->stringAt[age].x - vanillaAt.x, w->stringAt[age].y - vanillaAt.y,
                     w->stringAt[age].z - vanillaAt.z, MTXMODE_APPLY);
    Matrix_Scale(1.0f, drawn, 1.0f, MTXMODE_APPLY);
    Gfx_SetupDL_25Xlu(play->state.gfxCtx);
    gSPMatrix(POLY_XLU_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPClearGeometryMode(POLY_XLU_DISP++, G_CULL_BOTH | G_LIGHTING); // the fog stays: the blender reads it
    gSPTexture(POLY_XLU_DISP++, 0, 0, 0, G_TX_RENDERTILE, G_OFF);
    gDPSetCombineMode(POLY_XLU_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(POLY_XLU_DISP++, 0, 0, 225, 220, 205, 255);
    gSPVertex(POLY_XLU_DISP++, (uintptr_t)w->string[age], kStringVerts, 0);
    for (int v = 0; v < kStringVerts; v += 4) {
        gSP2Triangles(POLY_XLU_DISP++, v, v + 1, v + 2, 0, v, v + 2, v + 3, 0);
    }
    Matrix_Pop();
    CLOSE_DISPS(play->state.gfxCtx);
    sDrawn.strings++;
    return true;
}

namespace {

// Registered always, the CVar read in the handler: a console command never re-runs ShipInit.
void RegisterWield() {
    static bool sRegistered = false;
    if (sRegistered) {
        return;
    }
    sRegistered = true;
    // By filter, which runs after every hook registered by id: SoH's customequipment.cpp answers the same one for a
    // pack's own bow, and the RS item has to win whichever registered first.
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
    REGISTER_VB_SHOULD(VB_PLAYER_DRAW_BOW_STRING, {
        Player* player = va_arg(args, Player*);
        PlayState* play = va_arg(args, PlayState*);
        const Vec3f* pos = va_arg(args, Vec3f*);
        if (DrawString(player, play, *pos)) {
            *should = false;
        }
    });
}
RegisterShipInitFunc wieldInit(RegisterWield);

} // namespace

int32_t RsWieldConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "status" : args[0];
    if (sub == "status") {
        const std::string token = CVarGetString(CVAR_RS_WIELD_BOW, "");
        Addf(lines, "op=status result=ok bow=%s loaded=%d fists=%d first_person=%d strings=%d",
             token.empty() ? "vanilla" : token.c_str(), !token.empty() && WieldOf(token) != nullptr, sDrawn.fists,
             sDrawn.firstPerson, sDrawn.strings);
        return 0;
    }
    if (sub == "bow" && args.size() == 2) {
        const bool vanilla = args[1] == "vanilla";
        if (!vanilla && WieldOf(args[1]) == nullptr) {
            Addf(lines, "op=bow result=error error=not_found");
            return 1;
        }
        CVarSetString(CVAR_RS_WIELD_BOW, vanilla ? "" : args[1].c_str());
        CVarSave();
        sDrawn = {};
        Addf(lines, "op=bow result=ok bow=%s", args[1].c_str());
        return 0;
    }
    Addf(lines, "op=%s result=error error=usage usage=status|bow_<token>|bow_vanilla",
         sub == "bow" ? "bow" : "unknown");
    return 1;
}

namespace {

const ConsoleSink::Command wieldCommand(
    "wield", RsWieldConsole_Run,
    "An RS item in Link's hand in place of the vanilla one (sturdy-bassoon#340): status | bow <token> | bow vanilla. "
    "The item is mods/rs-props-rs_wield_<token>.o2r; try magic_shortbow.",
    { { "status|bow", Ship::ArgumentType::TEXT }, { "token|vanilla", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints wieldHints("wield", R"(
status              what Link holds, and how often it drew
bow                 what replaces the bow and the slingshot
  magic_shortbow    the RS magic shortbow
  vanilla           the game's own bow and slingshot
)");

} // namespace

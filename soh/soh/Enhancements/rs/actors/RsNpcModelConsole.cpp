#include "RsNpcModelConsole.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

#include <fast/MtxPalette.h>
#include <fast/StaticMeshCache.h>

#include <ship/debug/Console.h>

#include "soh/ActorDB.h"
#include "soh/Enhancements/console/ConsoleSink.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
#include "RsNpcModel.h"
extern PlayState* gPlayState;
}
#include "soh/frame_interpolation.h" // the pose-blend test (sturdy-bassoon#335)

namespace {

using ConsoleSink::Addf;

#define RS_NPC_GRAMMAR                                                                                  \
    "status | blend [on|off|default] | fade [<seconds>|default] | play <idx|all> <name> | palette [on|off] | "     "skin [off|all|on|<text>] | blendtest [<seconds> <t>|off] | mtx [on|off|verify|room <slots>|room default]"

const char* kUsage = "op=usage result=error usage=\"rsnpc " RS_NPC_GRAMMAR "\"";

const char* OverrideName() {
    return gRsNpcLimbBlendOverride < 0 ? "default" : gRsNpcLimbBlendOverride ? "on" : "off";
}

const char* MotionName(s32 blends) {
    return blends ? "blend" : "steps";
}

// Every Rs_NpcModel in the scene, OLDEST FIRST (a new actor goes at the head of its list, RsBoatConsole's Boats()).
std::vector<RsNpcModel*> Npcs() {
    std::vector<RsNpcModel*> npcs;
    const s16 id = (s16)ActorDB::Instance->RetrieveId("Rs_NpcModel");
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_PROP].head; a != nullptr; a = a->next) {
        if (a->id == id && a->update != nullptr) {
            npcs.insert(npcs.begin(), reinterpret_cast<RsNpcModel*>(a));
        }
    }
    return npcs;
}

int32_t Status(std::vector<std::string>& lines) {
    if (gPlayState == nullptr) {
        Addf(lines, "op=status result=error error=no_scene");
        return 1;
    }
    const std::vector<RsNpcModel*> npcs = Npcs();
    int drawn = 0;
    for (size_t i = 0; i < npcs.size(); i++) {
        const RsNpcModel* npc = npcs[i];
        char seqs[160];
        RsNpcModel_ListSeqs(npc, seqs, sizeof(seqs));
        drawn += npc->actor.isDrawn ? 1 : 0;
        Addf(lines,
             "npc idx=%d id=%u route=%s own=%s draws=%s seq=%s seqs=%s showcase=%d walking=%d cull=%d drawn=%d x=%d z=%d",
             (int)i, (unsigned)(u16)npc->actor.params, npc->limbs ? "limbs" : "flipbook",
             MotionName(RsNpcModel_OwnBlends(npc)), MotionName(RsNpcModel_Blends(npc)), npc->seq, seqs[0] ? seqs : "none",
             npc->showcase, npc->walking, (int)lroundf(npc->actor.uncullZoneScale), npc->actor.isDrawn ? 1 : 0,
             (int)lroundf(npc->actor.world.pos.x), (int)lroundf(npc->actor.world.pos.z));
    }
    Addf(lines, "op=status result=ok count=%d drawn=%d override=%s fade=%.2f", (int)npcs.size(), drawn, OverrideName(),
         gRsNpcCrossFade);
    return 0;
}

int32_t Blend(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] == "on") {
            gRsNpcLimbBlendOverride = 1;
        } else if (args[1] == "off") {
            gRsNpcLimbBlendOverride = 0;
        } else if (args[1] == "default") {
            gRsNpcLimbBlendOverride = -1;
        } else {
            Addf(lines, "op=blend result=error error=bad_value");
            return 1;
        }
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=blend result=ok override=%s", OverrideName());
    return 0;
}

int32_t Fade(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] == "default") {
            gRsNpcCrossFade = RS_NPC_MODEL_CROSS_FADE_DEFAULT;
        } else {
            char* end = nullptr;
            const double v = strtod(args[1].c_str(), &end);
            if (end == args[1].c_str() || *end != '\0' || !(v >= 0.0 && v <= 5.0)) {
                Addf(lines, "op=fade result=error error=bad_value");
                return 1;
            }
            gRsNpcCrossFade = (f32)v;
        }
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=fade result=ok fade=%.2f", gRsNpcCrossFade);
    return 0;
}

int32_t Palette(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] == "on") {
            gRsNpcPalette = 1;
        } else if (args[1] == "off") {
            gRsNpcPalette = 0;
        } else {
            Addf(lines, "op=palette result=error error=bad_value");
            return 1;
        }
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=palette result=ok palette=%s", gRsNpcPalette ? "on" : "off");
    return 0;
}

const char* MtxName() {
    return gRsNpcMtx == RS_NPC_MTX_OFF ? "off" : gRsNpcMtx == RS_NPC_MTX_ON ? "on" : "verify";
}

// THE UNWRITTEN MATRICES (RsNpcModel.h, sturdy-bassoon#342). Setting anything zeroes the interpreter's counts.
int32_t MtxCommand(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 3 && args[1] == "room") {
        char* end = nullptr;
        const long slots = args[2] == "default" ? 0 : strtol(args[2].c_str(), &end, 10);
        if (end != nullptr && (end == args[2].c_str() || *end != '\0' || slots < 1)) {
            Addf(lines, "op=mtx result=error error=bad_value");
            return 1;
        }
        FrameInterpolation_SetPaletteRoom((uint32_t)slots);
        Fast::gMtxRunStats = {};
    } else if (args.size() == 2) {
        if (args[1] == "on") {
            gRsNpcMtx = RS_NPC_MTX_ON;
        } else if (args[1] == "off") {
            gRsNpcMtx = RS_NPC_MTX_OFF;
        } else if (args[1] == "verify") {
            gRsNpcMtx = RS_NPC_MTX_VERIFY;
        } else {
            Addf(lines, "op=mtx result=error error=bad_value");
            return 1;
        }
        Fast::gMtxRunStats = {};
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    FrameInterpolationPaletteStats p;
    FrameInterpolation_GetPaletteStats(&p);
    const Fast::MtxRunStats& s = Fast::gMtxRunStats;
    Addf(lines,
         "op=mtx result=ok mtx=%s bodies=%u slots=%u unwritten=%u arena=%u room=%u derived=%llu missing=%llu "
         "verified=%llu bad=%llu",
         MtxName(), p.runs, p.slots, p.unwritten, p.runs - p.unwritten, p.room, (unsigned long long)s.derived,
         (unsigned long long)s.missing, (unsigned long long)s.verified, (unsigned long long)s.bad);
    return 0;
}

// THE SKIN (sturdy-bassoon#335; #331 option 1): "" off, "all" (the default), or text a limb list's path must hold.
std::string sSkin = "all";

int32_t SkinCommand(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        // `on` is `all`: the word every other on/off switch here takes (sturdy-bassoon#335).
        sSkin = args[1] == "off" ? std::string() : args[1] == "on" ? std::string("all") : args[1];
        Fast::StaticBakeForgetSkinned(); // the next draws offer their lists again, under the new setting
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    const Fast::StaticBakeSkinStats st = Fast::StaticBakeGetSkinStats();
    Addf(lines, "op=skin result=ok skin=%s bake=%s lists=%u baked=%u rejected=%u replays=%llu no_palette=%llu short=%llu lights=%llu upload_failed=%llu uploads=%llu reason=\"%s\"",
         sSkin.empty() ? "off" : sSkin.c_str(), Fast::StaticBakeIsEnabled() ? "on" : "off", st.registered, st.baked,
         st.rejected, (unsigned long long)st.replays, (unsigned long long)st.noPalette, (unsigned long long)st.shortPalette, (unsigned long long)st.lights,
         (unsigned long long)st.uploadFailed, (unsigned long long)st.uploads,
         st.rejectReason != nullptr ? st.rejectReason : "");
    return 0;
}

// THE POSE-BLEND TEST (frame_interpolation.h, sturdy-bassoon#335): two poses <seconds> apart on alternate ticks, every
// frame drawn at blend <t> between them.
int32_t BlendTest(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2 && args[1] == "off") {
        FrameInterpolation_SetBlendTest(0.0f, -1.0f);
    } else if (args.size() == 3) {
        char* end1 = nullptr;
        char* end2 = nullptr;
        const double shift = std::strtod(args[1].c_str(), &end1);
        const double t = std::strtod(args[2].c_str(), &end2);
        if (*end1 != '\0' || *end2 != '\0' || !(shift > 0.0 && shift <= 10.0) || !(t >= 0.0 && t <= 1.0)) {
            Addf(lines, "op=blendtest result=error error=bad_value");
            return 1;
        }
        FrameInterpolation_SetBlendTest((f32)shift, (f32)t);
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=blendtest result=ok on=%d t=%.3f", FrameInterpolation_BlendTestOn() ? 1 : 0,
         FrameInterpolation_BlendTestT());
    return 0;
}

int32_t Play(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() != 3) {
        lines.push_back(kUsage);
        return 1;
    }
    if (gPlayState == nullptr) {
        Addf(lines, "op=status result=error error=no_scene");
        return 1;
    }
    const std::vector<RsNpcModel*> npcs = Npcs();
    const std::string& name = args[2];
    int count = 0;
    if (args[1] == "all") {
        for (RsNpcModel* npc : npcs) {
            count += RsNpcModel_Play(npc, name.c_str());
        }
    } else {
        char* end = nullptr;
        const long idx = strtol(args[1].c_str(), &end, 10);
        if (end == args[1].c_str() || *end != '\0' || idx < 0 || idx >= (long)npcs.size()) {
            Addf(lines, "op=play result=error error=bad_index");
            return 1;
        }
        count = RsNpcModel_Play(npcs[idx], name.c_str());
    }
    if (count == 0) {
        Addf(lines, "op=play result=error error=no_sequence");
        return 1;
    }
    // The name is one the NPC has, so one of RsNpcModel.c's fixed words: safe to print.
    Addf(lines, "op=play result=ok name=%s count=%d", name.c_str(), count);
    return 0;
}

} // namespace

int32_t RsNpcModelConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.empty()) {
        lines.push_back(kUsage);
        return 1;
    }
    if (args[0] == "status" && args.size() == 1) {
        return Status(lines);
    }
    if (args[0] == "blend") {
        return Blend(args, lines);
    }
    if (args[0] == "fade") {
        return Fade(args, lines);
    }
    if (args[0] == "play") {
        return Play(args, lines);
    }
    if (args[0] == "palette") {
        return Palette(args, lines);
    }
    if (args[0] == "skin") {
        return SkinCommand(args, lines);
    }
    if (args[0] == "mtx") {
        return MtxCommand(args, lines);
    }
    if (args[0] == "blendtest") {
        return BlendTest(args, lines);
    }
    lines.push_back(kUsage);
    return 1;
}

namespace {

const ConsoleSink::Command rsNpcCommand(
    "rsnpc", RsNpcModelConsole_Run,
    "RS NPCs (sturdy-bassoon#321, #314): " RS_NPC_GRAMMAR ". status lists the RS NPC models in the scene: each one's "
    "route, its own motion (its limb list's blend, or RS's frame steps), what it draws now and the sequences it has; "
    "blend overrides every limb NPC's (on: all blend, off: none does, default: each its own); fade sets the "
    "cross-fade between sequences; play starts one; palette picks how limb matrices reach frame interpolation "
    "(on: one item an NPC, off: one recorded matrix a slot); skin picks which limb lists are baked once and skinned "
    "in the vertex stage (#335: all, the default; off; or the lists whose path holds <text>; needs palette on); mtx says "
    "whether limb matrices are left out of the display-list arena (#342: on, the default; off writes them there; "
    "verify checks each one worked out; room shrinks how many a tick may leave out). Not "
    "saved: a look, not a setting.",
    { { "status|blend|fade|play|palette|skin|blendtest|mtx", Ship::ArgumentType::TEXT },
      { "on|off|default|verify|room|<seconds>|<idx|all>|<text>", Ship::ArgumentType::TEXT, true },
      { "name|t|slots", Ship::ArgumentType::TEXT, true } });

// The dev console's hint tree for the command (sturdy-bassoon#292).
const ConsoleSink::Hints rsNpcHints("rsnpc", R"(
status                  the RS NPC models here and how each one moves
blend                   override how every limb NPC moves (not saved)
  on                    every one blends between RS frames
  off                   every one plays RS's own frame steps
  default               each follows its own limb list
fade                    the cross-fade between sequences (not saved)
  <seconds>             0 to 5, 0 is off
  default               back to 0.25 s
play                    start a sequence
  all                   on every NPC that has it
  <idx>                 on one, by status's idx
palette                 how limb matrices reach frame interpolation (not saved)
  on                    one item an NPC, blended as it is drawn
  off                   one recorded matrix a slot, the old route
skin                    which limb NPCs are skinned on the GPU (#335; not saved)
  off                   every limb NPC interpreted
  all                   every limb list baked and skinned in the vertex stage (default)
  on                    the same as all
  <text>                only the lists whose path holds it
blendtest               the pose-blend test: on or off, and its blend (#335)
  <seconds> <t>         the poses that far apart, drawn at blend t (0..1)
  off                   back to normal
mtx                     limb matrices left out of the arena, and its counts (#342; not saved)
  on                    not written: worked out from the pose when one is read (default)
  off                   every one written to the arena, the old way
  verify                also written aside, and compared when one is read: bad= must stay 0
  room                  how many matrices a tick may leave out, the rest go to the arena
    <slots>             a smaller room, for a test
    default             its own size
)");

} // namespace

// THE SKIN (RsNpcModel.h).
extern "C" void RsNpcModel_SkinOffer(const char* listPath, const void* opa, const void* xlu) {
    if (sSkin.empty() || (sSkin != "all" && strstr(listPath, sSkin.c_str()) == nullptr)) {
        return;
    }
    Fast::StaticBakeRegisterSkinned(opa); // a pointer already registered costs a lookup
    Fast::StaticBakeRegisterSkinned(xlu);
}

extern "C" s32 RsNpcModel_SkinOn(void) {
    return sSkin.empty() ? 0 : 1;
}

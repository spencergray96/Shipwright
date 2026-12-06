#include "RsNpcModelConsole.h"

#include <cmath>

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

namespace {

using ConsoleSink::Addf;

#define RS_NPC_GRAMMAR "status | blend [on|off|default]"

const char* kUsage = "op=usage result=error usage=\"rsnpc " RS_NPC_GRAMMAR "\"";

const char* OverrideName() {
    return gRsNpcLimbBlendOverride < 0 ? "default" : gRsNpcLimbBlendOverride ? "on" : "off";
}

const char* MotionName(s32 blends) {
    return blends ? "blend" : "steps";
}

// The limb NPCs in the scene, OLDEST FIRST (a new actor goes at the head of its list, RsBoatConsole's Boats()).
std::vector<RsNpcModel*> LimbNpcs() {
    std::vector<RsNpcModel*> npcs;
    const s16 id = (s16)ActorDB::Instance->RetrieveId("Rs_NpcModel");
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_PROP].head; a != nullptr; a = a->next) {
        RsNpcModel* npc = reinterpret_cast<RsNpcModel*>(a);
        if (a->id == id && a->update != nullptr && npc->limbs != 0) {
            npcs.insert(npcs.begin(), npc);
        }
    }
    return npcs;
}

int32_t Status(std::vector<std::string>& lines) {
    if (gPlayState == nullptr) {
        Addf(lines, "op=status result=error error=no_scene");
        return 1;
    }
    const std::vector<RsNpcModel*> npcs = LimbNpcs();
    for (size_t i = 0; i < npcs.size(); i++) {
        const RsNpcModel* npc = npcs[i];
        Addf(lines, "npc idx=%d id=%u own=%s draws=%s walking=%d x=%d z=%d", (int)i, (unsigned)(u16)npc->actor.params,
             MotionName(RsNpcModel_OwnBlends(npc)), MotionName(RsNpcModel_Blends(npc)), npc->walking,
             (int)lroundf(npc->actor.world.pos.x), (int)lroundf(npc->actor.world.pos.z));
    }
    Addf(lines, "op=status result=ok count=%d override=%s", (int)npcs.size(), OverrideName());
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
    lines.push_back(kUsage);
    return 1;
}

namespace {

const ConsoleSink::Command rsNpcCommand(
    "rsnpc", RsNpcModelConsole_Run,
    "RS NPCs on limbs (sturdy-bassoon#321): " RS_NPC_GRAMMAR ". status lists the limb NPCs in the scene, each with "
    "its own motion (its limb list's blend, or RS's frame steps) and what it draws now; blend overrides every NPC's "
    "(on: all blend, off: none does, default: each its own). Not saved: a look, not a setting.",
    { { "status|blend", Ship::ArgumentType::TEXT }, { "on|off|default", Ship::ArgumentType::TEXT, true } });

// The dev console's hint tree for the command (sturdy-bassoon#292).
const ConsoleSink::Hints rsNpcHints("rsnpc", R"(
status                  the limb NPCs here and how each one moves
blend                   override how every limb NPC moves (not saved)
  on                    every one blends between RS frames
  off                   every one plays RS's own frame steps
  default               each follows its own limb list
)");

} // namespace

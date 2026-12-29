#include "RsBoatConsole.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/debug/Console.h>

#include "RsBoat.h"
#include "RsBoatHud.h"
#include "RsVehicleMinimap.h"
#include "soh/ActorDB.h"
#include "soh/Enhancements/rs/boats/RsBoatDock.h"
#include "soh/frame_interpolation_watch.h"
#include "soh/Enhancements/rs/boats/RsBoatHazard.h"
#include "soh/Enhancements/rs/boats/RsBoatHealth.h"
#include "soh/Enhancements/rs/boats/RsBoatFitConsole.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"

extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"

extern PlayState* gPlayState;
}

// The soft-sprite table's size, read by z_play.c at each scene load (sturdy-bassoon#268); unset is its default.
#define CVAR_RS_EFFECT_SLOTS CVAR_ENHANCEMENT("RsEffectSlots")

namespace {

using ConsoleSink::Addf;

// The subcommand grammar, once: the usage line and the console's help text both print it.
#define RS_BOAT_GRAMMAR                                                                                         \
    "list | spawn [<x> <z> [<yaw>]] | probe <x> <z> | water <x0> <z0> <x1> <z1> <y> | water clear | "            \
    "board [<idx>] | helm on|off [<idx>] | drive <throttle> <turn> <ticks> | lakehylia [on|off] | "             \
    "lakelevel [full|drained] | cam [on|off|default] | cam height|dist|ease <n> | hud [on|off] | "             \
    "climb [hop|hands] | kind [skiff|sloop|raft] | tune [default] | tune <knob> <value> | wake [default|reset] | "  \
    "wake slots [<n>|default] | "                                                                                   \
    "wake <knob> <value> | contact [<idx>] | still [on|off] | smoothfloat [on|off] | smoothrock [on|off] | sway [reset] | shade [reset|dump] | footing [reset [<actor>]] | cull [on|off] | catcher [idle|active [<kind>]] | "      "fade <0-255>|off [both|depth|colour] | sinkfade [on|off] | copies [<n> [<dx> <dz>]|off] | "                                                     "shadow [feet|circle|draped|default|reset] | "                                                                      "shadow size <n> | shadow anchor [auto|hull|link] | shadow trace | clear | " RS_BOAT_FIT_GRAMMAR " | "             RS_BOAT_DOCK_GRAMMAR     " | " RS_BOAT_HEALTH_GRAMMAR " | " RS_BOAT_HAZARD_GRAMMAR

const char* kUsage = "op=usage result=error usage=\"boat " RS_BOAT_GRAMMAR "\"";

// Where Lake Hylia's boat waits: in the deepest part of the lake, the pond the drained lake keeps (x -1750..0,
// z 5500..7000, up to 400 deep), so it is on open water at both levels, bow to the pond's north bank. Read off
// `boat probe` in the #256 runs. The lake's main waterbox is NOT water when drained: it is lowered under the
// lakebed, and a boat put down at the first spot tried (-1080, 4450) sat on it, under the map.
constexpr float kLakeHyliaX = -875.0f;
constexpr float kLakeHyliaZ = 6000.0f;
constexpr int16_t kLakeHyliaYaw = (int16_t)0x8000;

// The test waterbox's corners and surface must stay inside a WaterBox's s16 fields, lengths included.
constexpr float kWaterLimit = 16000.0f;

// The live boats, OLDEST FIRST. Actor_AddToCategory puts a new actor at the head of its list, so walking the
// list gives newest first and every spawn would renumber the others. A killed boat (update cleared, still
// listed until the end of the tick) is skipped, so `clear` then `list` reads empty at once.
std::vector<RsBoat*> Boats() {
    std::vector<RsBoat*> boats;
    for (Actor* a = gPlayState->actorCtx.actorLists[ACTORCAT_BG].head; a != nullptr; a = a->next) {
        if (a->id == ACTOR_RS_BOAT && a->update != nullptr) {
            boats.insert(boats.begin(), reinterpret_cast<RsBoat*>(a));
        }
    }
    return boats;
}

bool ParseFloat(const std::string& s, float* out) {
    char* end = nullptr;
    *out = strtof(s.c_str(), &end);
    return end != s.c_str() && *end == '\0' && std::isfinite(*out);
}

bool ParseInt(const std::string& s, long* out) {
    char* end = nullptr;
    *out = strtol(s.c_str(), &end, 0);
    return end != s.c_str() && *end == '\0';
}

// The kind `boat kind` last picked (RsBoatKindId), which Lake Hylia's boat and `spawn` put down.
s32 CurrentKind() {
    return CLAMP(CVarGetInteger(CVAR_RS_BOAT_KIND, RS_BOAT_KIND_SKIFF), 0, RS_BOAT_KIND_COUNT - 1);
}

// Spawns one at (x, z) on the water's surface there, room -1 so a room change in a multi-room scene keeps it. On
// nullptr, `why` (when given) names the first check that failed: no_water, dyna_pool or spawn_failed.
RsBoat* SpawnAt(float x, float z, int16_t yaw, const char** why = nullptr) {
    float y = GET_PLAYER(gPlayState)->actor.world.pos.y;
    if (!RsBoat_SurfaceAt(gPlayState, x, z, &y, nullptr)) {
        if (why != nullptr) {
            *why = "no_water";
        }
        return nullptr;
    }
    // Two sloops overflowed the old pools (ENGINE_BUDGETS.md): a spawn they cannot take is refused, never asserted.
    if (!RsBoatDock_SpawnFits(CurrentKind())) {
        if (why != nullptr) {
            *why = "dyna_pool";
        }
        return nullptr;
    }
    // The params are the kind: a fixture, not the player's own boat (RS_BOAT_PARAM_OWNED).
    Actor* a = Actor_Spawn(&gPlayState->actorCtx, gPlayState, ACTOR_RS_BOAT, x, y, z, 0, yaw, 0, (s16)CurrentKind());
    if (a != nullptr) {
        a->room = -1;
    } else if (why != nullptr) {
        *why = "spawn_failed";
    }
    return reinterpret_cast<RsBoat*>(a);
}

int32_t List(std::vector<std::string>& lines) {
    const Player* player = GET_PLAYER(gPlayState);
    const std::vector<RsBoat*> boats = Boats();
    for (size_t idx = 0; idx < boats.size(); idx++) {
        const RsBoat* boat = boats[idx];
        const Actor* a = &boat->dyna.actor;
        Vec3f helm;
        char facilities[96];
        char poses[96];
        char parts[96];
        RsBoat_HelmPos(boat, &helm);
        RsBoat_FacilityNames(boat->kind, facilities, sizeof(facilities));
        RsBoat_FacilityPoses(boat, poses, sizeof(poses));
        RsBoat_FacilityParts(boat, parts, sizeof(parts));
        Addf(lines,
             "boat idx=%d kind=%s x=%d y=%d z=%d yaw=%d speed=%d top=%d throttle=%d tiller=%d rudder=%d helm=%d on_water=%d "
             "surface=%d blocked=%s blocks=%d touch=%s touches=%d lift=%d floor_low=%d link_on=%d helm_dist=%d "
             "cam=%d map_arrow=%s wake_rings=%d wake_held=%d facilities=%s facility_polys=%d owned=%d cull=%d drawn=%d "
             "reach=%d facility_poses=%s facility_parts=%s catcher=%s",
             (int)idx, RsBoat_KindName(boat->kind), (int)lroundf(a->world.pos.x), (int)lroundf(a->world.pos.y),
             (int)lroundf(a->world.pos.z), (int)(u16)a->shape.rot.y, (int)lroundf(boat->speed * 100.0f),
             (int)lroundf(RsBoat_TopSpeed(boat) * 100.0f),
             (int)lroundf(boat->throttle * 100.0f), (int)lroundf(boat->tiller * 100.0f),
             (int)lroundf(boat->rudder * 100.0f), boat->helm,
             boat->onWater, (int)lroundf(boat->surfaceY), RsBoat_BlockName(boat->blocked), boat->blockCount,
             RsBoat_BlockName(boat->touch), boat->touchCount, (int)lroundf(boat->lift * 100.0f),
             (int)lroundf(boat->floorLow * 100.0f), RsBoat_LinkOnDeck(boat, player) ? 1 : 0,
             (int)lroundf(Math_Vec3f_DistXZ(&helm, (Vec3f*)&player->actor.world.pos)),
             boat->cam.subCamId != SUBCAM_NONE ? 1 : 0, RsVehicleMinimap_ArrowName(RsVehicleMinimap_Arrow(a)),
             boat->wakeRings, boat->wakeHeld, facilities, RsBoat_FacilityPolyCount(boat->kind), boat->owned,
             RsBoat_CullApplies(boat) ? 1 : 0, RsBoat_Drawn(boat) ? 1 : 0,
             (int)lroundf(RsBoat_KindReach(boat->kind)), poses, parts,
             RsBoat_CatcherActive(boat->kind) ? "active" : "idle");
    }
    Addf(lines,
         "op=list result=ok count=%d link_x=%d link_y=%d link_z=%d link_yaw=%d link_floor_bg=%d "
         "link_input_disabled=%d link_swimming=%d link_can_take_helm=%d tiller_in_reach=%d link_focus_boat=%d "
         "a_label_check=%d a_label=%d link_ledge=%d/%d/%d link_lin=%d drive_ticks=%d hud=%s",
         (int)boats.size(), (int)lroundf(player->actor.world.pos.x), (int)lroundf(player->actor.world.pos.y),
         (int)lroundf(player->actor.world.pos.z), (int)(u16)player->actor.shape.rot.y, (int)player->actor.floorBgId,
         (player->stateFlags1 & PLAYER_STATE1_INPUT_DISABLED) ? 1 : 0,
         (player->stateFlags1 & PLAYER_STATE1_IN_WATER) ? 1 : 0, RsSteer_LinkCanTake(player) ? 1 : 0,
         RsBoat_TillerInReach(gPlayState) ? 1 : 0,
         (player->focusActor != nullptr && player->focusActor->id == ACTOR_RS_BOAT) ? 1 : 0,
         gPlayState->interfaceCtx.unk_1F0 == DO_ACTION_CHECK ? 1 : 0, (int)gPlayState->interfaceCtx.unk_1F0,
         (int)player->ledgeClimbType, (int)player->ledgeClimbDelayTimer, (int)lroundf(player->yDistToLedge),
         (int)lroundf(player->linearVelocity * 100.0f), gRsBoatDrive.ticks,
         RsBoatHud_ShownName(RsBoatHud_Shown()));
    return 0;
}

int32_t Spawn(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const Player* player = GET_PLAYER(gPlayState);
    float x;
    float z;
    int16_t yaw = player->actor.shape.rot.y;

    if (args.size() == 1) {
        x = player->actor.world.pos.x + Math_SinS(yaw) * 220.0f;
        z = player->actor.world.pos.z + Math_CosS(yaw) * 220.0f;
    } else if (args.size() == 3 || args.size() == 4) {
        long y = yaw;
        if (!ParseFloat(args[1], &x) || !ParseFloat(args[2], &z) || (args.size() == 4 && !ParseInt(args[3], &y))) {
            Addf(lines, "op=spawn result=error error=bad_value");
            return 1;
        }
        yaw = (int16_t)y;
    } else {
        lines.push_back(kUsage);
        return 1;
    }
    const char* why = "spawn_failed";
    RsBoat* boat = SpawnAt(x, z, yaw, &why);
    if (boat == nullptr) {
        Addf(lines, "op=spawn result=error error=%s x=%d z=%d", why, (int)lroundf(x), (int)lroundf(z));
        return 1;
    }
    const Actor* a = &boat->dyna.actor;
    // The newest boat is the last index (Boats() is oldest first).
    Addf(lines, "op=spawn result=ok idx=%d x=%d y=%d z=%d yaw=%d", (int)Boats().size() - 1,
         (int)lroundf(a->world.pos.x), (int)lroundf(a->world.pos.y), (int)lroundf(a->world.pos.z),
         (int)(u16)a->shape.rot.y);
    return 0;
}

// The optional trailing boat index, default 0 (the oldest). Writes the error line itself.
RsBoat* PickBoat(const std::vector<std::string>& args, size_t at, const char* op, std::vector<std::string>& lines) {
    long idx = 0;
    if (args.size() > at && !ParseInt(args[at], &idx)) {
        Addf(lines, "op=%s result=error error=bad_value", op);
        return nullptr;
    }
    const std::vector<RsBoat*> boats = Boats();
    if (idx < 0 || idx >= (long)boats.size()) {
        Addf(lines, "op=%s result=error error=no_boat idx=%ld count=%d", op, idx, (int)boats.size());
        return nullptr;
    }
    return boats[(size_t)idx];
}

// What a boat would read at (x, z): the waterbox surface, and the floor under it. Every boat's collision
// counts, so probe away from them. For finding a shore or a spawn spot.
int32_t Probe(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    float x;
    float z;
    if (args.size() != 3 || !ParseFloat(args[1], &x) || !ParseFloat(args[2], &z)) {
        Addf(lines, "op=probe result=error error=bad_value usage=\"probe <x> <z>\"");
        return 1;
    }
    float surface = GET_PLAYER(gPlayState)->actor.world.pos.y;
    const bool water = RsBoat_SurfaceAt(gPlayState, x, z, &surface, nullptr) != 0;
    Vec3f from = { x, surface + RS_BOAT_DECK_Y + RS_BOAT_HEADROOM, z }; // where the boat's own shore test starts
    CollisionPoly* poly = nullptr;
    s32 bgId = BGCHECK_SCENE;
    const float floorY = BgCheck_EntityRaycastFloor3(&gPlayState->colCtx, &poly, &bgId, &from);
    Addf(lines, "op=probe result=ok x=%d z=%d water=%d surface=%d floor=%d depth=%d", (int)lroundf(x),
         (int)lroundf(z), water ? 1 : 0, water ? (int)lroundf(surface) : 0, (int)lroundf(floorY),
         water ? (int)lroundf(surface - floorY) : 0);
    return 0;
}

int32_t Board(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    RsBoat* boat = PickBoat(args, 1, "board", lines);
    if (boat == nullptr) {
        return 1;
    }
    Player* player = GET_PLAYER(gPlayState);
    // A little above the deck: the next tick's floor check lands him on it.
    RsBoat_StandAtHelm(boat, player, 5.0f);
    player->actor.velocity.y = 0.0f;
    Addf(lines, "op=board result=ok x=%d y=%d z=%d", (int)lroundf(player->actor.world.pos.x),
         (int)lroundf(player->actor.world.pos.y), (int)lroundf(player->actor.world.pos.z));
    return 0;
}

int32_t Helm(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() < 2 || (args[1] != "on" && args[1] != "off")) {
        lines.push_back(kUsage);
        return 1;
    }
    RsBoat* boat = PickBoat(args, 2, "helm", lines);
    if (boat == nullptr) {
        return 1;
    }
    if (!RsBoat_SetHelm(boat, gPlayState, args[1] == "on" ? 1 : 0)) {
        Addf(lines, "op=helm result=error error=not_aboard");
        return 1;
    }
    Addf(lines, "op=helm result=ok helm=%d", boat->helm);
    return 0;
}

int32_t Drive(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    float throttle;
    float turn;
    long ticks;
    if (args.size() != 4 || !ParseFloat(args[1], &throttle) || !ParseFloat(args[2], &turn) ||
        !ParseInt(args[3], &ticks) || throttle < -1.0f || throttle > 1.0f || turn < -1.0f || turn > 1.0f ||
        ticks < 0 || ticks > 1200) {
        Addf(lines, "op=drive result=error error=bad_value "
                    "usage=\"drive <throttle -1..1> <turn -1..1> <ticks 0..1200>\"");
        return 1;
    }
    gRsBoatDrive.throttle = throttle;
    gRsBoatDrive.turn = turn;
    gRsBoatDrive.ticks = (int32_t)ticks;
    Addf(lines, "op=drive result=ok throttle=%d turn=%d ticks=%ld", (int)lroundf(throttle * 100.0f),
         (int)lroundf(turn * 100.0f), ticks);
    return 0;
}

int32_t LakeHylia(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] != "on" && args[1] != "off") {
            lines.push_back(kUsage);
            return 1;
        }
        CVarSetInteger(CVAR_RS_BOAT_LAKE_HYLIA, args[1] == "on" ? 1 : 0);
        CVarSave();
    }
    Addf(lines, "op=lakehylia result=ok setting=%s", CVarGetInteger(CVAR_RS_BOAT_LAKE_HYLIA, 1) ? "on" : "off");
    return 0;
}

// Lake Hylia's water level is one event flag, EVENTCHKINF_RAISED_LAKE_HYLIA_WATER, which the Water Temple's
// ending sets. Adult Link without it gets the drained lake (z_scene_table.c, Bg_Spot06_Objects); a child always
// gets the full one. The flag is read when the scene loads, so a change shows on the next entry. It lives in the
// save, so `agenttest save <n>` keeps it.
int32_t LakeLevel(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] == "full") {
            Flags_SetEventChkInf(EVENTCHKINF_RAISED_LAKE_HYLIA_WATER);
        } else if (args[1] == "drained") {
            Flags_UnsetEventChkInf(EVENTCHKINF_RAISED_LAKE_HYLIA_WATER);
        } else {
            lines.push_back(kUsage);
            return 1;
        }
    }
    Addf(lines, "op=lakelevel result=ok raised=%d adult=%d in_lake=%d",
         Flags_GetEventChkInf(EVENTCHKINF_RAISED_LAKE_HYLIA_WATER) ? 1 : 0, LINK_IS_ADULT ? 1 : 0,
         gPlayState->sceneNum == SCENE_LAKE_HYLIA ? 1 : 0);
    return 0;
}

// The steering camera's settings, saved: on/off, and the eye's height over the deck, its distance behind Link and
// how fast it eases. A boat at the helm reads them every tick, so a change shows at once.
int32_t Cam(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    struct Knob {
        const char* name;
        const char* cvar;
        int32_t def;
        int32_t min;
        int32_t max;
    };
    const Knob knobs[] = {
        { "height", CVAR_RS_BOAT_CAM_HEIGHT, RS_BOAT_CAM_HEIGHT_DEFAULT, RS_BOAT_CAM_HEIGHT_MIN,
          RS_BOAT_CAM_HEIGHT_MAX },
        { "dist", CVAR_RS_BOAT_CAM_DIST, RS_BOAT_CAM_DIST_DEFAULT, RS_BOAT_CAM_DIST_MIN, RS_BOAT_CAM_DIST_MAX },
        { "ease", CVAR_RS_BOAT_CAM_EASE, RS_BOAT_CAM_EASE_DEFAULT, RS_BOAT_CAM_EASE_MIN, RS_BOAT_CAM_EASE_MAX },
    };
    if (args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_BOAT_CAM, args[1] == "on" ? 1 : 0);
        CVarSave();
    } else if (args.size() == 2 && args[1] == "default") {
        CVarClear(CVAR_RS_BOAT_CAM);
        for (const Knob& k : knobs) {
            CVarClear(k.cvar);
        }
        CVarSave();
    } else if (args.size() == 3) {
        const Knob* knob = nullptr;
        for (const Knob& k : knobs) {
            if (args[1] == k.name) {
                knob = &k;
            }
        }
        long value = 0;
        if (knob == nullptr || !ParseInt(args[2], &value) || value < knob->min || value > knob->max) {
            Addf(lines, "op=cam result=error error=bad_value height=%d..%d dist=%d..%d ease=%d..%d",
                 RS_BOAT_CAM_HEIGHT_MIN, RS_BOAT_CAM_HEIGHT_MAX, RS_BOAT_CAM_DIST_MIN, RS_BOAT_CAM_DIST_MAX,
                 RS_BOAT_CAM_EASE_MIN, RS_BOAT_CAM_EASE_MAX);
            return 1;
        }
        CVarSetInteger(knob->cvar, (int32_t)value);
        CVarSave();
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=cam result=ok cam=%s height=%d dist=%d ease=%d",
         CVarGetInteger(CVAR_RS_BOAT_CAM, 1) ? "on" : "off",
         CVarGetInteger(CVAR_RS_BOAT_CAM_HEIGHT, RS_BOAT_CAM_HEIGHT_DEFAULT),
         CVarGetInteger(CVAR_RS_BOAT_CAM_DIST, RS_BOAT_CAM_DIST_DEFAULT),
         CVarGetInteger(CVAR_RS_BOAT_CAM_EASE, RS_BOAT_CAM_EASE_DEFAULT));
    return 0;
}

int32_t Hud(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] != "on" && args[1] != "off") {
            lines.push_back(kUsage);
            return 1;
        }
        CVarSetInteger(CVAR_RS_BOAT_HUD, args[1] == "on" ? 1 : 0);
        CVarSave();
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=hud result=ok hud=%s shown=%s", CVarGetInteger(CVAR_RS_BOAT_HUD, 1) ? "on" : "off",
         RsBoatHud_ShownName(RsBoatHud_Shown()));
    return 0;
}

// Holds every boat level and at its float height, no bob and no rock (not saved: a test aid, #262), so a line test
// or a capture against the hull meets it where its boat-space numbers say.
// A test aid's on|off switch, not saved: `<op> on|off` sets it, `<op>` reads it. `op=<op> result=ok <op>=on|off`.
int32_t OnOff(const char* op, s32* flag, const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] != "on" && args[1] != "off") {
            lines.push_back(kUsage);
            return 1;
        }
        *flag = args[1] == "on" ? 1 : 0;
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=%s result=ok %s=%s", op, op, *flag ? "on" : "off");
    return 0;
}

int32_t Still(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    return OnOff("still", &gRsBoatStill, args, lines);
}

// `boat smoothfloat [on|off]`: each boat floats at one constant height, its bob and rock smooth waves (on, the
// default), or the older lift that switches on near the water (off): RsBoat.h.
int32_t SmoothFloat(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    return OnOff("smoothfloat", &gRsBoatSmoothFloat, args, lines);
}

// `boat smoothrock [on|off]`: a boat's drawing turned by exact sines (on, the default) or the engine's table: RsBoat.h.
int32_t SmoothRock(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    return OnOff("smoothrock", &gRsBoatSmoothRock, args, lines);
}

// `boat sway [reset]`: how the last drawn boat's bow rose and fell with its pitch, over the frames actually drawn, the
// in-between ones included. Lengths in thousandths of a unit.
int32_t Sway(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() > 2 || (args.size() == 2 && args[1] != "reset")) {
        lines.push_back(kUsage);
        return 1;
    }
    if (args.size() == 2) {
        FrameInterpolation_WatchReset();
    }
    FrameInterpolationWatch w;
    FrameInterpolation_WatchGet(&w);
    Addf(lines, "op=sway result=ok smoothrock=%s frames=%d still=%d levels=%d max_step=%d range=%d",
         gRsBoatSmoothRock ? "on" : "off", (int)w.frames, (int)w.still, (int)w.levels,
         (int)lroundf(w.maxStep * 1000.0f), (int)lroundf(w.range * 1000.0f));
    return 0;
}

// The light on a face of model-space normal `n`, as the interpreter sums it but not rounded: green, 0..255.
float ShadeOf(const FrameInterpolationShade& tilt, const FrameInterpolationShade& light, const float n[3]) {
    float w[3] = {};
    for (int c = 0; c < 3; c++) {
        w[c] = n[0] * tilt.axes[0][c] + n[1] * tilt.axes[1][c] + n[2] * tilt.axes[2][c];
    }
    const float len = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    float sum = light.ambient[1];
    for (int i = 0; i < light.numLights; i++) {
        const float* d = light.lights[i].dir;
        const float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len > 0.0f && dl > 0.0f) {
            sum += fmaxf(0.0f, (w[0] * d[0] + w[1] * d[1] + w[2] * d[2]) / (len * dl)) * light.lights[i].color[1];
        }
    }
    return fminf(sum, 255.0f);
}

// `boat shade [reset|dump]` (sturdy-bassoon#360): the light on the last drawn boat's hull over the frames actually
// drawn, on faces pointing 26 ways. Each frame's change splits in two: the lights held and the tilt moved (tilt_), and
// the tilt held and the lights moved (light_). Hundredths of a shade level, of 255. `reset` starts it.
int32_t Shade(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() > 2 || (args.size() == 2 && args[1] != "reset" && args[1] != "dump")) {
        lines.push_back(kUsage);
        return 1;
    }
    if (args.size() == 2 && args[1] == "reset") {
        FrameInterpolation_WatchShadeReset();
    }
    std::vector<FrameInterpolationShade> f(FRAME_INTERPOLATION_SHADE_FRAMES);
    f.resize(FrameInterpolation_WatchShadeGet(f.data(), (int32_t)f.size()));
    int lightChanges = 0;
    int pointFrames = 0;
    float tiltStep = 0.0f;
    float lightStep = 0.0f;
    for (size_t i = 0; i < f.size(); i++) {
        pointFrames += f[i].numLights > 2 ? 1 : 0;
        if (i == 0) {
            continue;
        }
        const FrameInterpolationShade& was = f[i - 1];
        const FrameInterpolationShade& now = f[i];
        const bool changed = was.numLights != now.numLights ||
                             memcmp(was.ambient, now.ambient, sizeof(now.ambient)) != 0 ||
                             memcmp(was.lights, now.lights, sizeof(now.lights)) != 0;
        lightChanges += changed ? 1 : 0;
        for (int k = 0; k < 27; k++) {
            const float n[3] = { (float)(k % 3 - 1), (float)(k / 3 % 3 - 1), (float)(k / 9 - 1) };
            if (k == 13) {
                continue; // no direction
            }
            tiltStep = fmaxf(tiltStep, fabsf(ShadeOf(now, was, n) - ShadeOf(was, was, n)));
            if (changed) {
                lightStep = fmaxf(lightStep, fabsf(ShadeOf(now, now, n) - ShadeOf(now, was, n)));
            }
        }
    }
    if (args.size() == 2 && args[1] == "dump") {
        std::ofstream out("boat-shade.csv", std::ios::binary);
        out << "tick,xx,xy,xz,yx,yy,yz,zx,zy,zz,ar,ag,ab,n";
        for (int i = 0; i < FRAME_INTERPOLATION_SHADE_LIGHTS; i++) {
            out << ",r" << i << ",g" << i << ",b" << i << ",x" << i << ",y" << i << ",z" << i;
        }
        out << "\n";
        out.precision(9);
        for (const FrameInterpolationShade& s : f) {
            out << s.tick;
            for (int k = 0; k < 9; k++) {
                out << "," << s.axes[k / 3][k % 3];
            }
            out << "," << s.ambient[0] << "," << s.ambient[1] << "," << s.ambient[2] << "," << s.numLights;
            for (const FrameInterpolationShadeLight& l : s.lights) {
                out << "," << l.color[0] << "," << l.color[1] << "," << l.color[2] << "," << l.dir[0] << ","
                    << l.dir[1] << "," << l.dir[2];
            }
            out << "\n";
        }
        if (!out) {
            lines.push_back("op=shade result=error reason=write_failed");
            return 1;
        }
    }
    Addf(lines, "op=shade result=ok frames=%d ticks=%d light_changes=%d point_frames=%d tilt_step=%d light_step=%d",
         (int)f.size(), f.empty() ? 0 : (int)(f.back().tick - f.front().tick + 1), lightChanges, pointFrames,
         (int)lroundf(tiltStep * 100.0f), (int)lroundf(lightStep * 100.0f));
    return 0;
}

// `boat footing [reset [<actor>]]`: how far a rider has moved against the hull as drawn while he stands on it, since
// `reset`, which starts it: Link, or the first live copy of an actor (an ActorDB name). y is his height now, table_y
// what the engine's sine table would give, floor_y his circle shadow's. Lengths in thousandths of a unit.
int32_t Footing(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() > 3 || (args.size() >= 2 && args[1] != "reset")) {
        lines.push_back(kUsage);
        return 1;
    }
    if (args.size() >= 2) {
        const int actorId = args.size() == 3 ? ActorDB::Instance->RetrieveId(args[2]) : ACTOR_PLAYER;
        if (actorId < 0) {
            Addf(lines, "op=footing result=error error=unknown_actor");
            return 1;
        }
        gRsBoatFooting = {};
        gRsBoatFooting.on = 1;
        gRsBoatFooting.actorId = (int16_t)actorId;
    }
    const RsBoatFooting& f = gRsBoatFooting;
    auto range = [&f](int axis) { return (int)lroundf((f.hi[axis] - f.lo[axis]) * 1000.0f); };
    Addf(lines,
         "op=footing result=ok smoothrock=%s actor=%d ticks=%d x_range=%d y_range=%d z_range=%d table_y_range=%d "
         "floor_y_range=%d at=%d/%d/%d",
         gRsBoatSmoothRock ? "on" : "off", (int)f.actorId, (int)f.ticks, range(RS_BOAT_FOOTING_X),
         range(RS_BOAT_FOOTING_Y), range(RS_BOAT_FOOTING_Z), range(RS_BOAT_FOOTING_TABLE_Y),
         range(RS_BOAT_FOOTING_FLOOR_Y), (int)lroundf(f.lo[RS_BOAT_FOOTING_X]), (int)lroundf(f.lo[RS_BOAT_FOOTING_Y]),
         (int)lroundf(f.lo[RS_BOAT_FOOTING_Z]));
    return 0;
}

// Whether a boat nobody is aboard is left out of the draw while no part of it can be on screen (#293): on, the default,
// or off, every boat drawing every frame wherever it is, as before (an A/B for the agent loop).
int32_t Cull(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    return OnOff("cull", &gRsBoatCull, args, lines);
}

// `boat sinkfade [on|off]` (#284): a capsized boat's sink, through the bed (off, the default) or the first prototype's
// short drop that fades as it goes (on). Saved.
int32_t SinkFade(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] != "on" && args[1] != "off") {
            lines.push_back(kUsage);
            return 1;
        }
        CVarSetInteger(CVAR_RS_BOAT_SINK_FADE, args[1] == "on" ? 1 : 0);
        CVarSave();
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=sinkfade result=ok sinkfade=%s", CVarGetInteger(CVAR_RS_BOAT_SINK_FADE, 0) ? "on" : "off");
    return 0;
}

// `boat fade <0-255>|off [both|depth|colour]` (#284): every afloat boat drawn faded, as a sinking hull is, with both
// passes or one alone. A test aid for the fade's look, not saved.
int32_t Fade(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    static const char* const kPasses[] = { "both", "depth", "colour" };
    if (args.size() >= 2) {
        char* end = nullptr;
        const long amount = args[1] == "off" ? 0 : std::strtol(args[1].c_str(), &end, 10);
        int32_t passes = RS_BOAT_FADE_BOTH;
        if (args.size() == 3) {
            passes = args[2] == "both"     ? RS_BOAT_FADE_BOTH
                     : args[2] == "depth"  ? RS_BOAT_FADE_DEPTH
                     : args[2] == "colour" ? RS_BOAT_FADE_COLOUR
                                           : -1;
        }
        if ((args[1] != "off" && (end == args[1].c_str() || *end != '\0' || amount < 0 || amount > 255)) ||
            passes < 0 || args.size() > 3) {
            lines.push_back(kUsage);
            return 1;
        }
        gRsBoatFadeTest.amount = (s32)amount;
        gRsBoatFadeTest.passes = passes;
    }
    Addf(lines, "op=fade result=ok amount=%d passes=%s", (int)gRsBoatFadeTest.amount, kPasses[gRsBoatFadeTest.passes]);
    return 0;
}

// `boat copies [<n> [<dx> <dz>]]` (#338): each boat drawn n more times, dx dz world units apart, with no
// collision. A test aid for timing many boats in view, not saved; 0 or `off` takes them away.
int32_t Copies(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2 && args[1] == "off") {
        gRsBoatCopiesTest.count = 0;
    } else if (args.size() == 2 || args.size() == 4) {
        char* end = nullptr;
        const long n = std::strtol(args[1].c_str(), &end, 10);
        if (end == args[1].c_str() || *end != '\0' || n < 0 || n > 64) {
            lines.push_back(kUsage);
            return 1;
        }
        float d[2] = { gRsBoatCopiesTest.dx, gRsBoatCopiesTest.dz };
        for (size_t i = 0; args.size() == 4 && i < 2; i++) {
            char* dEnd = nullptr;
            d[i] = std::strtof(args[2 + i].c_str(), &dEnd);
            if (dEnd == args[2 + i].c_str() || *dEnd != '\0' || !std::isfinite(d[i])) {
                lines.push_back(kUsage);
                return 1;
            }
        }
        gRsBoatCopiesTest.count = (s32)n;
        gRsBoatCopiesTest.dx = d[0];
        gRsBoatCopiesTest.dz = d[1];
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=copies result=ok count=%d dx=%.1f dz=%.1f", (int)gRsBoatCopiesTest.count, gRsBoatCopiesTest.dx,
         gRsBoatCopiesTest.dz);
    return 0;
}

// How Link gets from the deck onto a rail (saved): the hands-on climb a prop and a covered bow get (the default, the
// owner's pick, #262), or the boat's hop. A boat reads it every tick.
int32_t Climb(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2) {
        if (args[1] != "hop" && args[1] != "hands") {
            lines.push_back(kUsage);
            return 1;
        }
        CVarSetInteger(CVAR_RS_BOAT_INTERIOR_CLIMB, args[1] == "hands" ? 1 : 0);
        CVarSave();
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    Addf(lines, "op=climb result=ok climb=%s", CVarGetInteger(CVAR_RS_BOAT_INTERIOR_CLIMB, RS_BOAT_INTERIOR_CLIMB_DEFAULT) ? "hands" : "hop");
    return 0;
}

// The shadows over a boat (#267, #363; saved): the mode, its size, and the draped shadows' last draws
// (RsVehicleShadowStats, RsVehicleShadowRiderStats).
int32_t Shadow(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    // in RsVehicleShadowMode order
    static const char* const kModes[] = { "feet", "circle", "draped" };
    static const char* const kAnchors[] = { "auto", "hull", "link" }; // in RsVehicleShadowAnchor order
    const int32_t kModeCount = (int32_t)(sizeof(kModes) / sizeof(kModes[0]));

    if (args.size() == 2 && args[1] == "trace") {
        for (int32_t k = 0; k < RS_VEHICLE_SHADOW_TRACE; k++) {
            const RsVehicleShadowTraceRow& r = gRsVehicleShadowTrace[(gRsVehicleShadowTraceNext + k) % RS_VEHICLE_SHADOW_TRACE];
            if (r.frame != 0) {
                Addf(lines,
                     "t=%u x=%.2f y=%.2f z=%.2f deck=%.2f under=%.2f str=%.1f speed=%.2f tris=%d climb=%d glide=%d",
                     r.frame, r.x, r.y, r.z, r.deck, r.under, r.strength, r.speed, (int)r.tris, (int)r.climbing,
                     (int)r.glide);
            }
        }
        return 0;
    } else if (args.size() == 3 && args[1] == "anchor" &&
               (args[2] == "auto" || args[2] == "hull" || args[2] == "link")) {
        CVarSetInteger(CVAR_RS_VEHICLE_SHADOW_ANCHOR, args[2] == "hull"   ? RS_VEHICLE_SHADOW_ANCHOR_HULL
                                                        : args[2] == "link" ? RS_VEHICLE_SHADOW_ANCHOR_LINK
                                                                            : RS_VEHICLE_SHADOW_ANCHOR_AUTO);
        CVarSave();
    } else if (args.size() == 2 && args[1] == "reset") {
        memset(gRsVehicleShadowTrace, 0, sizeof(gRsVehicleShadowTrace));
        RsVehicleShadow_StatsReset();
    } else if (args.size() == 2 && args[1] == "default") {
        CVarClear(CVAR_RS_VEHICLE_SHADOW);
        CVarClear(CVAR_RS_VEHICLE_SHADOW_SIZE);
        CVarClear(CVAR_RS_VEHICLE_SHADOW_ANCHOR);
        CVarSave();
    } else if (args.size() == 2) {
        int32_t mode = -1;

        for (int32_t m = 0; m < kModeCount; m++) {
            if (args[1] == kModes[m]) {
                mode = m;
            }
        }
        if (mode < 0) {
            lines.push_back(kUsage);
            return 1;
        }
        CVarSetInteger(CVAR_RS_VEHICLE_SHADOW, mode);
        CVarSave();
    } else if (args.size() == 3 && args[1] == "size") {
        char* end = nullptr;
        const long size = strtol(args[2].c_str(), &end, 10);

        if (end == args[2].c_str() || *end != '\0' || size < RS_VEHICLE_SHADOW_SIZE_MIN ||
            size > RS_VEHICLE_SHADOW_SIZE_MAX) {
            Addf(lines, "op=shadow result=error error=bad_value min=%d max=%d", RS_VEHICLE_SHADOW_SIZE_MIN,
                 RS_VEHICLE_SHADOW_SIZE_MAX);
            return 1;
        }
        CVarSetInteger(CVAR_RS_VEHICLE_SHADOW_SIZE, (int32_t)size);
        CVarSave();
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    const int32_t mode = CVarGetInteger(CVAR_RS_VEHICLE_SHADOW, RS_VEHICLE_SHADOW_DEFAULT);
    const RsVehicleShadowStats& s = gRsVehicleShadow;
    const RsVehicleShadowRiderStats& r = gRsVehicleShadowRiders;
    const int32_t age = (s.frame == 0 || gPlayState == nullptr) ? -1 : (int32_t)(gPlayState->state.frames - s.frame);
    Addf(lines,
         "op=shadow result=ok mode=%s size=%d age=%d kind=%s radius=%.1f feet_over=%.1f lit=%d faces=%d tris=%d "
         "drawn=%d held=%d lowest_drawn=%.1f anchor=%s glide=%d dropped=%d riders=%d rider_tris=%d rider_us=%d "
         "rider_radius=%.1f rider_feet_over=%.1f riders_refused=%d",
         (mode >= 0 && mode < kModeCount) ? kModes[mode] : "?",
         CVarGetInteger(CVAR_RS_VEHICLE_SHADOW_SIZE, RS_VEHICLE_SHADOW_SIZE_DEFAULT), (int)age,
         s.kind == RS_VEHICLE_SHADOW_KIND_BASKET ? "basket" : RsBoat_KindName(s.kind), s.radius, s.feetOver, (int)s.lit,
         (int)s.faces, (int)s.tris, (int)s.drawn, (int)s.held, s.lowestDrawn,
         kAnchors[CLAMP(CVarGetInteger(CVAR_RS_VEHICLE_SHADOW_ANCHOR, RS_VEHICLE_SHADOW_ANCHOR_AUTO), 0, 2)],
         (int)s.glide, (int)s.dropped, (int)r.drawn, (int)r.tris, (int)r.us, r.radius, r.feetOver, (int)r.refused);
    return 0;
}

// A table of saved float knobs (RsBoatTuneInfo): the handling's (`tune`) and the wake's (`wake`). A boat reads them
// every tick, so a change shows at once. `read` is the table's clamped getter.
struct KnobTable {
    const char* op;
    const RsBoatTuneInfo* knobs;
    int count;
    f32 (*read)(s32 knob);
};

std::string KnobValues(const KnobTable& table) {
    std::string line;
    for (int k = 0; k < table.count; k++) {
        char part[64];
        snprintf(part, sizeof(part), " %s=%g", table.knobs[k].name, (double)table.read(k));
        line += part;
    }
    return line;
}

// `<op>` reads the knobs, `<op> default` clears them, `<op> <knob> <value>` sets one. `extra` is appended to the
// result line (the wake's pool figures).
int32_t KnobCommand(const KnobTable& table, const std::vector<std::string>& args, std::vector<std::string>& lines,
                    const std::string& extra = "") {
    if (args.size() == 2 && args[1] == "default") {
        for (int k = 0; k < table.count; k++) {
            CVarClear(table.knobs[k].cvar);
        }
        CVarSave();
    } else if (args.size() == 3) {
        int knob = -1;
        for (int k = 0; k < table.count; k++) {
            if (args[1] == table.knobs[k].name) {
                knob = k;
            }
        }
        float value = 0.0f;
        if (knob < 0 || !ParseFloat(args[2], &value) || value < table.knobs[knob].min ||
            value > table.knobs[knob].max) {
            std::string ranges;
            for (int k = 0; k < table.count; k++) {
                char part[64];
                snprintf(part, sizeof(part), " %s=%g..%g", table.knobs[k].name, (double)table.knobs[k].min,
                         (double)table.knobs[k].max);
                ranges += part;
            }
            lines.push_back(std::string("op=") + table.op + " result=error error=bad_value" + ranges);
            return 1;
        }
        CVarSetFloat(table.knobs[knob].cvar, value);
        CVarSave();
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    lines.push_back(std::string("op=") + table.op + " result=ok" + KnobValues(table) + extra);
    return 0;
}

const KnobTable kTune = { "tune", gRsBoatTune, RS_BOAT_TUNE_COUNT, RsBoat_Tune };
const KnobTable kWake = { "wake", gRsBoatWake, RS_BOAT_WAKE_COUNT, RsBoat_WakeTune };

// The soft-sprite pool as it stands (RsBoat_EffectPool), for the `wake` line: `pool_used` of `pool_size` slots,
// `ripples` of them water rings (anyone's), `wake` of them the wake's own, EffectSs_FindSlot's counts since the game
// started (`yielded` by a wake effect, `evicted` from any other, `refused`), every boat's own counts summed (`rings`
// spawned, `held` for want of room) and `types=<EFFECT_SS_* id>:<count>,...` (effect_ss_table.h).
std::string PoolCensus() {
    RsBoatEffectPool pool = {};
    int rings = 0;
    int held = 0;
    if (gPlayState != nullptr) {
        RsBoat_EffectPool(&pool);
        for (const RsBoat* boat : Boats()) {
            rings += boat->wakeRings;
            held += boat->wakeHeld;
        }
    }
    char line[256];
    snprintf(line, sizeof(line),
             " pool_size=%d pool_used=%d pool_peak=%d ripples=%d wake=%d yielded=%d evicted=%d refused=%d rings=%d "
             "held=%d types=",
             (int)pool.size, (int)pool.used, (int)pool.peak, (int)pool.ripples, (int)pool.wake, (int)pool.yielded,
             (int)pool.evicted, (int)pool.refused, rings, held);
    int count[256] = { 0 }; // EffectSs.type is a u8
    for (s32 i = 0; i < pool.size; i++) {
        const EffectSs* e = RsBoat_EffectSlot(i);
        if (e != nullptr) {
            count[e->type]++;
        }
    }
    std::string types;
    for (int t = 0; t < 256; t++) {
        if (count[t] > 0) {
            types += (types.empty() ? "" : ",") + std::to_string(t) + ":" + std::to_string(count[t]);
        }
    }
    return line + types;
}

// Each kind's wind catcher, idle or active (#291): `catcher` reports, `catcher <idle|active> [<kind>]` sets one kind or
// every kind. Not saved; nothing in the game sets it yet.
int32_t Catcher(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() >= 2) {
        const s32 kind = args.size() == 3 ? RsBoat_KindByName(args[2].c_str()) : -1;
        if ((args[1] != "idle" && args[1] != "active") || args.size() > 3 || (args.size() == 3 && kind < 0)) {
            lines.push_back(kUsage);
            return 1;
        }
        for (s32 k = 0; k < RS_BOAT_KIND_COUNT; k++) {
            if (kind < 0 || k == kind) {
                RsBoat_SetCatcherActive(k, args[1] == "active");
            }
        }
    }
    std::string states;
    for (s32 k = 0; k < RS_BOAT_KIND_COUNT; k++) {
        states += std::string(" ") + RsBoat_KindName(k) + "=" + (RsBoat_CatcherActive(k) ? "active" : "idle");
    }
    lines.push_back("op=catcher result=ok" + states);
    return 0;
}

// The kind Lake Hylia's boat and `boat spawn` put down (saved). In Lake Hylia, with its boat on, every boat is
// killed and the lake's put back at its spot as the new kind at once, so a kind can be tried without leaving;
// elsewhere it shows on the next spawn.
int32_t Kind(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    int respawned = 0;
    if (args.size() == 2) {
        const s32 kind = RsBoat_KindByName(args[1].c_str());
        if (kind < 0) {
            std::string kinds;
            for (s32 k = 0; k < RS_BOAT_KIND_COUNT; k++) {
                kinds += (k > 0 ? "," : "") + std::string(RsBoat_KindName(k));
            }
            lines.push_back("op=kind result=error error=bad_value kinds=" + kinds);
            return 1;
        }
        CVarSetInteger(CVAR_RS_BOAT_KIND, kind);
        CVarSave();
        if (gPlayState != nullptr && gPlayState->sceneNum == SCENE_LAKE_HYLIA &&
            CVarGetInteger(CVAR_RS_BOAT_LAKE_HYLIA, 1) != 0) {
            // The fixtures only: the player's own boats are the docks' (RsBoatDock.h), whatever `kind` says.
            for (RsBoat* boat : Boats()) {
                if (!boat->owned) {
                    Actor_Kill(&boat->dyna.actor);
                }
            }
            respawned = SpawnAt(kLakeHyliaX, kLakeHyliaZ, kLakeHyliaYaw) != nullptr ? 1 : 0;
        }
    } else if (args.size() != 1) {
        lines.push_back(kUsage);
        return 1;
    }
    const s32 kind = CurrentKind();
    Addf(lines, "op=kind result=ok kind=%s polys=%d respawned=%d", RsBoat_KindName(kind), RsBoat_KindPolyCount(kind),
         respawned);
    return 0;
}

int32_t Contact(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    RsBoat* boat = PickBoat(args, 1, "contact", lines);
    if (boat == nullptr) {
        return 1;
    }
    char points[900];
    const s32 deepest = RsBoat_ContactReport(boat, gPlayState, points, (s32)sizeof(points));
    Addf(lines, "op=contact result=ok deepest=%s %s", RsBoat_BlockName(deepest), points);
    return 0;
}

int32_t Clear(std::vector<std::string>& lines) {
    const std::vector<RsBoat*> boats = Boats();
    for (RsBoat* boat : boats) {
        Actor_Kill(&boat->dyna.actor);
    }
    Addf(lines, "op=clear result=ok killed=%d", (int)boats.size());
    return 0;
}

// --- the test waterbox ---------------------------------------------------------------------------
//
// `water <x0> <z0> <x1> <z1> <y>` points the collision context at a COPY of the scene's collision header whose
// waterbox list is the scene's plus one box. The scene's own header (a compiled-in scene's static struct, or a
// vanilla scene's cached resource) is never written, so nothing outlives the visit: the next scene load builds
// its context from its own header and the copy is simply no longer pointed at.
//
// The box is in every room and has camera index 0, which the camera reads as "no setting of its own" and gives
// the swimming camera (Camera_GetWaterBoxDataIdx).
constexpr u32 kMaxWaterBoxes = 64;
constexpr u32 kWaterBoxAllRooms = 0x3Fu << 13; // properties bits 13-18, read by WaterBox_GetSurfaceImpl
WaterBox sTestBoxes[kMaxWaterBoxes];
CollisionHeader sTestHeader;
CollisionHeader* sSceneHeader = nullptr; // the header the copy was made from

bool TestWaterLive() {
    return gPlayState != nullptr && gPlayState->colCtx.colHeader == &sTestHeader;
}

void RestoreWater() {
    if (TestWaterLive()) {
        gPlayState->colCtx.colHeader = sSceneHeader;
    }
    sSceneHeader = nullptr;
    gRsBoatTestWater.active = 0;
}

int32_t Water(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.size() == 2 && args[1] == "clear") {
        const bool had = TestWaterLive();
        RestoreWater();
        Addf(lines, "op=water result=ok cleared=%d", had ? 1 : 0);
        return 0;
    }
    float x0;
    float z0;
    float x1;
    float z1;
    float y;
    if (args.size() != 6 || !ParseFloat(args[1], &x0) || !ParseFloat(args[2], &z0) || !ParseFloat(args[3], &x1) ||
        !ParseFloat(args[4], &z1) || !ParseFloat(args[5], &y) || fabsf(x0) > kWaterLimit ||
        fabsf(z0) > kWaterLimit || fabsf(x1) > kWaterLimit || fabsf(z1) > kWaterLimit || fabsf(y) > kWaterLimit) {
        Addf(lines, "op=water result=error error=bad_value limit=%d usage=\"water <x0> <z0> <x1> <z1> <y> | "
                    "water clear\"",
             (int)kWaterLimit);
        return 1;
    }
    const u32 boxes = RsBoatConsole_AddWater(x0, z0, x1, z1, y);
    if (boxes == 0) {
        const CollisionHeader* scene = TestWaterLive() ? sSceneHeader : gPlayState->colCtx.colHeader;
        Addf(lines, "op=water result=error error=too_many have=%u max=%u", scene->numWaterBoxes, kMaxWaterBoxes - 1);
        return 1;
    }
    Addf(lines, "op=water result=ok x0=%d z0=%d x1=%d z1=%d y=%d boxes=%u", (int)gRsBoatTestWater.x0,
         (int)gRsBoatTestWater.z0, (int)gRsBoatTestWater.x1, (int)gRsBoatTestWater.z1, (int)gRsBoatTestWater.y, boxes);
    return 0;
}

} // namespace

uint32_t RsBoatConsole_AddWater(float x0, float z0, float x1, float z1, float y) {
    // A second `water` replaces the first box rather than stacking on it.
    CollisionHeader* scene = TestWaterLive() ? sSceneHeader : gPlayState->colCtx.colHeader;
    // A header with no waterboxes may point its list at segment 0 rather than null (WaterBox_GetSurfaceImpl's
    // test), so the count alone says how many there are.
    const u32 count = scene->numWaterBoxes;
    if (count + 1 > kMaxWaterBoxes) {
        return 0;
    }
    for (u32 i = 0; i < count; i++) {
        sTestBoxes[i] = scene->waterBoxes[i];
    }
    WaterBox* box = &sTestBoxes[count];
    box->xMin = (s16)lroundf(fminf(x0, x1));
    box->zMin = (s16)lroundf(fminf(z0, z1));
    box->xLength = (s16)lroundf(fabsf(x1 - x0));
    box->zLength = (s16)lroundf(fabsf(z1 - z0));
    box->ySurface = (s16)lroundf(y);
    box->properties = kWaterBoxAllRooms;

    sTestHeader = *scene;
    sTestHeader.waterBoxes = sTestBoxes;
    sTestHeader.numWaterBoxes = count + 1;
    sSceneHeader = scene;
    gPlayState->colCtx.colHeader = &sTestHeader;

    gRsBoatTestWater.x0 = (float)box->xMin;
    gRsBoatTestWater.z0 = (float)box->zMin;
    gRsBoatTestWater.x1 = (float)(box->xMin + box->xLength);
    gRsBoatTestWater.z1 = (float)(box->zMin + box->zLength);
    gRsBoatTestWater.y = (float)box->ySurface;
    gRsBoatTestWater.active = 1;
    return count + 1;
}

namespace {

// --- Lake Hylia's boat --------------------------------------------------------------------------
//
// Spawned on the first player update after the scene loads rather than in OnSceneInit, so the actor context
// and the waterboxes are certainly up. Once per scene load: `boat clear` leaves the lake empty until the next.
bool sLakeHyliaPending = false;

void OnSceneInitBoat(int16_t sceneNum) {
    // The new scene's collision context is its own; the test water's copy is no longer pointed at.
    RestoreWater();
    sLakeHyliaPending = sceneNum == SCENE_LAKE_HYLIA && CVarGetInteger(CVAR_RS_BOAT_LAKE_HYLIA, 1) != 0;
}

void OnPlayerUpdateBoat() {
    if (gPlayState == nullptr) {
        return;
    }
    RsBoat_SmoothLinkOnDeck(gPlayState);
    if (!sLakeHyliaPending) {
        return;
    }
    sLakeHyliaPending = false;
    if (gPlayState->sceneNum == SCENE_LAKE_HYLIA) {
        SpawnAt(kLakeHyliaX, kLakeHyliaZ, kLakeHyliaYaw);
    }
}

void RegisterRsBoat() {
    COND_HOOK(OnSceneInit, true, OnSceneInitBoat);
    COND_HOOK(OnPlayerUpdate, true, OnPlayerUpdateBoat);
}

RegisterShipInitFunc rsBoatInitFunc(RegisterRsBoat);

} // namespace

int32_t RsBoatConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    if (args.empty()) {
        lines.push_back(kUsage);
        return 1;
    }
    const std::string& sub = args[0];
    // The fit-out's (#263): the save's, not the scene's, so they work from the title screen too.
    const int32_t fitRc = RsBoatFitConsole_Run(args, lines);
    if (fitRc >= 0) {
        return fitRc;
    }
    // The docks' (#282): `where` reads the save, so it works from the title screen too; the rest need a scene.
    const int32_t dockRc = RsBoatDock_ConsoleRun(args, lines);
    if (dockRc >= 0) {
        return dockRc;
    }
    // Health (#284): `hp` reads the save, so it works from the title screen too; the rest need a scene.
    const int32_t healthRc = RsBoatHealth_ConsoleRun(args, lines);
    if (healthRc >= 0) {
        return healthRc;
    }
    // Hazard waters (#285): `tune` is settings, so it works from the title screen too; the rest need a scene.
    const int32_t hazardRc = RsBoatHazard_ConsoleRun(args, lines);
    if (hazardRc >= 0) {
        return hazardRc;
    }
    if (sub == "lakehylia") {
        return LakeHylia(args, lines);
    }
    // Settings, not scene state: they work from the title screen too.
    if (sub == "cam") {
        return Cam(args, lines);
    }
    if (sub == "hud") {
        return Hud(args, lines);
    }
    if (sub == "climb") {
        return Climb(args, lines);
    }
    if (sub == "fade") {
        return Fade(args, lines);
    }
    if (sub == "sinkfade") {
        return SinkFade(args, lines);
    }
    if (sub == "copies") {
        return Copies(args, lines);
    }
    if (sub == "still") {
        return Still(args, lines);
    }
    if (sub == "smoothfloat") {
        return SmoothFloat(args, lines);
    }
    if (sub == "smoothrock") {
        return SmoothRock(args, lines);
    }
    if (sub == "sway") {
        return Sway(args, lines);
    }
    if (sub == "shade") {
        return Shade(args, lines);
    }
    if (sub == "footing") {
        return Footing(args, lines);
    }
    if (sub == "cull") {
        return Cull(args, lines);
    }
    if (sub == "catcher") {
        return Catcher(args, lines);
    }
    if (sub == "shadow") {
        return Shadow(args, lines);
    }
    if (sub == "tune") {
        return KnobCommand(kTune, args, lines);
    }
    if (sub == "wake") {
        // `wake reset` zeroes the pool's peak, so a run can read one moment's demand; not a knob.
        if (args.size() == 2 && args[1] == "reset") {
            RsBoat_EffectPoolResetPeak();
            lines.push_back("op=wake result=ok reset=1" + PoolCensus());
            return 0;
        }
        // `wake slots [<n>|default]`: the soft-sprite table's size, which z_play.c reads at each scene load (saved;
        // shows on the next load). Not a wake knob, but the lever the wake's share of it pulls. 85 is the game's size
        // and 512 z_play.c's PLAY_EFFECT_SS_SLOTS_MAX, which it clamps to anyway.
        if (args.size() >= 2 && args[1] == "slots") {
            long slots = 0;
            if (args.size() == 3 && args[2] == "default") {
                CVarClear(CVAR_RS_EFFECT_SLOTS);
                CVarSave();
            } else if (args.size() == 3 && ParseInt(args[2], &slots) && slots >= 0x55 && slots <= 512) {
                CVarSetInteger(CVAR_RS_EFFECT_SLOTS, (int32_t)slots);
                CVarSave();
            } else if (args.size() != 2) {
                Addf(lines, "op=wake result=error error=bad_value slots=85..512|default");
                return 1;
            }
            Addf(lines, "op=wake result=ok slots=%d set=%d", (int)CVarGetInteger(CVAR_RS_EFFECT_SLOTS, 0),
                 CVarGetInteger(CVAR_RS_EFFECT_SLOTS, 0) != 0 ? 1 : 0);
            lines.back() += PoolCensus();
            return 0;
        }
        return KnobCommand(kWake, args, lines, PoolCensus());
    }
    if (sub == "kind") {
        return Kind(args, lines);
    }
    if (gPlayState == nullptr) {
        Addf(lines, "op=boat result=error error=no_scene");
        return 1;
    }
    if (sub == "list" && args.size() == 1) {
        return List(lines);
    }
    if (sub == "spawn") {
        return Spawn(args, lines);
    }
    if (sub == "water") {
        return Water(args, lines);
    }
    if (sub == "probe") {
        return Probe(args, lines);
    }
    if (sub == "board") {
        return Board(args, lines);
    }
    if (sub == "helm") {
        return Helm(args, lines);
    }
    if (sub == "drive") {
        return Drive(args, lines);
    }
    if (sub == "contact") {
        return Contact(args, lines);
    }
    if (sub == "clear" && args.size() == 1) {
        return Clear(lines);
    }
    if (sub == "lakelevel") {
        return LakeLevel(args, lines);
    }
    lines.push_back(kUsage);
    return 1;
}

// --- the human sink: the `boat` console command -------------------------------------------------

namespace {

const ConsoleSink::Command rsBoatCommand(
    "boat", RsBoatConsole_Run,
    "The sailing prototype's boats (sturdy-bassoon#256): " RS_BOAT_GRAMMAR ". spawn puts one on the water in "
    "front of Link (or at x z); probe reads the water and floor at a point; water adds a test waterbox to this "
    "scene until it reloads; board stands Link at a boat's tiller; helm takes or lets go of it as A and B do; "
    "drive steers the boat at the helm for <ticks> ticks without the pad; lakehylia switches Lake Hylia's own "
    "boat (saved); lakelevel fills or drains Lake Hylia (its event flag, in the save; shows on the next entry); "
    "cam sets the steering camera (height over the deck, distance behind, ease in percent a tick; saved); "
    "hud switches the steering label; kind picks the hull Lake Hylia's boat and spawn use (saved; puts Lake "
    "Hylia's boat back as that kind); tune sets the handling: fwd (top speed for every kind; 0 for each kind's own), "
    "rev (astern, a share of top speed, for every kind; 0 for each kind's own), accel, drag, brake, turnstill and turnmove (binang a tick), steps (0: the "
    "stick's throttle is smooth); saved; wake sets the trail a moving "
    "boat leaves: on, spacing (units between rings), size (times the hull's own), grow (how much a ring grows at top "
    "speed), lines (1 or 2), bow (the bow wave), foam (share of top speed for a stern splash; 0: none), reserve "
    "(effect slots kept free for everything else); saved; it also reports the effect pool; contact lists what the "
    "hull's outline meets where it is; still holds every boat level, with no bob or rock (a test aid, not saved); "
    "smoothfloat off brings back the lift that switches on near the water, for comparing (on, the default, floats "
    "each boat at one constant height so its bob and rock stay smooth; not saved); "
    "smoothrock off turns the drawn hull by the engine's sine table again, whose few angles make a gentle rock snap "
    "(not saved); sway reports the bow's rise on each frame drawn: still counts frames that did not move; "
    "shade reports how the light on that hull changed from each frame drawn to the next, split into the part its tilt "
    "made and the part the lights made, from `reset`, which starts it (dump writes every frame to boat-shade.csv beside the exe); "
    "footing reports how far Link, or the actor named, shifts against the drawn hull while he stands on it; "
    "cull off draws every boat every frame wherever it is, as before #293, rather than only when it can be on screen "
    "(a test aid, not saved; list's cull= and drawn= say what each boat did last frame); "
    "catcher sets each kind's wind catcher idle (the default) or active, its cups and mote spinning (not saved; "
    "list's facility_poses= says which pose each fitted facility drew last frame, facility_parts= where in its "
    "96-cycle loop each turned part, a hook's anchor or a catcher's mote, was drawn); "
    "shadow picks Link's shadow over a boat (feet: as on land; circle: vanilla's flat one; draped: over the drawn "
    "hull) and its size (percent of his shadow scale; saved), and reports the draped one's last draw; "
    "fitout, upgrades, build, grant and look read and change the save's boats (#263): fitout lists each kind's owned "
    "flag, parts, facilities and looks (fitout hud switches their readout under the steering label; fitout reset "
    "empties them, as a new save), upgrades lists "
    "what can be built and why not, build builds one (its unlock flag, requirements and rupees), grant builds one "
    "free, look swaps a sail pattern; own and fit set ownership or a tier outright (test aids, no rules); "
    "where and docks read where the player's boats are and the piers in this scene (#282): stowed, docked or "
    "abandoned; takeout, putaway and fetch do what a pier does (at the dock given, else the pier Link is talking "
    "to, else dock 0), fetch charging the fee; stow puts a kind back to stowed wherever it is, and place puts it "
    "down at x z in this scene (test aids, no rules); repair mends a damaged boat at a pier for its fee (#284). "
    "hp lists each kind's HP and the live boats' (hp <kind> <n>|full sets one outright); damage hits the boat Link "
    "is aboard (else idx, else the only one) as a source would, the console's landing with nobody aboard; capsize "
    "sinks it at once; heart puts a boat heart on the water at Link's feet, lists the scene's, or clears them. "
    "hazard reads the hazard waters (#285) at Link's feet or a point, lists the scene's with each kind's numbers and "
    "what each boat is fitted for, puts a square of one down round Link for this visit (add, clear), and tunes a "
    "kind's slowdown and hits (saved; default puts the row back).",
    { { "list|spawn|probe|water|board|helm|drive|lakehylia|lakelevel|cam|hud|kind|tune|wake|contact|still|smoothfloat|smoothrock|sway|shade|footing|cull|shadow|"
        "clear|fade|sinkfade|copies|fitout|upgrades|build|grant|look|own|fit|where|docks|stow|place|takeout|"
        "putaway|fetch|"
        "repair|hp|"
        "damage|capsize|heart|hazard|catcher",
        Ship::ArgumentType::TEXT },
      { "arg1", Ship::ArgumentType::TEXT, true },
      { "arg2", Ship::ArgumentType::TEXT, true },
      { "arg3", Ship::ArgumentType::TEXT, true },
      { "arg4", Ship::ArgumentType::TEXT, true },
      { "arg5", Ship::ArgumentType::TEXT, true } });

// What the dev console shows while `boat` is typed (sturdy-bassoon#292): each word's next options.
const ConsoleSink::Hints rsBoatHints("boat", R"(
list                              every boat, oldest first
spawn [<x> <z> [<yaw>]]           a boat in front of Link, or at x z
probe <x> <z>                     the water and floor at a point
water                             a test waterbox, until the scene reloads
  <x0>                            first corner x, then z0 x1 z1 y
  clear                           take the test water away
board [<idx>]                     stand Link at a boat's tiller
helm                              take or let go of the tiller
  on                              take the tiller
  off                             let go of it
drive <throttle> <turn> <ticks>   steer the boat at the helm, no pad
lakehylia                         Lake Hylia's own boat
  on                              it waits in the lake
  off                             no boat in the lake
lakelevel                         fill or drain Lake Hylia
  full                            the raised lake
  drained                         the drained lake
cam                               the steering camera
  on                              use the steering camera
  off                             use the normal camera
  default                         back to the default camera
  height <n>                      eye height over the deck
  dist <n>                        distance behind Link
  ease <n>                        percent it eases in a tick
hud                               the steering label
  on                              show it
  off                             hide it
climb                             how Link gets onto a rail
  hop                             the boat's hop
  hands                           the hands-on climb
kind                              the hull Lake Hylia's boat and spawn use
  skiff                           the small boat
  sloop                           the sailing boat
  raft                            the raft
tune                              the boat's handling
  default                         clear every handling knob
  fwd <n>                         top speed, 0 for each kind's own
  rev <n>                         astern share of top speed
  accel <n>                       how fast it speeds up
  drag <n>                        how fast it slows down
  brake <n>                       how hard the brake bites
  turnstill <n>                   turn rate at rest
  turnmove <n>                    turn rate at speed
  steps <n>                       throttle steps, 0 for smooth
wake                              the trail a moving boat leaves
  default                         clear every wake knob
  reset                           zero the effect pool's peak
  slots                           the soft-sprite table's size
    default                       the game's own size
    <n>                           slots, 85 to 512
  on <0|1>                        the wake on or off
  spacing <n>                     units between rings
  size <n>                        times the hull's own size
  grow <n>                        how much a ring grows at speed
  lines <n>                       one or two lines
  bow <0|1>                       the bow wave
  foam <n>                        share of top speed for a stern splash
  reserve <n>                     effect slots kept for everything else
contact [<idx>]                   what the hull's outline meets
still                             hold every boat level
  on                              no bob or rock
  off                             let them bob again
smoothfloat                       how high a boat floats as it bobs
  on                              one constant height: a smooth sway
  off                             the older lift, switching on near the water
smoothrock                        how finely a drawn boat tilts
  on                              exact sines: no steps
  off                             the engine's sine table, which snaps
sway                              the bow's rise on each frame drawn
  reset                           start counting again
shade                             how the light on the hull changes frame by frame
  reset                           start recording
  dump                            write every frame to boat-shade.csv
footing                           how far a rider shifts against the drawn hull
  reset [<actor>]                 start measuring Link, or the first of an actor
catcher                           each kind's wind catcher, idle or active
  idle [<kind>]                   RS's idle catcher, its mote hidden
  active [<kind>]                 its cups and stored mote spinning
cull                              leave unseen boats out of the draw
  on                              draw a boat only when it can be seen
  off                             draw every boat every frame
fade                              draw every boat faded, as one sinking
  <n>                             0 to 255, then the passes
    both                          depth, then the faded colour
    depth                         the depth pass alone
    colour                        the faded colour alone
  off                             draw them whole again
copies                            draw each boat again, no collision (#338)
  <n>                             how many more, then dx dz apart
  off                             take them away
sinkfade                          how a capsized boat goes down
  on                              a short drop that fades out
  off                             sinks through the bed (the default)
shadow                            Link's shadow over a boat
  feet                            under Link's feet, as on land
  circle                          vanilla's flat shadow
  draped                          draped over the drawn hull
  default                         mode, size and anchor back to default
  reset                           clear the draped shadow's stats
  size <n>                        percent of his shadow scale
  anchor                          what the draped shadow follows
    auto                          pick by the situation
    hull                          follow the hull
    link                          follow Link
  trace                           the draped shadow's recent frames
clear                             remove every boat
fitout                            each kind's parts and looks
  hud                             the readout under the steering label
    on                            show it
    off                           hide it
  reset                           empty the fit-out, as a new save
  skiff                           just the skiff
  sloop                           just the sloop
  raft                            just the raft
upgrades                          what can be built, and why not
build <upgrade>                   build one: flag, parts and rupees
grant <upgrade>                   build one free
look <kind> [<look> [<option>]]   read or swap a look, such as a sail pattern
colour <kind> <look> [<rrggbb>]   read or set a sail's custom colour
own <kind> <0|1>                  set ownership outright, no rules
fit <kind> <slot> <tier>          set a part's tier outright, no rules
sails                             sail pattern files
  reload                          read the sail folder again
  import <sail> <path>            take a picture file in as a sail
  arm <sail|off>                  next dropped file becomes this sail
  drop <path>                     pretend a file was dropped on the game
  window                          the Boat Sails window
    on                            show it
    off                           hide it
where                             where each of your boats is
docks                             the piers in this scene
stow                              put a boat back to stowed, no rules
  skiff                           the skiff
  sloop                           the sloop
  raft                            the raft
  all                             every boat
place <kind> <x> <z> [<yaw>]      put your boat down at a spot here, no rules
takeout <kind> [<dock>]           a boat out to a pier, free
putaway <kind> [<dock>]           a boat docked at a pier, stowed
fetch <kind> [<dock>]             an abandoned boat to a pier, for its fee
repair <kind> [<dock>]            mend a damaged boat at a pier, for its fee
hp                                each kind's HP, and the live boats'
  <kind>                          set a kind's HP outright, no rules
    <n>                           to n; 0 sinks it
    full                          mended, free
damage                            hit the boat Link is aboard
  <n>                             the hit, before armour
    console                       lands with nobody aboard (the default)
    hazard                        a hazardous water's hit
    rapids                        a rapid too strong for the helm
    lightning                     a lightning strike
    enemy                         a creature's or a cannon's
    <idx>                         that boat, not the one Link is aboard
capsize [<idx>]                   sink the boat at once, as at 0 HP
heart                             the floating hearts that mend a boat
  here                            one on the water at Link's feet
  list                            this scene's hearts
  clear                           take them all away
hazard                            hazard waters: slow and hit an unfitted boat
  here                            the hazards at Link's feet, and his boat's
  at <x> <z>                      the hazards at a point
  list                            the scene's hazard waters, numbers, protection
  add                             a hazard water round Link, until the scene reloads
    stormy here [<half>]          stormy seas: sails from oak
    kelp here [<half>]            tangled kelp: a helm from adamant
    crystal here [<half>]         crystal-flecked: a keel from adamant
    fetid here [<half>]           fetid waters: the inoculation station
    icy here [<half>]             icy seas: the eternal brazier
  clear                           take the console's away
  tune                            each kind's numbers
    default                       every kind back to its own
    stormy                        stormy seas
      default                     back to its own
      share <n>                   top speed's share in it, 0.05 to 1
      hit <n>                     a hit, before armour
      every <n>                   seconds between hits
      step <n>                    what each hit adds to the next
      cap <n>                     the most a growing hit reaches
    kelp ...                      as stormy
    crystal ...                   as stormy
    fetid ...                     as stormy
    icy ...                       as stormy
)");

} // namespace

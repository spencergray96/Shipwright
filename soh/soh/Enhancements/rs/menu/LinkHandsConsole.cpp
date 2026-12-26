/*
 * LinkHandsConsole.cpp - `menu hand ...`, the scroll hands' console (sturdy-bassoon#334, split out of LinkHands.cpp).
 *
 * Every setting it writes is a CVar that LinkHandsTuning.cpp or LinkHandsPatches.cpp reads, so a change shows on the
 * next frame. A new or renamed word also goes in the hint tree in MenuConsole.cpp (menuHints), in the same commit.
 */

#include "LinkHandsDraw.h"
#include "LinkHandsLists.h"
#include "LinkHandsPatches.h"
#include "LinkHandsTuning.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>

using namespace RsHands;

static const char* const kCutNames[3] = { "tris", "pixel", "mixed" };
static const char* const kKnuckleNames[3] = { "auto", "front", "back" };
static const char* const kTriModeNames[5] = { "default", "front", "back", "fingers", "auto" };

static const char* const kStrengthNames[4] = { "none", "bracelet", "silver", "golden" };

std::string RsLinkHands_Describe() {
    const RsLinkHandsStatus s = RsLinkHands_Status();
    char buf[2048];
    int32_t n = std::snprintf(buf, sizeof(buf),
                              "set=%s drawn=%s grip=%s variant=%s upper=%d scale=%.4f slots=%d loads=%d "
                              "light=%.0f,%.0f,%.0f ambient=%d occlude=%d cut=%s roll=%.1f paper=%.1f reach=%.2f overlap=%.1f girth=%.2f "
                              "trim=%d trimmed=%d,%d tris_front=%d,%d tris_back=%d,%d straddle=%d,%d tris_fingers=%d,%d skip=%d cutalpha=%d scrollfilter=%s rollinset=%.2f "
                              "key_tick=%d key_dir=%s age=%s strength=%s parts=%s platedepth=%d web=%d forereach=%.2f heel=%.0f armback=%.1f "
                              "sleevecap=%.0f gem=%s platecuff=%.1f",
                              UseBoxes() ? "boxes" : kHandSets[HandSet()].id, s.set, kGripNames[Grip()],
                              s.variant.c_str(), Upper() ? 1 : 0,
                              s.scale, s.slots, s.loads, s.light[0], s.light[1], s.light[2], s.ambient,
                              Occlude() ? 1 : 0, kCutNames[Cut()], RollRadius(), Paper(), Reach(), Overlap(), Girth(),
                              PatchOn("trim") ? 1 : 0, s.trimmed[0], s.trimmed[1], s.tris[0][0], s.tris[1][0],
                              s.tris[0][1], s.tris[1][1], s.straddle[0], s.straddle[1], s.fingerTris[0], s.fingerTris[1], SkipTri(),
                              CutAlpha(),
                              RsLinkHands_ScrollPoint() ? "point" : "bilinear", RsLinkHands_RollInset(), s.keyTick,
                              s.keyUp ? "up" : "down", ForcedAge() < 0 ? "save" : kHandSets[ForcedAge()].id,
                              ForcedStrength() < 0 ? "save" : kStrengthNames[ForcedStrength()],
                              PartsByRegion() ? "region" : "tris", PlateDepth() ? 1 : 0, PatchOn("web") ? 1 : 0,
                              ForeReach(), HeelY(HandSet()), ArmBack(), SleeveCapDepth(),
                              PatchOn("gem") ? "fixed" : "lit", PlateCuff());
    for (int32_t side = 0; side < 2 && n > 0 && n < (int32_t)sizeof(buf); side++) {
        const RsLinkHandPose p = ReadPose(side);
        const char* k = side == 0 ? "l" : "r";
        n += std::snprintf(buf + n, sizeof(buf) - n,
                           " %s_rot=%.1f,%.1f,%.1f %s_offset=%.1f,%.1f %s_wrist=%.1f,%.1f,%.1f %s_elbow=%.1f "
                           "%s_vturn=%.1f %s_turnbend=%.1f %s_key=%.1f,%.1f %s_keypaper=%.1f %s_keyroll=%.1f %s_thumb=%s %s_fingers=%s %s_knuckle=%s %s_mode=%s %s_anchor=%.1f,%.1f %s_nudge=%.1f,%.1f %s_lists=%d %s_verts=%d %s_extent=%.1f,%.1f,%.1f,%.1f %s_slots=%d,%d,%d",
                           k, p.rot[0], p.rot[1], p.rot[2], k, p.offset[0], p.offset[1], k, p.wrist[0], p.wrist[1],
                           p.wrist[2], k, p.elbow, k, p.vturn, k, p.turnBend, k, s.key[side][0], s.key[side][1], k,
                           s.key[side][2], k, s.key[side][3], k, s.thumb[side] ? s.thumb[side] : "none", k,
                           s.fingers[side] ? s.fingers[side] : "none", k, kKnuckleNames[KnuckleClass(side)], k,
                           AnchorMode(side) ? (RsLinkHands_Rigid(side) ? "anchor-rigid" : "anchor") : "keys", k,
                           s.anchor[side][0], s.anchor[side][1], k, s.nudge[side][0], s.nudge[side][1], k,
                           s.dlists[side], k, s.verts[side], k,
                           s.extent[side][0], s.extent[side][1], s.extent[side][2], s.extent[side][3], k,
                           s.limbSlot[side][0], s.limbSlot[side][1], s.limbSlot[side][2]);
    }
    return buf;
}

namespace {

void Addl(std::vector<std::string>& lines, const char* op, int32_t rc, const char* error) {
    char head[96];
    if (error != nullptr) {
        std::snprintf(head, sizeof(head), "op=hand %s result=error error=%s ", op, error);
    } else {
        std::snprintf(head, sizeof(head), "op=hand %s rc=%d ", op, rc);
    }
    lines.push_back(std::string(head) + RsLinkHands_Describe());
}

bool ParseFloat(const std::string& word, float* out) {
    if (word.empty()) {
        return false;
    }
    char* end = nullptr;
    const float v = std::strtof(word.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(v)) {
        return false;
    }
    *out = v;
    return true;
}

// `l`, `r` or `both` -> a side mask.
bool ParseSides(const std::string& word, int32_t* mask) {
    if (word == "l" || word == "left") {
        *mask = 1;
    } else if (word == "r" || word == "right") {
        *mask = 2;
    } else if (word == "both") {
        *mask = 3;
    } else {
        return false;
    }
    return true;
}

// `<sides> <v>...` into fields, e.g. rot both 0 0 10.
int32_t SetSideFields(const std::vector<std::string>& args, const char* op, const char* const* fields, int32_t count,
                      std::vector<std::string>& lines) {
    int32_t mask = 0;
    if (args.size() != (size_t)(2 + count) || !ParseSides(args[1], &mask)) {
        Addl(lines, op, 1, "usage");
        return 1;
    }
    float v[3] = {};
    for (int32_t i = 0; i < count; i++) {
        if (!ParseFloat(args[2 + i], &v[i])) {
            Addl(lines, op, 1, "not_a_number");
            return 1;
        }
    }
    for (int32_t side = 0; side < 2; side++) {
        if (mask & (1 << side)) {
            for (int32_t i = 0; i < count; i++) {
                SetSideFloat(side, fields[i], v[i]);
            }
        }
    }
    Addl(lines, op, 0, nullptr);
    return 0;
}

} // namespace

int32_t RsLinkHands_Console(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    // args[0] is the verb after `menu hand`; empty prints the state.
    if (args.empty()) {
        Addl(lines, "show", 0, nullptr);
        return 0;
    }
    const std::string& verb = args[0];
    if (verb == "set" && args.size() == 2 && (args[1] == "link" || args[1] == "boxes")) {
        CVarSetInteger(CVAR_RS_HAND("Boxes"), args[1] == "boxes" ? 1 : 0);
        Addl(lines, "set", 0, nullptr);
        return 0;
    }
    if (verb == "tris" && (args.size() == 2 || (args.size() == 3 && args[2] == "full")) &&
        (args[1] == "l" || args[1] == "r")) {
        const bool full = args.size() == 3;
        const int32_t side = args[1] == "l" ? 0 : 1;
        static const char* const kPassNames[3] = { "front", "back", "fingers" };
        const std::vector<std::string>& items = TriItems(side);
        const std::vector<std::vector<RsTriClass>>& map = TriMap(side);
        for (size_t k = 0; k < items.size(); k++) {
            char line[256];
            std::snprintf(line, sizeof(line), "op=hand item side=%s item=%d name=%s", args[1].c_str(), (int32_t)k,
                          items[k].c_str());
            lines.push_back(line);
        }
        for (size_t k = 0; k < map.size(); k++) {
            const std::vector<RsTriClass>& cls = map[k];
            for (size_t t = 0; t < cls.size(); t++) {
                const RsTriClass& r = cls[t];
                char line[512];
                int32_t n = std::snprintf(line, sizeof(line), "op=hand tri side=%s item=%d i=%d c=%.0f,%.0f,%.0f pass=%s",
                                          args[1].c_str(), (int32_t)k, (int32_t)t, r.c[0], r.c[1], r.c[2],
                                          r.pass < 0 ? "skip" : kPassNames[r.pass]);
                if (full) {
                    std::snprintf(line + n, sizeof(line) - n,
                                  " v=%.0f,%.0f,%.0f;%.0f,%.0f,%.0f;%.0f,%.0f,%.0f s=%.2f,%.2f,%.2f;%.2f,%.2f,%.2f;%.2f,%.2f,%.2f",
                                  r.v[0][0], r.v[0][1], r.v[0][2], r.v[1][0], r.v[1][1], r.v[1][2], r.v[2][0], r.v[2][1],
                                  r.v[2][2], r.s[0][0], r.s[0][1], r.s[0][2], r.s[1][0], r.s[1][1], r.s[1][2], r.s[2][0],
                                  r.s[2][1], r.s[2][2]);
                }
                lines.push_back(line);
            }
        }
        Addl(lines, "tris", 0, nullptr);
        return 0;
    }
    if (verb == "overlaypaper" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v)) {
            Addl(lines, "overlaypaper", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("OverlayPaper"), v);
        Addl(lines, "overlaypaper", 0, nullptr);
        return 0;
    }
    if (verb == "platecuff" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 100.0f) {
            Addl(lines, "platecuff", 1, "not_a_depth");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("PlateCuff"), v);
        Addl(lines, "platecuff", 0, nullptr);
        return 0;
    }
    // patch <name> on|off: any mesh patch by its row's name. `web`, `trim`, `gem` and `sleevecap` set the same
    // switches.
    if (verb == "patch" && args.size() == 3 && (args[2] == "on" || args[2] == "off")) {
        if (!SetPatch(args[1].c_str(), args[2] == "on")) {
            Addl(lines, "patch", 1, "no_such_patch");
            return 1;
        }
        Addl(lines, "patch", 0, nullptr);
        return 0;
    }
    if (verb == "web" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        SetPatch("web", args[1] == "on");
        Addl(lines, "web", 0, nullptr);
        return 0;
    }
    if (verb == "platedepth" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("PlateDepth"), args[1] == "on" ? 1 : 0);
        Addl(lines, "platedepth", 0, nullptr);
        return 0;
    }
    if (verb == "gem" && args.size() == 2 && (args[1] == "fixed" || args[1] == "lit")) {
        SetPatch("gem", args[1] == "fixed");
        Addl(lines, "gem", 0, nullptr);
        return 0;
    }
    if (verb == "parts" && args.size() == 2 && (args[1] == "region" || args[1] == "tris")) {
        CVarSetInteger(CVAR_RS_HAND("Parts"), args[1] == "region" ? 1 : 0);
        Addl(lines, "parts", 0, nullptr);
        return 0;
    }
    if (verb == "age" && args.size() == 2 && (args[1] == "adult" || args[1] == "child" || args[1] == "save")) {
        CVarSetInteger(CVAR_RS_HAND("Age"), args[1] == "adult" ? 0 : args[1] == "child" ? 1 : -1);
        Addl(lines, "age", 0, nullptr);
        return 0;
    }
    if (verb == "strength" && args.size() == 2) {
        int32_t v = -2;
        for (int32_t i = 0; i < 4; i++) {
            if (args[1] == kStrengthNames[i]) {
                v = i;
            }
        }
        if (args[1] == "save") {
            v = -1;
        }
        if (v == -2) {
            Addl(lines, "strength", 1, "usage");
            return 1;
        }
        CVarSetInteger(CVAR_RS_HAND("Strength"), v);
        Addl(lines, "strength", 0, nullptr);
        return 0;
    }
    if (verb == "grip" && args.size() == 2 && (args[1] == "fist" || args[1] == "open")) {
        CVarSetInteger(CVAR_RS_HAND("Grip"), args[1] == "open" ? 1 : 0);
        Addl(lines, "grip", 0, nullptr);
        return 0;
    }
    if (verb == "sleevecap" && args.size() == 2) {
        float v = 0.0f;
        if (args[1] == "off") {
            SetPatch("sleevecap", false);
        } else if (args[1] == "default") {
            SetPatch("sleevecap", true);
        } else if (!ParseFloat(args[1], &v) || v < 0.0f || v > 2000.0f) {
            Addl(lines, "sleevecap", 1, "not_a_depth");
            return 1;
        } else {
            CVarSetFloat(SleeveCapKey(), v);
        }
        Addl(lines, "sleevecap", 0, nullptr);
        return 0;
    }
    if (verb == "upper" && args.size() == 3 && args[1] == "twosided" && (args[2] == "on" || args[2] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("C.UpperTwoSided"), args[2] == "on" ? 1 : 0);
        Addl(lines, "upper", 0, nullptr);
        return 0;
    }
    // mesh <l|r> <upper|fore|hand>: the list's vertices (model space, the matrix slot each loads under) and its
    // triangles in draw order, with a block number that steps at every other command - a material change - so the
    // skin and the tunic can be told apart. The drawn set, the open grip. A diagnostic, for #317's arm touch-ups.
    if (verb == "mesh" && args.size() == 3 && (args[1] == "l" || args[1] == "r")) {
        const int32_t side = args[1] == "l" ? 0 : 1;
        const RsHandSet& hs = kHandSets[HandSet()];
        const char* name = args[2] == "upper" ? hs.upper[side] : args[2] == "fore" ? hs.forearm[side]
                           : args[2] == "hand" ? hs.hand[side][1] : nullptr;
        const Gfx* list = name != nullptr ? (const Gfx*)ResourceGetDataByName(name) : nullptr;
        if (list == nullptr) {
            Addl(lines, "mesh", 1, "no_list");
            return 1;
        }
        char buf[160];
        int32_t vb[64] = {};
        int8_t slot = -1;
        int32_t nverts = 0, ntris = 0, block = 0;
        bool inGeo = false;
        std::snprintf(buf, sizeof(buf), "op=hand mesh list=%s", name);
        lines.push_back(buf);
        auto tri = [&](uint32_t w) {
            const int32_t a = (int32_t)((w >> 16) & 0xFF) / 2 & 63, b = (int32_t)((w >> 8) & 0xFF) / 2 & 63,
                          c = (int32_t)(w & 0xFF) / 2 & 63;
            std::snprintf(buf, sizeof(buf), "t %d %d %d %d blk=%d", ntris++, vb[a], vb[b], vb[c], block);
            lines.push_back(buf);
        };
        for (const Gfx* g = list; ntris < 2000; g++) {
            const uint8_t op = (uint8_t)(g->words.w0 >> 24);
            if (op == (uint8_t)G_ENDDL) {
                break;
            }
            const bool geo = op == (uint8_t)G_VTX_OTR_HASH || op == (uint8_t)G_TRI1 || op == (uint8_t)G_TRI2 ||
                             op == (uint8_t)G_MTX;
            if (!geo && inGeo) {
                block++;
            }
            inGeo = geo;
            if (op == (uint8_t)G_MTX) {
                slot = (int8_t)SlotOf(g->words.w1);
            } else if (op == (uint8_t)G_VTX_OTR_HASH) {
                const int32_t nv = (int32_t)((g->words.w0 >> 12) & 0xFF);
                const int32_t v0 = (int32_t)((g->words.w0 >> 1) & 0x7F) - nv;
                const Vtx* v = HashVerts(g);
                for (int32_t k = 0; v != nullptr && k < nv; k++) {
                    vb[(v0 + k) & 63] = nverts;
                    std::snprintf(buf, sizeof(buf), "v %d slot=%d %d %d %d n=%d,%d,%d", nverts++, slot, v[k].v.ob[0],
                                  v[k].v.ob[1], v[k].v.ob[2], (int8_t)v[k].n.n[0], (int8_t)v[k].n.n[1],
                                  (int8_t)v[k].n.n[2]);
                    lines.push_back(buf);
                }
            } else if (op == (uint8_t)G_TRI1) {
                tri((uint32_t)g->words.w0);
            } else if (op == (uint8_t)G_TRI2) {
                tri((uint32_t)g->words.w0);
                tri((uint32_t)g->words.w1);
            }
            if (IsWide(op)) {
                g++;
            }
        }
        return 0;
    }
    if (verb == "upper" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("Upper"), args[1] == "on" ? 1 : 0);
        Addl(lines, "upper", 0, nullptr);
        return 0;
    }
    if (verb == "occlude" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        CVarSetInteger(CVAR_RS_HAND("Occlude"), args[1] == "on" ? 1 : 0);
        Addl(lines, "occlude", 0, nullptr);
        return 0;
    }
    if (verb == "cut" && args.size() == 2 && (args[1] == "tris" || args[1] == "pixel" || args[1] == "mixed")) {
        CVarSetInteger(CVAR_RS_HAND("Cut"), args[1] == "tris" ? kCutTris : args[1] == "pixel" ? kCutPixel : kCutMixed);
        Addl(lines, "cut", 0, nullptr);
        return 0;
    }
    if (verb == "trim" && args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
        SetPatch("trim", args[1] == "on");
        Addl(lines, "trim", 0, nullptr);
        return 0;
    }
    if (verb == "paper" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v)) {
            Addl(lines, "paper", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("Paper"), v);
        Addl(lines, "paper", 0, nullptr);
        return 0;
    }
    if (verb == "scale" && args.size() == 3 && (args[1] == "adult" || args[1] == "child")) {
        float v = 0.0f;
        if (!ParseFloat(args[2], &v) || v <= 0.0f) {
            Addl(lines, "scale", 1, "not_a_scale");
            return 1;
        }
        CVarSetFloat(Variant(args[1] == "adult" ? 0 : 1).scale.key, v);
        Addl(lines, "scale", 0, nullptr);
        return 0;
    }
    if (verb == "rot") {
        static const char* const f[] = { "RotX", "RotY", "RotZ" };
        return SetSideFields(args, "rot", f, 3, lines);
    }
    if (verb == "wrist") {
        static const char* const f[] = { "WristX", "WristY", "WristZ" };
        return SetSideFields(args, "wrist", f, 3, lines);
    }
    if (verb == "offset") {
        static const char* const f[] = { "OffsetX", "OffsetY" };
        return SetSideFields(args, "offset", f, 2, lines);
    }
    if (verb == "elbow") {
        static const char* const f[] = { "Elbow" };
        return SetSideFields(args, "elbow", f, 1, lines);
    }
    if (verb == "turnbend") {
        static const char* const f[] = { "TurnBend" };
        return SetSideFields(args, "turnbend", f, 1, lines);
    }
    // forereach|reach <l|r|both> <k>|default: one of the child's arms at its own length (ONE ARM AT ITS OWN LENGTH).
    if ((verb == "reach" || verb == "forereach") && args.size() == 3) {
        int32_t mask = 0;
        float v = 0.0f;
        const bool clear = args[2] == "default";
        if (!ParseSides(args[1], &mask) || (!clear && (!ParseFloat(args[2], &v) || v < 0.1f || v > 10.0f))) {
            Addl(lines, verb.c_str(), 1, "not_a_reach");
            return 1;
        }
        if (HandSet() != 1) {
            Addl(lines, verb.c_str(), 1, "child_only");
            return 1;
        }
        for (int32_t s = 0; s < 2; s++) {
            if (mask & (1 << s)) {
                char name[96];
                std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.%s"), kSideKey[s],
                              verb == "reach" ? "Reach" : "ForeReach");
                if (clear) {
                    CVarClear(name);
                } else {
                    CVarSetFloat(name, v);
                }
            }
        }
        Addl(lines, verb.c_str(), 0, nullptr);
        return 0;
    }
    if (verb == "reach" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.1f) {
            Addl(lines, "reach", 1, "not_a_reach");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).reach.key, v); // the drawn age's own
        Addl(lines, "reach", 0, nullptr);
        return 0;
    }
    // key|nudge <l|r|both> <tick> <dx> <dy> [down|up] / keypaper|keyroll <l|r|both> <tick> <z> [down|up]
    if (verb == "key" || verb == "keypaper" || verb == "keyroll" || verb == "nudge") {
        const bool isPaper = verb == "keypaper" || verb == "keyroll";
        const char one = verb == "keyroll" ? 'R' : 'P';
        const size_t nv = isPaper ? 1 : 2;
        int32_t mask = 0;
        float tick = 0.0f;
        float v[2] = {};
        bool up = false;
        bool ok = (args.size() == 3 + nv || args.size() == 4 + nv) && ParseSides(args[1], &mask) &&
                  ParseFloat(args[2], &tick) && tick >= 0.0f && tick <= (float)(kKeyTicks - 1) &&
                  tick == std::floor(tick);
        for (size_t i = 0; ok && i < nv; i++) {
            ok = ParseFloat(args[3 + i], &v[i]);
        }
        if (ok && args.size() == 4 + nv) {
            ok = args[3 + nv] == "down" || args[3 + nv] == "up";
            up = ok && args[3 + nv] == "up";
        }
        if (!ok) {
            Addl(lines, verb.c_str(), 1, "usage");
            return 1;
        }
        for (int32_t side = 0; side < 2; side++) {
            if (mask & (1 << side)) {
                if (isPaper) {
                    SetKeyCVar(side, up, (int32_t)tick, one, v[0]);
                } else if (verb == "nudge") {
                    SetNudgeCVar(side, up, (int32_t)tick, 'X', v[0]);
                    SetNudgeCVar(side, up, (int32_t)tick, 'Y', v[1]);
                } else {
                    SetKeyCVar(side, up, (int32_t)tick, 'X', v[0]);
                    SetKeyCVar(side, up, (int32_t)tick, 'Y', v[1]);
                }
            }
        }
        Addl(lines, verb.c_str(), 0, nullptr);
        return 0;
    }
    // keys: every entry in force, one line per side and direction, `t<tick>=dx,dy/paper`.
    if (verb == "keys" && args.size() == 1) {
        for (int32_t side = 0; side < 2; side++) {
            const RsLinkHandPose pose = ReadPose(side);
            for (int32_t up = 0; up < 2; up++) {
                std::string line = std::string("op=hand keys side=") + (side == 0 ? "l" : "r") +
                                   " dir=" + (up ? "up" : "down");
                for (int32_t t = 0; t < kKeyTicks; t++) {
                    float k[4];
                    KeyAt(side, up != 0, t, pose, k);
                    char cell[64];
                    std::snprintf(cell, sizeof(cell), " t%d=%g,%g/%g/%g", t, k[0], k[1], k[2], k[3]);
                    line += cell;
                }
                lines.push_back(line);
                // The nudges in force (anchor mode adds them), only the ticks that have one.
                std::string nudges = std::string("op=hand nudges side=") + (side == 0 ? "l" : "r") +
                                     " dir=" + (up ? "up" : "down");
                for (int32_t t = 0; t < kKeyTicks; t++) {
                    float d[2];
                    NudgeAt(side, up != 0, t, d);
                    if (d[0] != 0.0f || d[1] != 0.0f) {
                        char cell[48];
                        std::snprintf(cell, sizeof(cell), " t%d=%g,%g", t, d[0], d[1]);
                        nudges += cell;
                    }
                }
                lines.push_back(nudges);
            }
        }
        return 0;
    }
    if (verb == "fingers" && args.size() == 2 && (args[1] == "back" || args[1] == "split")) {
        CVarSetInteger(CVAR_RS_HAND("Fingers"), args[1] == "back" ? 1 : 0);
        Addl(lines, "fingers", 0, nullptr);
        return 0;
    }
    // mode <l|r|both> anchor|keys
    if (verb == "mode" && args.size() == 3 && (args[2] == "anchor" || args[2] == "keys")) {
        int32_t mask = 0;
        if (!ParseSides(args[1], &mask)) {
            Addl(lines, "mode", 1, "usage");
            return 1;
        }
        for (int32_t side = 0; side < 2; side++) {
            if (mask & (1 << side)) {
                SetSideFloat(side, "Anchor", args[2] == "anchor" ? 1.0f : 0.0f);
            }
        }
        Addl(lines, "mode", 0, nullptr);
        return 0;
    }
    // anchor <l|r|both> flat|upright <along> <in> / curve <k> / rigid on|off / derive
    if (verb == "anchor" && args.size() >= 3) {
        int32_t mask = 0;
        bool ok = ParseSides(args[1], &mask);
        const std::string& what = args[2];
        float v[2] = {};
        if (ok && (what == "flat" || what == "upright")) {
            ok = args.size() == 5 && ParseFloat(args[3], &v[0]) && ParseFloat(args[4], &v[1]);
        } else if (ok && what == "curve") {
            ok = args.size() == 4 && ParseFloat(args[3], &v[0]) && v[0] > 0.0f;
        } else if (ok && what == "rigid") {
            ok = args.size() == 4 && (args[3] == "on" || args[3] == "off");
        } else if (ok && what == "derive") {
            ok = args.size() == 3;
        } else {
            ok = false;
        }
        if (!ok) {
            Addl(lines, "anchor", 1, "usage");
            return 1;
        }
        for (int32_t side = 0; side < 2; side++) {
            if (!(mask & (1 << side))) {
                continue;
            }
            const char* w = what == "flat" ? "Flat" : "Up";
            if (what == "flat" || what == "upright") {
                char fa[24];
                char fi[24];
                std::snprintf(fa, sizeof(fa), "Anchor%sAlong", w);
                std::snprintf(fi, sizeof(fi), "Anchor%sIn", w);
                SetSideFloat(side, fa, v[0]);
                SetSideFloat(side, fi, v[1]);
            } else if (what == "curve") {
                SetSideFloat(side, "AnchorCurve", v[0]);
            } else if (what == "rigid") {
                SetSideFloat(side, "AnchorRigid", args[3] == "on" ? 1.0f : 0.0f);
            } else {
                for (const char* f : { "AnchorFlatAlong", "AnchorFlatIn", "AnchorUpAlong", "AnchorUpIn" }) {
                    char name[96];
                    std::snprintf(name, sizeof(name), CVAR_RS_HAND("%s.%s"), kSideKey[side], f);
                    CVarClear(name);
                }
            }
        }
        Addl(lines, "anchor", 0, nullptr);
        return 0;
    }
    // knuckle <l|r|both> auto|front|back
    if (verb == "knuckle" && args.size() == 3 && (args[2] == "auto" || args[2] == "front" || args[2] == "back")) {
        int32_t mask = 0;
        if (!ParseSides(args[1], &mask)) {
            Addl(lines, "knuckle", 1, "usage");
            return 1;
        }
        const float v = args[2] == "front" ? (float)kKnuckleFront : args[2] == "back" ? (float)kKnuckleBack : 0.0f;
        for (int32_t side = 0; side < 2; side++) {
            if (mask & (1 << side)) {
                SetSideFloat(side, "Knuckle", v);
            }
        }
        Addl(lines, "knuckle", 0, nullptr);
        return 0;
    }
    if (verb == "scrollfilter" && args.size() == 2 && (args[1] == "point" || args[1] == "bilinear")) {
        CVarSetInteger(CVAR_RS_HAND("ScrollPoint"), args[1] == "point" ? 1 : 0);
        Addl(lines, "scrollfilter", 0, nullptr);
        return 0;
    }
    if (verb == "rollinset" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 5.0f) {
            Addl(lines, "rollinset", 1, "not_an_inset");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("RollInset"), v);
        Addl(lines, "rollinset", 0, nullptr);
        return 0;
    }
    if (verb == "cutalpha" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 255.0f) {
            Addl(lines, "cutalpha", 1, "not_an_alpha");
            return 1;
        }
        CVarSetInteger(CVAR_RS_HAND("CutAlpha"), (int32_t)v);
        Addl(lines, "cutalpha", 0, nullptr);
        return 0;
    }
    if (verb == "tri" && (args.size() == 4 || args.size() == 6) && (args[1] == "l" || args[1] == "r")) {
        float idx = 0.0f;
        int32_t mode = -1;
        for (int32_t m = 0; m < 5; m++) {
            mode = args[3] == kTriModeNames[m] ? m : mode;
        }
        float from = 0.0f;
        float to = 24.0f;
        if (!ParseFloat(args[2], &idx) || idx < 0.0f || idx > 63.0f || mode < 0 ||
            (args.size() == 6 && (!ParseFloat(args[4], &from) || !ParseFloat(args[5], &to)))) {
            Addl(lines, "tri", 1, "arg");
            return 1;
        }
        if (HandSet() != 1) {
            Addl(lines, "tri", 1, "child_only");
            return 1;
        }
        const char* sk = kSideKey[args[1] == "l" ? 0 : 1];
        char name[96];
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02d"), sk, (int32_t)idx);
        CVarSetInteger(name, mode);
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02dFrom"), sk, (int32_t)idx);
        CVarSetInteger(name, (int32_t)from);
        std::snprintf(name, sizeof(name), CVAR_RS_HAND("C.%s.Tri%02dTo"), sk, (int32_t)idx);
        CVarSetInteger(name, (int32_t)to);
        Addl(lines, "tri", 0, nullptr);
        return 0;
    }
    if (verb == "skip" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < -1.0f || v > 63.0f || v != std::floor(v)) {
            Addl(lines, "skip", 1, "not_a_triangle");
            return 1;
        }
        CVarSetInteger(CVAR_RS_HAND("Skip"), (int32_t)v);
        Addl(lines, "skip", 0, nullptr);
        return 0;
    }
    if (verb == "thumb" && args.size() == 2 && (args[1] == "front" || args[1] == "split")) {
        CVarSetInteger(CVAR_RS_HAND("Thumb"), args[1] == "front" ? 1 : 0);
        Addl(lines, "thumb", 0, nullptr);
        return 0;
    }
    if (verb == "roll" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f) {
            Addl(lines, "roll", 1, "not_a_radius");
            return 1;
        }
        CVarSetFloat(CVAR_RS_HAND("Roll"), v);
        Addl(lines, "roll", 0, nullptr);
        return 0;
    }
    if (verb == "girth" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.5f || v > 2.0f) {
            Addl(lines, "girth", 1, "not_a_girth");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).girth.key, v); // the drawn age's own
        Addl(lines, "girth", 0, nullptr);
        return 0;
    }
    if (verb == "heel" && args.size() == 2) {
        float v = -1.0e9f;
        if (args[1] != "off" && !ParseFloat(args[1], &v)) {
            Addl(lines, "heel", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(Variant(1).heel.key, v);
        Addl(lines, "heel", 0, nullptr);
        return 0;
    }
    if (verb == "armback" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.0f || v > 200.0f) {
            Addl(lines, "armback", 1, "not_a_depth");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).armBack.key, v);
        Addl(lines, "armback", 0, nullptr);
        return 0;
    }
    if (verb == "forereach" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v) || v < 0.5f || v > 4.0f) {
            Addl(lines, "forereach", 1, "not_a_reach");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).foreReach.key, v);
        Addl(lines, "forereach", 0, nullptr);
        return 0;
    }
    if (verb == "overlap" && args.size() == 2) {
        float v = 0.0f;
        if (!ParseFloat(args[1], &v)) {
            Addl(lines, "overlap", 1, "not_a_number");
            return 1;
        }
        CVarSetFloat(Variant(HandSet()).overlap.key, v); // the drawn age's own
        Addl(lines, "overlap", 0, nullptr);
        return 0;
    }
    if (verb == "vturn") {
        static const char* const f[] = { "VTurn" };
        return SetSideFields(args, "vturn", f, 1, lines);
    }
    if (verb == "light" && (args.size() == 4 || args.size() == 5)) {
        float v[4] = {};
        for (size_t i = 1; i < args.size(); i++) {
            if (!ParseFloat(args[i], &v[i - 1])) {
                Addl(lines, "light", 1, "not_a_number");
                return 1;
            }
        }
        CVarSetFloat(CVAR_RS_HAND("LightX"), v[0]);
        CVarSetFloat(CVAR_RS_HAND("LightY"), v[1]);
        CVarSetFloat(CVAR_RS_HAND("LightZ"), v[2]);
        if (args.size() == 5) {
            CVarSetInteger(CVAR_RS_HAND("Ambient"), std::clamp((int32_t)v[3], 0, 255));
        }
        Addl(lines, "light", 0, nullptr);
        return 0;
    }
    if (verb == "reset" && args.size() == 1) {
        ClearTuning();
        ResetPatches();
        Addl(lines, "reset", 0, nullptr);
        return 0;
    }
    Addl(lines, verb.c_str(), 1, "usage");
    return 1;
}

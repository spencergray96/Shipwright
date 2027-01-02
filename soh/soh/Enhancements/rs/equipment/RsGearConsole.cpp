// RsGearConsole.cpp - the `gear` command (sturdy-bassoon#340). RsGearConsole.h is its reference.

#include "RsGearConsole.h"

#include <algorithm>
#include <iterator>

#include "RsGear.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/rs/text/TextFile.h"

extern "C" {
#include "macros.h"
#include "functions.h"
#include "variables.h"
extern PlayState* gPlayState;
}

using ConsoleSink::Addf;

namespace {

const char* const kButtons[] = { "b", "cleft", "cdown", "cright", "dup", "ddown", "dleft", "dright" };
constexpr int32_t kEquipTo = 4; // `equip` takes the C buttons; the D-pad is the Gear page's, with SoH's DpadEquips

const char* ButtonOf(int32_t item) {
    for (int32_t b = 1; b < (int32_t)std::size(kButtons); b++) {
        if (gSaveContext.equips.buttonItems[b] == item) {
            return kButtons[b];
        }
    }
    return "none";
}

int32_t List(std::vector<std::string>& lines) {
    Player* player = gPlayState != nullptr ? GET_PLAYER(gPlayState) : nullptr;
    const RsGearDef* held = player != nullptr ? RsGear_HeldBy(player) : nullptr;
    for (int32_t i = 0; i < RsGear_Count(); i++) {
        const RsGearDef* def = RsGear_At(i);
        Addf(lines, "item token=%s id=%d owned=%d button=%s held=%d name=\"%s\"", def->token, def->item, RsGear_Owned(def->item),
             ButtonOf(def->item), def == held || (def->behaviour == RS_GEAR_BOOMERANG && player != nullptr && RsGear_HoldsBoomerang(player)),
             RsTextFile_Name(std::string("gear.") + def->token + ".name", def->name).c_str());
    }
    Addf(lines, "op=list result=ok items=%d arrows=%d quiver=%d", RsGear_Count(), AMMO(ITEM_BOW),
         CUR_CAPACITY(UPG_QUIVER));
    return 0;
}

int32_t Refuse(std::vector<std::string>& lines, const std::string& sub, const char* error) {
    Addf(lines, "op=%s result=error error=%s", sub.c_str(), error);
    return 1;
}

} // namespace

int32_t RsGearConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "list" : args[0];
    if (sub == "list" && args.size() <= 1) {
        return List(lines);
    }
    const bool known = sub == "give" || sub == "take" || sub == "equip" || sub == "unequip";
    if (!known || args.size() < 2 || args.size() > (sub == "equip" ? 3u : 2u)) {
        Addf(lines, "op=%s result=error error=usage usage=list|give_<token>|take_<token>|equip_<token>_[button]|unequip_<token>",
             known ? sub.c_str() : "unknown");
        return 1;
    }
    const RsGearDef* def = RsGear_ByToken(args[1].c_str());
    if (def == nullptr) {
        return Refuse(lines, sub, "unknown_gear");
    }
    if (sub == "give") {
        RsGear_Give(def->item);
    } else if (sub == "take") {
        RsGear_Take(def->item);
    } else if (sub == "unequip") {
        RsGear_Unequip(def->item);
    } else {
        if (gPlayState == nullptr) {
            return Refuse(lines, sub, "no_play");
        }
        const std::string where = args.size() == 3 ? args[2] : "cleft";
        const auto button = std::find(std::begin(kButtons) + 1, std::begin(kButtons) + kEquipTo, where);
        if (button == std::begin(kButtons) + kEquipTo) {
            return Refuse(lines, sub, "bad_button");
        }
        RsGear_Give(def->item);
        RsGear_Equip(def->item, (int32_t)(button - std::begin(kButtons)));
    }
    Addf(lines, "op=%s result=ok item=%s owned=%d button=%s", sub.c_str(), def->token, RsGear_Owned(def->item),
         ButtonOf(def->item));
    return 0;
}

namespace {

const ConsoleSink::Command gearCommand(
    "gear", RsGearConsole_Run,
    "RuneScape weapons that are items of their own, at both ages (sturdy-bassoon#340): list | give <token> | take <token> | "
    "equip <token> [cleft|cdown|cright] | unequip <token>. Try equip magic_shortbow.",
    { { "list|give|take|equip|unequip", Ship::ArgumentType::TEXT },
      { "token", Ship::ArgumentType::TEXT, true },
      { "cleft|cdown|cright", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints gearHints("gear", R"(
list                every piece: is it his, which button, is it in his hand
equip               onto a C button at the age he is now, given first if need be
  magic_shortbow    the RS magic shortbow, a bow at both ages
    cleft           C-left, the default
    cdown           C-down
    cright          C-right
  gear_boomerang    brings back every item it touches
    cleft           C-left, the default
    cdown           C-down
    cright          C-right
unequip             off every button, still his
  magic_shortbow    the RS magic shortbow
  gear_boomerang    the mod's boomerang
give                his to keep
  magic_shortbow    the RS magic shortbow, with a quiver if he has none
  gear_boomerang    the mod's boomerang
take                no longer his
  magic_shortbow    the RS magic shortbow
  gear_boomerang    the mod's boomerang
)");

} // namespace

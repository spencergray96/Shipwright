// RsGearConsole.cpp - the `gear` command (sturdy-bassoon#340). RsGearConsole.h is its reference.

#include "RsGearConsole.h"

#include <algorithm>
#include <iterator>

#include "RsGear.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/rs/items/RsItemIconsLive.h"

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
        Addf(lines, "item token=%s id=%d owned=%d button=%s held=%d", def->token, def->item, RsGear_Owned(def->item),
             ButtonOf(def->item), def == held || (def->behaviour == RS_GEAR_BOOMERANG && player != nullptr && RsGear_HoldsBoomerang(player)));
    }
    Addf(lines, "op=list result=ok items=%d arrows=%d quiver=%d", RsGear_Count(), AMMO(ITEM_BOW),
         CUR_CAPACITY(UPG_QUIVER));
    return 0;
}

int32_t Refuse(std::vector<std::string>& lines, const std::string& sub, const char* error) {
    Addf(lines, "op=%s result=error error=%s", sub.c_str(), error);
    return 1;
}

// args[0] is "icon".
int32_t Icon(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string what = args.size() > 1 ? args[1] : "status";
    if (what == "status" && args.size() <= 2) {
        Addf(lines, "op=icon result=ok watch=%s files=%d watch_reloads=%d", RsItemIconsLive_Watching() ? "on" : "off",
             RsItemIconsLive_Files(), RsItemIconsLive_WatchReloads());
        return 0;
    }
    if (what == "watch" && args.size() == 3 && (args[2] == "on" || args[2] == "off")) {
        RsItemIconsLive_Watch(args[2] == "on");
        Addf(lines, "op=icon_watch result=ok watch=%s files=%d", args[2].c_str(), RsItemIconsLive_Files());
        return 0;
    }
    if (what == "reload" && args.size() <= 3) {
        const std::vector<RsItemIconReload> done = RsItemIconsLive_Reload(args.size() == 3 ? args[2] : "");
        if (done.empty()) {
            return Refuse(lines, "icon_reload", "no_live_file");
        }
        int32_t failed = 0;
        for (const RsItemIconReload& icon : done) {
            const char* variant = icon.ground ? "ground" : "inventory";
            if (icon.error == nullptr) {
                Addf(lines, "icon token=%s variant=%s result=ok", icon.token.c_str(), variant);
            } else {
                failed++;
                Addf(lines, "icon token=%s variant=%s result=error error=%s", icon.token.c_str(), variant, icon.error);
            }
        }
        Addf(lines, "op=icon_reload result=%s reloaded=%d failed=%d", failed == 0 ? "ok" : "error",
             (int32_t)done.size() - failed, failed);
        return failed == 0 ? 0 : 1;
    }
    Addf(lines, "op=icon result=error error=usage usage=icon|icon_reload_[token]|icon_watch_on/off");
    return 1;
}

} // namespace

int32_t RsGearConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "list" : args[0];
    if (sub == "list" && args.size() <= 1) {
        return List(lines);
    }
    if (sub == "icon") {
        return Icon(args, lines);
    }
    const bool known = sub == "give" || sub == "take" || sub == "equip" || sub == "unequip";
    if (!known || args.size() < 2 || args.size() > (sub == "equip" ? 3u : 2u)) {
        Addf(lines, "op=%s result=error error=usage usage=list|give_<token>|take_<token>|equip_<token>_[button]|unequip_<token>|icon",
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
    "equip <token> [cleft|cdown|cright] | unequip <token> | icon [reload [token]|watch on|off]. Try equip magic_shortbow. "
    "icon shows an item icon's new look without a restart (#366).",
    { { "list|give|take|equip|unequip|icon", Ship::ArgumentType::TEXT },
      { "token|reload|watch", Ship::ArgumentType::TEXT, true },
      { "cleft|cdown|cright|on|off|token", Ship::ArgumentType::TEXT, true } });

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
icon                item icons from rs-items-live/, without a restart
  reload            load every live icon now, or name one
    magic_shortbow  only this one; any item icon's token works
  watch             load each live icon as it is written
    on              look once a second, until a restart
    off             stop looking, the default
)");

} // namespace

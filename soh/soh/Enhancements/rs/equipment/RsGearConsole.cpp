// RsGearConsole.cpp - the `gear` command (sturdy-bassoon#340). RsGearConsole.h is its reference.

#include "RsGearConsole.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <utility>

#include "RsArrows.h"
#include "RsGear.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/rs/items/RsItemIconsLive.h"
#include "soh/Enhancements/rs/text/TextFile.h"

extern "C" {
#include "macros.h"
#include "functions.h"
#include "variables.h"
extern PlayState* gPlayState;
s16 func_8001F404(s16 dropId); // z_en_item00.c: what vanilla asks what a drop should be
}

using ConsoleSink::Addf;

namespace {

const char* const kButtons[] = { "b", "cleft", "cdown", "cright", "dup", "ddown", "dleft", "dright" };
constexpr int32_t kEquipTo = 4; // `equip` takes B for a sword and the C buttons for the rest; the D-pad is the Gear page's, with SoH's DpadEquips

const char* ButtonOf(int32_t item) {
    for (int32_t b = 0; b < (int32_t)std::size(kButtons); b++) {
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
             ButtonOf(def->item), def == held || (def->behaviour == RS_GEAR_BOOMERANG && player != nullptr && RsGear_HoldsBoomerang(player)) ||
                 (player != nullptr && def == RsGear_SwordOnB() && RsGear_HoldsSword(player)),
             RsTextFile_Name(std::string("gear.") + def->token + ".name", def->name).c_str());
    }
    Addf(lines, "op=list result=ok items=%d b=%d arrows=%d capacity=%d tier=%d arrow=%s vanilla_arrows=%d", RsGear_Count(), gSaveContext.equips.buttonItems[0],
         RsArrows_Count(), RsArrows_Capacity(), RsArrows_Tier()->tier, RsArrows_Tier()->token, AMMO(ITEM_BOW));
    return 0;
}

int32_t Refuse(std::vector<std::string>& lines, const std::string& sub, const char* error) {
    Addf(lines, "op=%s result=error error=%s", sub.c_str(), error);
    return 1;
}

bool Whole(const std::string& word, int32_t& n) {
    char* end = nullptr;
    n = (int32_t)std::strtol(word.c_str(), &end, 10);
    return !word.empty() && word.size() <= 6 && *end == '\0';
}

const std::pair<const char*, s16> kDropWords[] = {
    { "single", ITEM00_ARROWS_SINGLE }, { "small", ITEM00_ARROWS_SMALL }, { "medium", ITEM00_ARROWS_MEDIUM },
    { "large", ITEM00_ARROWS_LARGE },   { "seeds", ITEM00_SEEDS },
};

// What func_8001F404 makes of one of vanilla's drops, `times` over, for what Link owns and his age now.
void RollDrops(const char* word, s16 drop, int32_t times, std::vector<std::string>& lines) {
    int32_t gear = 0, arrows = 0, seeds = 0, none = 0, other = 0;
    int32_t by[RS_ARROWS_CAPACITY_MAX + 1] = {};
    for (int32_t i = 0; i < times; i++) {
        const s16 given = func_8001F404(drop);
        if (ITEM00_IS_GEAR_ARROWS(given)) {
            gear++;
            by[given - ITEM00_GEAR_ARROWS]++;
        } else if (given == -1) {
            none++;
        } else if (given == ITEM00_SEEDS) {
            seeds++;
        } else if (given == ITEM00_ARROWS_SINGLE || (given >= ITEM00_ARROWS_SMALL && given <= ITEM00_ARROWS_LARGE)) {
            arrows++;
        } else {
            other++;
        }
    }
    std::string amounts;
    for (int32_t n = 1; n <= RS_ARROWS_CAPACITY_MAX; n++) {
        if (by[n] > 0) {
            amounts += (amounts.empty() ? "" : ",") + std::to_string(n) + ":" + std::to_string(by[n]);
        }
    }
    Addf(lines, "op=arrows_roll result=ok drop=%s times=%d age=%s gear_bow=%d vanilla_bow=%d gear=%d arrows=%d seeds=%d "
         "none=%d other=%d amounts=%s", word, times, LINK_IS_ADULT ? "adult" : "child", RsGear_OwnsBow(),
         INV_CONTENT(ITEM_BOW) != ITEM_NONE, gear, arrows, seeds, none, other, amounts.empty() ? "none" : amounts.c_str());
}

// The arrow pickups in the scene: how many each gear one gives, where the last of them is, and how many vanilla ones.
void Pickups(std::string& gear, std::string& at, int32_t& vanilla) {
    vanilla = 0;
    at = "none";
    for (Actor* a = gPlayState != nullptr ? gPlayState->actorCtx.actorLists[ACTORCAT_MISC].head : nullptr;
         a != nullptr; a = a->next) {
        if (a->id != ACTOR_EN_ITEM00) {
            continue;
        }
        if (ITEM00_IS_GEAR_ARROWS(a->params)) {
            gear += (gear.empty() ? "" : ",") + std::to_string(a->params - ITEM00_GEAR_ARROWS);
            at = std::to_string((int32_t)a->world.pos.x) + "," + std::to_string((int32_t)a->world.pos.y) + "," +
                 std::to_string((int32_t)a->world.pos.z);
        }
        vanilla += a->params >= ITEM00_ARROWS_SMALL && a->params <= ITEM00_ARROWS_LARGE;
    }
    if (gear.empty()) {
        gear = "none";
    }
}

// args[0] is "arrows".
int32_t Arrows(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    int32_t n = 0;
    if (args.size() == 2 && Whole(args[1], n)) {
        if (!RsArrows_Set(n)) {
            return Refuse(lines, "arrows", "bad_count");
        }
    } else if (args.size() == 3 && args[1] == "capacity" && Whole(args[2], n)) {
        if (!RsArrows_SetCapacity(n)) {
            return Refuse(lines, "arrows", "bad_capacity");
        }
    } else if (args.size() == 3 && args[1] == "tier" && Whole(args[2], n)) {
        if (!RsArrows_SetTier(n)) {
            return Refuse(lines, "arrows", "unknown_tier");
        }
    } else if (args.size() == 3 && args[1] == "drop" && Whole(args[2], n)) {
        if (gPlayState == nullptr) {
            return Refuse(lines, "arrows", "no_play");
        }
        if (n < 1 || n > RS_ARROWS_CAPACITY_MAX) {
            return Refuse(lines, "arrows", "bad_count");
        }
        // Far enough ahead to be seen before he takes it: it pops a few units off and he takes it from 30 away.
        const Actor& link = GET_PLAYER(gPlayState)->actor;
        Vec3f at = { link.world.pos.x + Math_SinS(link.shape.rot.y) * 90.0f, link.world.pos.y + 10.0f,
                     link.world.pos.z + Math_CosS(link.shape.rot.y) * 90.0f };
        if (Item_DropCollectible(gPlayState, &at, (s16)(ITEM00_GEAR_ARROWS + n)) == nullptr) {
            return Refuse(lines, "arrows", "no_room");
        }
        Addf(lines, "op=arrows_drop result=ok count=%d arrow=%s icon=%d", n, RsArrows_Tier()->token,
             RsArrows_IconFound(n));
        return 0;
    } else if (args.size() == 4 && args[1] == "roll") {
        const auto word = std::find_if(std::begin(kDropWords), std::end(kDropWords),
                                       [&](const auto& w) { return args[2] == w.first; });
        if (word == std::end(kDropWords) || !Whole(args[3], n) || n < 1 || n > 10000) {
            return Refuse(lines, "arrows", "bad_roll");
        }
        RollDrops(word->first, word->second, n, lines);
        return 0;
    } else if (args.size() != 1) {
        Addf(lines, "op=arrows result=error error=usage usage=arrows|arrows_<count>|arrows_capacity_<n>|arrows_tier_<n>|arrows_drop_<count>|"
             "arrows_roll_<single/small/medium/large/seeds>_<times>");
        return 1;
    }
    const RsArrowTier* tier = RsArrows_Tier();
    int32_t icons = 0;
    for (int32_t i = 1; i <= RS_ARROWS_ICONS; i++) {
        icons += RsArrows_IconFound(i);
    }
    std::string gear, at;
    int32_t vanilla;
    Pickups(gear, at, vanilla);
    Addf(lines, "op=arrows result=ok count=%d capacity=%d tier=%d arrow=%s rs_item=%d icons=%d pickups=%s last_at=%s vanilla_pickups=%d "
         "name=\"%s\"", RsArrows_Count(), RsArrows_Capacity(), tier->tier, tier->token, tier->rsItemId, icons,
         gear.c_str(), at.c_str(), vanilla, tier->name);
    return 0;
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
    if (sub == "arrows") {
        return Arrows(args, lines);
    }
    const bool known = sub == "give" || sub == "take" || sub == "equip" || sub == "unequip";
    if (!known || args.size() < 2 || args.size() > (sub == "equip" ? 3u : 2u)) {
        Addf(lines, "op=%s result=error error=usage usage=list|give_<token>|take_<token>|equip_<token>_[button]|unequip_<token>|arrows|icon",
             known ? sub.c_str() : "unknown");
        return 1;
    }
    const RsGearDef* def = RsGear_ByToken(args[1].c_str());
    if (def == nullptr) {
        return Refuse(lines, sub, "unknown_gear");
    }
    // A sword put by while a horse or a game has B comes off once B is his again: what would go in its place there is the
    // button's status, and none reads as a Deku Stick.
    if ((sub == "take" || sub == "unequip") && RsGear_SwordOnB() == def &&
        gSaveContext.equips.buttonItems[0] != def->item) {
        return Refuse(lines, sub, "b_in_use");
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
        const bool sword = RsGear_IsSword(def->item) != 0;
        const std::string where = args.size() == 3 ? args[2] : sword ? "b" : "cleft";
        const auto button = std::find(std::begin(kButtons), std::begin(kButtons) + kEquipTo, where);
        if (button == std::begin(kButtons) + kEquipTo || (button == std::begin(kButtons)) != sword) {
            return Refuse(lines, sub, "bad_button");
        }
        RsGear_Give(def->item);
        if (!RsGear_Equip(def->item, (int32_t)(button - std::begin(kButtons)))) {
            return Refuse(lines, sub, "b_in_use");
        }
    }
    Addf(lines, "op=%s result=ok item=%s owned=%d button=%s", sub.c_str(), def->token, RsGear_Owned(def->item),
         ButtonOf(def->item));
    return 0;
}

namespace {

const ConsoleSink::Command gearCommand(
    "gear", RsGearConsole_Run,
    "RuneScape weapons that are items of their own, at both ages (sturdy-bassoon#340): list | give <token> | take <token> | "
    "equip <token> [b|cleft|cdown|cright] | unequip <token> | arrows [<count>|capacity <n>|tier <n>|drop <count>|roll <drop> <times>] | "
    "icon [reload [token]|watch on|off]. Try equip magic_shortbow. arrows are the gear bows' own (#366). "
    "icon shows an item icon's new look without a restart (#366).",
    { { "list|give|take|equip|unequip|arrows|icon", Ship::ArgumentType::TEXT },
      { "token|count|capacity|tier|drop|roll|reload|watch", Ship::ArgumentType::TEXT, true },
      { "b|cleft|cdown|cright|number|small|medium|large|on|off|token", Ship::ArgumentType::TEXT, true },
      { "times", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints gearHints("gear", R"(
list                every piece: is it his, which button, is it in his hand
equip               onto a button at the age he is now, given first if need be
  magic_shortbow    the RS magic shortbow, a bow at both ages
    cleft           C-left, the default
    cdown           C-down
    cright          C-right
  gear_boomerang    brings back every item it touches
    cleft           C-left, the default
    cdown           C-down
    cright          C-right
  dragon_scimitar   the RS dragon scimitar, a sword at both ages
    b               B, the default and a sword's only button
unequip             off every button, still his
  magic_shortbow    the RS magic shortbow
  gear_boomerang    the mod's boomerang
  dragon_scimitar   the RS dragon scimitar; his own sword is back on B
give                his to keep
  magic_shortbow    the RS magic shortbow, which shoots gear arrows
  gear_boomerang    the mod's boomerang
  dragon_scimitar   the RS dragon scimitar
take                no longer his, until the save is next loaded
  magic_shortbow    the RS magic shortbow
  gear_boomerang    the mod's boomerang
  dragon_scimitar   the RS dragon scimitar; his own sword is back on B
arrows              what the gear bows shoot: how many, what kind
  <count>           have this many
  capacity <n>      carry up to this many, 1 to 99
  tier <n>          the kind unlocked; the count carries over
    0               rune arrows
    99              debug: a kind with no model or icons
  drop <count>      a pickup of this many, just ahead of Link
  roll              what a vanilla drop becomes for him now, counted
    single <times>  one arrow
    small <times>   vanilla's 5
    medium <times>  vanilla's 10
    large <times>   vanilla's 30
    seeds <times>   Deku seeds, an adult's small arrows
icon                item icons from rs-items-live/, without a restart
  reload            load every live icon now, or name one
    magic_shortbow  only this one; any item icon's token works
  watch             load each live icon as it is written
    on              look once a second, until a restart
    off             stop looking, the default
)");

} // namespace

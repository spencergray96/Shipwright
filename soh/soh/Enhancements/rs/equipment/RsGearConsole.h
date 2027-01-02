#ifndef SOH_RS_GEAR_CONSOLE_H
#define SOH_RS_GEAR_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The `gear` console command, and `agenttest gear` (each line a `rs_gear <line>` marker): RsGear.h's items, which the
// Gear page equips in play (sturdy-bassoon#340). `args[0]`:
//   list | (none)            a line each: `item token=magic_shortbow id=158 owned=1 button=cleft held=0
//                            name="Magic Shortbow"`, then `op=list result=ok items=<n> b=<item> arrows=<n> capacity=<n> tier=<n>
//                            arrow=<token> vanilla_arrows=<n>`: the gear bows' own arrows (RsArrows.h), then the vanilla
//                            bow's count. `b` is the item number on B, gear or not. `button` is this age's (b, dup, ddown, dleft and dright too), or none
//   give <token>             his to keep
//   take <token>             no longer his, and off every button at both ages. The next load gives it back while RsGear.cpp's
//                            kOnEverySave names it
//   equip <token> [b|cleft|cdown|cright]
//                            on that button of the age he is now, given first if it is not his: a sword on b and nowhere
//                            else, the rest on a C button (C-left by default), or `error=bad_button`. What was there comes
//                            off; the Items page puts it back, or for b the Equipment page. `error=b_in_use` while a horse
//                            or a game has lent B to something else, for take and unequip too
//   unequip <token>          off every button at both ages, still his. Off b, the vanilla sword he had chosen is back
//   arrows                   the gear bows' arrows: `op=arrows result=ok count=<n> capacity=<n> tier=<n> arrow=<token>
//                            rs_item=<id> icons=<0-5> pickups=<n,n,..|none> last_at=<x,y,z|none> vanilla_pickups=<n> name="<name>"`. `icons` is how
//                            many of the tier's five are packed, `pickups` what each gear arrow drop in the scene gives, `last_at` where the last one is, and
//                            `vanilla_pickups` how many of vanilla's arrow drops are there
//   arrows <count>           have this many, 0 to the capacity, or `error=bad_count`; then the line above
//   arrows capacity <n>      1 to 99, or `error=bad_capacity`; the count comes down to it
//   arrows tier <n>          unlock that kind, or `error=unknown_tier`. 0 is the rune arrow, 99 a debug one with no assets
//   arrows drop <count>      a pickup, 90 units ahead of him, popping out as an enemy's would:
//                            `op=arrows_drop result=ok count=<n> arrow=<token> icon=<0|1>`, or `error=bad_count|no_play|no_room`
//   arrows roll <single|small|medium|large|seeds> <times>
//                            asks what decides every drop what it makes of this vanilla one, up to 10000 times, for his age
//                            and bows now, dropping nothing: `op=arrows_roll result=ok drop=<word> times=<n> age=<adult|child>
//                            gear_bow=<0|1> vanilla_bow=<0|1> gear=<n> arrows=<n> seeds=<n> none=<n> other=<n>
//                            amounts=<count>:<times>,..`, or `error=bad_roll`
//   icon                     `op=icon result=ok watch=on|off files=<n> watch_reloads=<n>`: the live item icons
//                            (rs/items/RsItemIconsLive.h, #366), for ANY item with an RS icon, not only gear
//   icon reload [token]      loads the live files now, all or one token's: a line each,
//                            `icon token=<token> variant=inventory|ground result=ok`, or `result=error error=not_packed`
//                            (mods/rs-items.o2r has no such icon), `unreadable`, `bad_size` or `bad_texture`; then
//                            `op=icon_reload result=ok reloaded=<n> failed=<n>`. rc=1 when any failed, or with
//                            `error=no_live_file` when there is none
//   icon watch on|off        `op=icon_watch result=ok watch=on files=<n>`. On, a file written from then on is loaded within
//                            a second, paused or not, and leaves the marker
//                            `rs_gear event=icon_reload token=<token> variant=<v> result=ok`. Off at every start
// Taking gear arrows, by hand or not, leaves the marker
// `rs_gear event=arrows_gain count=<n> added=<n> total=<n> capacity=<n> arrow=<token>`.
// rc=1 with `error=unknown_gear`, `error=bad_button`, `error=b_in_use`, `error=no_play` (equip, with no save loaded) or `error=usage`.
int32_t RsGearConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_GEAR_CONSOLE_H

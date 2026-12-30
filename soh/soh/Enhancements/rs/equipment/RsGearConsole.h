#ifndef SOH_RS_GEAR_CONSOLE_H
#define SOH_RS_GEAR_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The `gear` console command, and `agenttest gear` (each line a `rs_gear <line>` marker): RsGear.h's items, which the
// Gear page equips in play (sturdy-bassoon#340). `args[0]`:
//   list | (none)            a line each: `item token=magic_shortbow id=158 owned=1 button=cleft held=0`, then
//                            `op=list result=ok items=<n> arrows=<n> quiver=<n>`. `button` is this age's (dup, ddown, dleft and dright too),
//                            or none
//   give <token>             his to keep. A bow brings a quiver of 30 when he has none
//   take <token>             no longer his, and off every button at both ages
//   equip <token> [cleft|cdown|cright]
//                            on that C button (C-left by default) of the age he is now, given first if it is not his.
//                            What was there comes off; the Items page puts it back
//   unequip <token>          off every button at both ages, still his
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
// rc=1 with `error=unknown_gear`, `error=bad_button`, `error=no_play` (equip, with no save loaded) or `error=usage`.
int32_t RsGearConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_GEAR_CONSOLE_H

#ifndef SOH_RS_GEAR_CONSOLE_H
#define SOH_RS_GEAR_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The `gear` console command, and `agenttest gear` (each line a `rs_gear <line>` marker): RsGear.h's items, which the
// Gear page equips in play (sturdy-bassoon#340). `args[0]`:
//   list | (none)            a line each: `item token=magic_shortbow id=158 owned=1 button=cleft held=0
//                            name="Magic Shortbow"`, then `op=list result=ok items=<n> arrows=<n> quiver=<n>`. `button`
//                            is this age's (dup, ddown, dleft and dright too), or none
//   give <token>             his to keep. A bow brings a quiver of 30 when he has none
//   take <token>             no longer his, and off every button at both ages
//   equip <token> [cleft|cdown|cright]
//                            on that C button (C-left by default) of the age he is now, given first if it is not his.
//                            What was there comes off; the Items page puts it back
//   unequip <token>          off every button at both ages, still his
// rc=1 with `error=unknown_gear`, `error=bad_button`, `error=no_play` (equip, with no save loaded) or `error=usage`.
int32_t RsGearConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_GEAR_CONSOLE_H

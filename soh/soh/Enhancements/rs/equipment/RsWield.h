#ifndef SOH_RS_WIELD_H
#define SOH_RS_WIELD_H

#include <stdint.h>
#include <string>
#include <vector>

// An RS item in Link's hand in place of the vanilla one, at both ages (sturdy-bassoon#340).
//
// Drawn on its own, under the hand limb's matrix, beside vanilla's empty fist: the VB_PLAYER_OVERRIDE_LIMB_DRAW hook
// swaps the whole "hand holding a bow" list for a two-part one (the fist, then the item under its fit). No vanilla
// table is touched, no hand is redrawn, and Player still thinks he holds the bow, so aiming, ammo and arrows are his.
//
// The item is mods/rs-props-rs_wield_<token>.o2r, packaged by the build from soh/soh/custom/rs_equipment/. Its `.fit`
// file holds a matrix for each age, and a bow's string and arrow; sturdy-bassoon's tools/props/scripts/equip_fit.py
// composes them from the list's `equip` block and says what they mean. A new fit needs a repackage and a
// restart, not a compile.
//
// Which item: the CVar below, a token, empty for vanilla's.
#define CVAR_RS_WIELD_BOW CVAR_ENHANCEMENT("RsWieldBow")

// The `wield` console command, and `agenttest wield` (each line an `rs_wield <line>` marker). `args[0]`:
//   status        op=status result=ok bow=<token|vanilla> loaded=<0|1> fists=<n> first_person=<n> strings=<n>
//                 arrows=<n> arrow_at=<x>,<y>,<z> arrow_moved=<n> arrow_up=<n> roll=<carried>,<aimed>,<drawn>,<string> roll_now=<degrees>
//                 stretch=<percent> bend=<degrees>
//                 `loaded` is whether the archive gave a list and a fit. The counts are draws since the item was last
//                 chosen: the hand with the item, how many of those were in first person, the bowstring, and the
//                 nocked arrows slid clear of the wood. They are how a run with nobody watching tells that it drew.
//                 `arrow_at` is where the last nocked arrow passed the wood, in the hand limb's units, before it was
//                 moved `arrow_moved` aside and `arrow_up` up the grip: what a list's `arrow` is set from. `roll` is this
//                 age's, as `roll` below names them, and `roll_now` what was drawn last, which eases between them
//   bow <token>   hold that item in place of the bow and the slingshot, and save it. rc=1 error=not_found when no
//                 mounted archive has it, and what was held stays
//   bow vanilla   vanilla's again
//   roll <name> <deg>
//                 try another roll about the grip than the list's, -180 to 180, at both ages, until a restart or the
//                 next `bow`: to find a list's `roll` by eye. The name is carried (third person), aimed (first
//                 person, no arrow) or drawn (an arrow back, in either); or string, the bowstring's lower end
//                 while aimed. rc=1 error=bad_degrees otherwise
//   roll list     the list's own rolls, stretch, bend and arrow again
//   stretch <percent>, bend <degrees>
//                 try another first-person shape than the list's `shape`, -45 to 45, for as long as a roll: the item
//                 longer along the grip, and each arm turned back toward him. rc=1 error=bad_number otherwise
//   arrow <units> try another `arrow` than the list's, -600 to 600, for as long as a roll: how far to the palm's side
//                 of the fist's middle a nocked arrow passes the wood. rc=1 error=bad_number otherwise
// Returns 0 when it ran, 1 on a refusal.
int32_t RsWieldConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_WIELD_H

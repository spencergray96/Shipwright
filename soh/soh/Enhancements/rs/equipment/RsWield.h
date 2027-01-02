#ifndef SOH_RS_WIELD_H
#define SOH_RS_WIELD_H

#include <stdint.h>
#include <string>
#include <vector>

// How the RS gear in Link's hand is drawn, at both ages (sturdy-bassoon#340). What he holds is RsGear.h's question.
//
// Drawn on its own, under the hand limb's matrix, beside vanilla's empty fist: the VB_PLAYER_OVERRIDE_LIMB_DRAW hook
// swaps the whole "hand holding a bow" list for a two-part one (the fist, then the item under its fit). No vanilla
// table is touched, no hand is redrawn, and the vanilla bow and slingshot are drawn as ever.
//
// A SWORD (#367) is drawn the same way in the left fist, and by the same hook on his back. Vanilla has one list there for
// scabbard, sword and shield; with a gear sword on B his back shows the shield alone, cut out of vanilla's own list, and the
// sword itself while it is put away. As he puts it away it is turned over in his fist, so that it leaves his hand lying as it
// will on his back. The scroll's Link has it too. Young Link's Deku Shield is vanilla's own list for a child with no sword.
//
// The item is mods/rs-props-rs_wield_<token>.o2r, packaged by the build from soh/soh/custom/rs_equipment/. Its `.fit`
// file holds a matrix for each age, a sword's on his back, a bow's string, and how its arrow lies and which it is; sturdy-bassoon's tools/props/scripts/equip_fit.py
// composes them from the list's `equip` block and says what they mean. A new fit needs a repackage and a
// restart, not a compile.
//
// THE ARROW a gear bow nocks and shoots (#366) is the unlocked tier's (RsArrows.h): mods/rs-props-rs_arrow_<token>.o2r,
// or while that is missing the one the bow's list names (`shoots`). It has a `.fit` of its own that lays it over
// vanilla's arrow mesh, tip on tip. Only the mesh is swapped, inside vanilla's skeleton (VB_EN_ARROW_DRAW_MODEL): where
// it is, its trail, what it hits, and every arrow another bow shoots are untouched. With neither archive it is
// vanilla's.

// The `wield` console command, and `agenttest wield` (each line an `rs_wield <line>` marker). `args[0]`:
//   status        op=status result=ok held=<token|none> loaded=<0|1> fists=<n> first_person=<n> swords=<n>
//                 backs=<n> portraits=<n> strings=<n>
//                 arrows=<n> shoots=<token|vanilla> arrow_models=<n> arrow_at=<x>,<y>,<z> arrow_moved=<n> arrow_up=<n> arrow_met=<x>,<y>,<z> roll=<carried>,<aimed>,<drawn>,<string> roll_now=<degrees>
//                 stretch=<percent> bend=<degrees> slim=<percent> lean=<degrees> left=<units>
//                 `loaded` is whether the archive gave a list and a fit. The counts are draws since the game
//                 started: the hand with the item, how many of those were in first person, the bowstring, and the
//                 nocked arrows slid clear of the wood. `swords` is the left fist with a gear sword, `backs` that sword put
//                 away, `portraits` either on the scroll's Link. `shoots` is the arrow this bow draws, vanilla when its archive is
//                 missing, and `arrow_models` how often one was drawn, held, flying or stuck. They are how a run with nobody watching tells that it drew.
//                 `arrow_at` is where the last nocked arrow passed the wood, in the hand limb's units, before it was
//                 moved `arrow_moved` aside and `arrow_up` up the grip: what a list's `arrow` is set from. `arrow_met` is
//                 where in the world the last one loosed stuck; one that glanced off an enemy is followed as it falls. `roll` is this
//                 age's, as `roll` below names them, and `roll_now` what was drawn last, which eases between them
//   roll <name> <deg>
//                 try another roll about the grip than the list's, -180 to 180, at both ages, until a restart:
//                 to find a list's `roll` by eye. The name is carried (third person), aimed (first
//                 person, no arrow) or drawn (an arrow back, in either); or string, the bowstring's lower end
//                 while aimed. rc=1 error=bad_degrees otherwise
//   roll list     the list's own rolls, shape and arrow again
//   stretch <percent>, bend <degrees>, slim <percent>, lean <degrees>
//                 try another first-person shape than the list's `shape`, -45 to 45, for as long as a roll: the item
//                 longer along the grip, each arm turned back toward him, narrower across, and its top tipped
//                 toward the palm's side. rc=1 error=bad_number otherwise
//   left <units>  draw both his arms and all they hold this far to his left in first person, -600 to 600 limb units (100
//                 is one of the world's), for as long as a roll. Where he aims and shoots stays. rc=1 error=bad_number
//   arrow <units> try another `arrow` than the list's, -600 to 600, for as long as a roll: how far to the palm's side
//                 of the fist's middle a nocked arrow passes the wood. rc=1 error=bad_number otherwise
// Returns 0 when it ran, 1 on a refusal.
int32_t RsWieldConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_WIELD_H

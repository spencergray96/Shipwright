#ifndef SOH_RS_BOAT_CONSOLE_H
#define SOH_RS_BOAT_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// Lake Hylia's boat (sturdy-bassoon#256): the issue's first test water, a large vanilla waterbox, so no scene
// work. On by default while the prototype lives on its branch, so a human trying the branch finds a boat there. The
// sailmaker (#287) stands on the shore under the same switch. CVAR_ENHANCEMENT is soh/cvar_prefixes.h's.
#define CVAR_RS_BOAT_LAKE_HYLIA CVAR_ENHANCEMENT("RsBoatLakeHylia")

// The one renderer behind both console surfaces for Rs_Boat (sturdy-bassoon#256), RsFireConsole's
// arrangement: the human `boat ...` command joins `lines` into the ImGui console, and `agenttest boat ...`
// writes each as its own `[agenttest] rs_boat <line>` marker.
//
// Boats are numbered OLDEST FIRST (`idx`), so spawning another never renumbers the ones already there. A
// command that takes `[<idx>]` defaults to 0.
//
// `args[0]` is the subcommand:
//   list            one `boat idx=<i> kind=<skiff|sloop|raft> x= y= z= yaw=<binang> speed=<x100> top=<x100>
//                   throttle=<x100>
//                   tiller=<x100> rudder=<x100> helm=0|1 on_water=0|1 surface=<y> blocked=<none|no_water|shallow|wall|headroom>
//                   blocks=<n> touch=<same names> touches=<n> lift=<x100> floor_low=<x100> link_on=0|1
//                   helm_dist=<n> cam=0|1 map_arrow=<drawn|controls|out_of_view|no_minimap> wake_rings=<n> wake_held=<n>
//                   facilities=<names, comma-separated|-> facility_polys=<n> owned=0|1 cull=0|1 drawn=0|1 reach=<n>
//                   facility_poses=<name>:<pose>[/<pose>],...|- catcher=idle|active`
//                   line per live boat, then `op=list result=ok count=<n> link_x= link_y= link_z= link_yaw=
//                   link_floor_bg=<n>
//                   link_input_disabled=0|1 link_swimming=0|1 link_can_take_helm=0|1 tiller_in_reach=0|1
//                   link_focus_boat=0|1 a_label_check=0|1 a_label=<DO_ACTION_*>
//                   link_ledge=<climb type>/<delay ticks>/<ledge height> link_lin=<x100> drive_ticks=<n>
//                   hud=<hidden|not_steering|steering|steering_balloon>`.
//                   top: the top speed in use (RsBoat_TopSpeed); throttle: what the helm asked for last tick
//                   (-100..100); rudder: the drawn rudder's deflection, the tiller ahead and mirrored astern
//                   (-100..100); blocked: why the last move was
//                   refused (RsBoatBlock), blocks: refused moves since spawn; touch: what the last move that was
//                   pushed off the shore had met, touches: such moves since spawn; lift: how far the hull is
//                   raised this tick to keep its rocking floor dry, floor_low: the floor's lowest drawn point
//                   over the water (never under RS_BOAT_FLOAT_MARGIN while afloat);
//                   link_on: Link is standing on that boat's deck; helm_dist: Link's xz distance from its
//                   tiller; cam: the steering camera holds the view; link_swimming: PLAYER_STATE1_IN_WATER;
//                   link_can_take_helm: Link is free to take a helm (RsSteer_LinkCanTake; someone
//                   offering to talk does not count); tiller_in_reach: A would take one now, any talker
//                   outbid (RsBoat_TillerInReach); link_focus_boat: Z is locked on to a boat;
//                   a_label_check: the A button reads "Check"; a_label: its do-action id (0 is none, as at
//                   the helm); link_ledge: Player's ledgeClimbType, ledgeClimbDelayTimer and yDistToLedge (a
//                   wall Link pushes into: what he would climb, how long he has pushed, how high its top is);
//                   link_lin: his linearVelocity; hud: what the steering label drew on the last frame (RsBoatHud.h);
//                   facilities: the fitted ones drawn (#288), facility_polys their collision; owned: the player's;
//                   cull: the draw cull may leave it out (#293, RsBoat_CullApplies: 0 aboard, at the helm, with test
//                   water up or `cull off`); drawn: it was drawn on the last frame (RsBoat_Drawn: 0 when the cull left
//                   it out); reach: its cull radius (RsBoat_KindReach); facility_poses: the pose each fitted facility's
//                   flipbook copies drew on the last frame (#291: a hook's, an active catcher's; `/` before a second
//                   copy's), the pose count meaning its rest pose, "-" for none drawn (culled, or every one still);
//                   catcher: the kind's wind catcher's state (`catcher`);
//                   map_arrow: what the last minimap draw did with that boat's blue arrow (RsVehicleMinimap.h):
//                   drawn, or left out because Link holds its helm, out_of_view when drawn wholly past the RS
//                   minimap's circle (#306), or no_minimap when none was drawn;
//                   wake_rings: wake rings and splashes it has spawned (#268), wake_held: ones held back because the
//                   effect pool was down to the wake's reserve
//   spawn [<x> <z> [<yaw>]]
//                   puts a boat of the `kind` kind down: at (x, z), or 220 units in front of Link facing his
//                   way, on the water's surface there. `op=spawn result=ok idx=<i> x= y= z= yaw=`
//   probe <x> <z>   what a boat would read there: `op=probe result=ok x= z= water=0|1 surface=<y> floor=<y>
//                   depth=<surface - floor>`. For finding a shore, or a spot deep enough to spawn one. Every
//                   boat's collision counts as floor, so probe away from them
//   water <x0> <z0> <x1> <z1> <y> | water clear
//                   adds a waterbox to the loaded scene for this visit (a grid-tool map has none), surface y over
//                   that xz rectangle, in every room; every boat draws its surface as a translucent sheet. A
//                   second `water` replaces the first. Coordinates within +-16000. A scene load or `water clear`
//                   takes it away. `op=water result=ok x0= z0= x1= z1= y= boxes=<n>` (boxes: the scene's own plus
//                   this one); `op=water result=ok cleared=0|1`
//   board [<idx>]   stands Link at the boat's tiller, a few units above the deck: what walking or climbing aboard
//                   does, for a loop that cannot steer Link across the water. `op=board result=ok x= y= z=`
//   helm on|off [<idx>]
//                   takes or lets go of the helm as A and B do. `op=helm result=ok helm=0|1`. At the helm the
//                   stick drives: pushed ahead by how far (in full within 45 degrees of straight up, fading to
//                   nothing at 70), pulled back reverses the same way (30 and 55), and its left-right turns
//   drive <throttle> <turn> <ticks>
//                   for the next <ticks> ticks (0..1200) the boat at the helm reads throttle and turn (each
//                   -1..1, turn + is left) instead of the pad; `drive 0 0 0` hands it back at once.
//                   `op=drive result=ok throttle=<x100> turn=<x100> ticks=<n>`
//   lakehylia [on|off]
//                   whether Lake Hylia gets a boat on entry (saved; default on while the prototype is on its
//                   branch). `op=lakehylia result=ok setting=on|off`
//   lakelevel [full|drained]
//                   sets or clears EVENTCHKINF_RAISED_LAKE_HYLIA_WATER, the flag that fills Lake Hylia for an adult
//                   Link (a child always has the full lake). Read on scene load, so it shows on the next entry;
//                   kept by `agenttest save <n>`. `op=lakelevel result=ok raised=0|1 adult=0|1 in_lake=0|1`
//   cam [on|off|default] | cam height|dist|ease <n>
//                   the steering camera (saved): on or off, the eye's height over the deck (-20..600, default
//                   120), its distance behind Link (80..1000, default 240), and how much of the way to its target
//                   it moves a tick, in percent (5..100, default 25; 100 is a snap). Read every tick, so a change
//                   shows at the helm at once. `op=cam result=ok cam=on|off height= dist= ease=`. Works with no
//                   scene loaded
//   hud [on|off]    the "Not steering" / "Steering boat" label under the C buttons (saved, default on; it also
//                   says "Steering balloon" at a balloon's controls, #274, and `off` hides that too).
//                   `op=hud result=ok hud=on|off shown=<hidden|not_steering|steering|steering_balloon>`. Works with no
//                   scene
//   climb [hop|hands]
//                   how Link gets from the deck onto a rail, by pushing into it (saved): `hands`, the default (#262,
//                   the owner's pick), the hands-on climb a prop and a covered bow get, after 0.3 s and landing half
//                   as far again onto the rail top; or `hop`, the boat's hop after 0.6 s. A covered bow climbs
//                   hands-on either way.
//                   `op=climb result=ok climb=hop|hands`. Works with no scene
//   kind [skiff|sloop|raft]
//                   the hull Lake Hylia's boat and `spawn` put down (saved, default skiff). In Lake Hylia, with
//                   `lakehylia` on, every boat is killed and the lake's own put back at its spot as the new kind.
//                   `op=kind result=ok kind= polys=<n> respawned=0|1` (polys: the kind's collision triangles, 0
//                   before one has spawned). Works with no scene
//   tune [default] | tune <knob> <value>
//                   the handling (saved, read every tick): fwd (top speed ahead, units a tick, for every kind;
//                   0, the default: each kind's own, skiff 14, sloop 12, raft 10), rev (top speed astern as a
//                   share of the top speed in use; 0.25), accel and drag (speed gained, or lost coasting, a tick;
//                   0.25 and 0.15), brake (speed lost a tick while the stick opposes the motion; 0.4), turnstill
//                   and turnmove (binang a tick at full tiller standing still, and added at the kind's default top
//                   speed, for every kind; 0, the default: each kind's own, raft 300 + 200, skiff 220 + 230, sloop
//                   200 + 121; a faster top speed turns faster in step, keeping the kind's full-speed circle),
//                   steps (0, the default: the throttle follows the stick smoothly; n: n steps). A fit-out's
//                   hull or sails may set a kind's top speed or accel instead (boats/RsBoatFit.h); fwd still
//                   overrides it. `op=tune result=ok fwd= rev= accel= drag= brake= turnstill= turnmove=
//                   steps=`. Works with no scene
//   wake [default|reset] | wake <knob> <value> | wake slots [<n>|default]
//                   the trail a moving boat leaves (#268; saved, read as each ring is due; RsBoat.h's
//                   RsBoatWakeKnob): on (1), spacing (units between rings, 24), size (times the hull's own, 1), grow
//                   (how many times its first size a ring grows at top speed, 5), lines (1 or 2, 2), bow (the bow
//                   wave, 1), foam (share of top speed for a stern splash, 0.9; 0 none), reserve (effect slots
//                   kept free for everything else, 20). `op=wake result=ok on= spacing= size= grow= lines= bow= foam=
//                   reserve= pool_size=<n> pool_used=<n> pool_peak=<n> ripples=<n> wake=<n> yielded=<n> evicted=<n>
//                   refused=<n> rings=<n> held=<n> types=<id>:<n>,...`: the soft-sprite pool as it stands (its slots,
//                   those in use, the most alive at the end of a tick since the scene loaded or `wake reset`, the
//                   water rings in use, the wake's own in use), EffectSs_FindSlot's counts since the game started
//                   (slots a wake effect handed over, slots taken from any other live effect, spawns that found none:
//                   evicted and refused are the game's own effects failing), every boat's wake_rings and wake_held
//                   summed, and the slots in use by EFFECT_SS_* id. The pool reads 0 with no scene; the knobs work
//                   anyway. `wake reset` zeroes pool_peak (`op=wake result=ok reset=1 pool_size= ...`).
//                   `wake slots [<n>|default]` sets the pool's size, 85..512, or clears it back to 160 (saved; z_play.c
//                   reads it at each scene load, so it shows on the next): `op=wake result=ok slots=<n, 0 unset>
//                   set=0|1 pool_size= ...`, pool_size being the scene's table as loaded
//   contact [<idx>] what the boat's outline meets where it is now: `op=contact result=ok deepest=<none|no_water|
//                   shallow|wall|headroom> points= <reason>:<depth>@<push x>,<push z> ...`, one entry per probe in
//                   trouble, depth in world units and the push a unit vector x100 on the world axes. Empty
//                   `points=` is a hull that fits. The first thing to read when a boat stops where it should not
//   still [on|off]  every boat level at its float height, no bob or rock (#262; a test aid, not saved).
//                   `op=still result=ok still=on|off`
//   footing [reset [<actor>]]
//                   how far a rider has moved against the hull as drawn while standing on a boat, since `reset`:
//                   Link, or the first live copy of an actor (an ActorDB name). `op=footing result=ok smoothrock=
//                   actor=<id, 0 Link> ticks=<n> x_range= y_range= z_range= table_y_range= floor_y_range= at=<x/y/z>`,
//                   lengths in thousandths of a unit, `floor_y` the height its circle shadow is drawn at. ticks=0: it
//                   has not stood on a boat since, or there is none. `error=unknown_actor`.
//   shade [reset|dump]
//                   the light on the last drawn hull, frame by frame (#360; a test aid). `reset` starts recording, up to
//                   4096 drawn frames, each tick's last one left out. `op=shade result=ok frames=<n> ticks=<n>
//                   light_changes=<n> point_frames=<n> tilt_step=<n> light_step=<n>`: frames whose lights differed
//                   from the frame before, frames with a point light on the hull, and the most a face's light moved
//                   between two frames by the tilt alone and by the lights alone, in hundredths of a level of 255.
//                   `dump` also writes every frame to boat-shade.csv in the game's folder (reason=write_failed)
//   cull [on|off]   the draw cull (#293): on, the default, a boat nobody is aboard draws only when some part of it
//                   can be on screen; off, every boat draws every frame wherever it is, as before (an A/B for the
//                   agent loop, not saved). `op=cull result=ok cull=on|off`; list's cull= and drawn= per boat
//   catcher [idle|active [<kind>]]
//                   each kind's wind catcher (#291, not saved): idle, RS's idle catcher with its mote hidden (the
//                   default), or active, its cups and stored mote spinning, for one kind or every kind.
//                   `op=catcher result=ok skiff=idle|active sloop= raft=`
//   shadow [feet|circle|draped|default|reset] | shadow size <5..100> | shadow anchor [auto|hull|link] | shadow trace
//                   Link's shadow over a boat (#267, saved; RsVehicleShadowMode): his feet shadows, vanilla's flat circle,
//                   or draped over the drawn deck (the default); its size in percent of his shadow scale (30). reset
//                   zeroes the draped draw's counters. `op=shadow result=ok mode= size= age=<ticks since its last
//                   draw, -1 none> kind= radius= feet_over=<his feet over the drawn deck under him, -999 none> lit=
//                   faces= tris= drawn= held= lowest_drawn=`: that draw's corners with any shade, the hull faces it
//                   fell on (clipped to its square) and the triangles drawn; since reset, draws, draws held
//                   back (no drawn deck under him or his feet under it: climbing) and the lowest feet_over a draw
//                   had; anchor= where its pieces are built (RsVehicleShadowAnchor, saved; default clears it with the
//                   rest), glide= whether the last draw was built relative to him, dropped= faces it left out past
//                   its corner cap. The rest is everyone else aboard (#363), over the last tick a vehicle drew: riders=
//                   shadows drawn, rider_tris=, rider_us= CPU time, rider_radius= and rider_feet_over= the last one's,
//                   riders_refused= past RS_VEHICLE_SHADOW_RIDERS. In feet or circle they have vanilla's circle.
//                   Works with no scene. `trace` prints the last RS_VEHICLE_SHADOW_TRACE draws instead, one line each:
//                   `t=<frame> x= y= z= deck= under= str= speed= tris= climb=<0|1> glide=<0|1>`, a row each tick it
//                   drew (tris), was held back (tris=-1) or was not drawn with him aboard the tick before (tris=-2:
//                   deck= is then his floor's bgId, under= his bgCheckFlags, str= the mode)
//   clear           kills every boat. `op=clear result=ok killed=<n>`. The player's own come back when their scene
//                   next loads: the save still has them out (boats/RsBoatDock.h)
//
//   fitout | upgrades | build | grant | look | own | fit
//                   the save's boats (#263): boats/RsBoatFitConsole.h has them
//
//   where           where each of the player's boats is (#282), one line a kind, then a summary:
//                   `boat_where kind= owned=0|1 state=stowed|docked|abandoned|? out=0|1 scene=<SCENE_*|-> in_scene=0|1
//                   spawned=0|1 drawn=0|1 x= z= yaw= dock=<idx|-1> dist=<to Link, -1 when not in this scene>
//                   stranded=0|1 refused=0|1 fee=<rupees>` (drawn: its boat was drawn on the last frame, 0 culled or
//                   not spawned; #293), then `op=where result=ok scene= docks=<n> boats=<live boats>
//                   dyna_polys=<used>/<pool> dyna_vtx=<used>/<pool> rupees=`. Works with no scene (the store only)
//   docks           the piers in this scene, earliest-spawned first: `dock idx= interaction= x= y= z= facing=
//                   radius= skiff_mooring_x= skiff_mooring_z= mooring_yaw= docked=<kinds, as raft+sloop|none>`, then `op=docks
//                   result=ok count=`
//   stow <kind>|all a test aid, no rules: the kind back to stowed wherever it is. `op=stow result=ok stowed=<n>`
//   place <kind> <x> <z> [<yaw>]
//                   a test aid, no rules: the player's boat of the kind put down at (x, z) in this scene, facing yaw
//                   (default 0), wherever it was, as if sailed there; for spots a test cannot sail to exactly (a point
//                   equally near two moorings). Refused when the kind is not owned or the spot fails a spawn's checks
//                   (`error=not_owned|no_water|dyna_pool`). `op=place result=ok kind= x= z= yaw= dock=<idx|-1>`
//   takeout|putaway|fetch <kind> [<dock>]
//                   what a pier does, at the dock index given, else the pier Link is talking to, else dock 0:
//                   `op=<verb> result=ok|refused kind= state= reason=<RsBoatDock_ResultName>`. Each also writes
//                   the `rs_boat event=<verb> kind= result= dock= fee= rupees= state= x= z= yaw=` marker
//
// Refusals, each with rc 1:
//   op=boat result=error error=no_scene      no play state (title screen, file select); lakehylia, cam,
//                                            hud, kind, tune, wake, still, cull and shadow still work
//   op=cam result=error error=bad_value height=..  dist=.. ease=..
//                                            a knob not named, or a value outside its range
//   op=tune result=error error=bad_value fwd=<min>..<max> ...
//   op=wake result=error error=bad_value on=<min>..<max> ...
//                                            the same, for tune and wake
//   op=wake result=error error=bad_value slots=85..512|default
//                                            wake slots with a size out of range
//   op=kind result=error error=bad_value kinds=<the kinds' names>
//                                            no such kind
//   op=<sub> result=error error=bad_value    a number that does not parse or is out of range (spawn, probe,
//                                            water, drive, an idx); probe, water and drive add their usage
//   op=<sub> result=error error=no_boat idx=<i> count=<n>
//                                            board, helm or contact named a boat that is not there
//   op=spawn result=error error=no_water x= z=
//                                            no waterbox at that point
//   op=spawn result=error error=dyna_pool x= z=
//                                            the scene's DynaPoly pools cannot take another boat of the kind
//   op=spawn result=error error=spawn_failed x= z=
//                                            Actor_Spawn refused (no room in the actor heap)
//   op=helm result=error error=not_aboard    helm on with Link not standing on that boat's deck
//   op=<verb> result=error error=bad_kind kinds=skiff,sloop,raft[,all]
//                                            stow, takeout, putaway or fetch named no kind (stow also takes all)
//   op=<verb> result=error error=no_dock idx=<i> docks=<n>
//                                            takeout, putaway or fetch named a dock this scene does not have (or
//                                            none, and the scene has no dock and Link is talking to no pier)
//   op=<verb> result=refused ... reason=<why> a pier's refusal (above): changes nothing
//   op=water result=error error=too_many have=<n> max=<n>
//                                            the scene already has as many waterboxes as the copy holds
//   op=usage result=error usage="..."        an unknown subcommand or a wrong number of words
int32_t RsBoatConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

// What `water <x0> <z0> <x1> <z1> <y>` does, for code: the loaded scene gets one more waterbox until it reloads,
// replacing any test box already there (sturdy-bassoon#289's trial scene floods itself with it on load). The
// caller checks the coordinates are within +-16000. Returns the waterbox count with it added, or 0 when the scene
// already has as many as the copy holds.
uint32_t RsBoatConsole_AddWater(float x0, float z0, float x1, float z1, float y);

#endif // SOH_RS_BOAT_CONSOLE_H

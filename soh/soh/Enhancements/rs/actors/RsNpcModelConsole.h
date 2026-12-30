#ifndef SOH_RS_NPC_MODEL_CONSOLE_H
#define SOH_RS_NPC_MODEL_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The one renderer behind both console surfaces for Rs_NpcModel (sturdy-bassoon#321, #314), RsBoatConsole's
// arrangement: the human `rsnpc ...` command joins `lines` into the ImGui console, and `agenttest rsnpc ...` writes
// each as its own `[agenttest] rs_npc <line>` marker. (Not the dialogue layer's `npc` command, NpcConsole.h.)
//
// Each limb NPC's motion is its own choice, written in its limb list (`"blend": false` draws RS's own frame steps;
// absent, it blends the two RS frames either side of now). `blend on|off` overrides every NPC's and `default` hands
// each its own back. Not saved, and in no menu: a look for the owner and the agent loop, not a player setting
// (RsNpcModel.h, WHETHER IT BLENDS). The same for the cross-fade between sequences (THE CROSS-FADE).
//
// `args[0]` is the subcommand:
//   status          one `npc idx=<i> id=<RS NPC id> route=flipbook|limbs own=blend|steps draws=blend|steps
//                   seq=<name> seqs=<a,b,..> showcase=0|1 walking=0|1 cull=<units> drawn=0|1 x= z=` per Rs_NpcModel, oldest first
//                   (own: its list's choice, steps for a rot.z 2 copy or a flipbook; draws: what it draws now, the
//                   override over own; seq: the sequence it plays; seqs: the ones it has; cull: its cull radius, THE CULL;
//                   drawn: whether the last frame drew it), then
//                   `op=status result=ok count=<n> drawn=<n> override=default|on|off fade=<seconds>`
//   blend           `op=blend result=ok override=default|on|off`, the override in force. Works with no scene
//   blend on|off|default
//                   sets it: on, every limb NPC blends; off, none does; default, each its own. The same line
//   fade            `op=fade result=ok fade=<seconds>`: the cross-fade between sequences. Works with no scene
//   fade <seconds>|default
//                   sets it (0 off, at most 5; default 0.25). The same line
//   play <idx|all> <name>
//                   starts sequence <name> (stand, walk, attack, defend, death, emerge, extra1..4) on NPC <idx> of
//                   status's list, or on every one that has it: `op=play result=ok name=<name> count=<n>`
//   palette         `op=palette result=ok palette=on|off`: how limb matrices reach frame interpolation (RsNpcModel.h,
//                   THE PALETTE). Works with no scene
//   palette on|off  sets it. The same line
//   skin            `op=skin result=ok skin=all|off|<text> bake=on|off lists= baked= rejected= replays= no_palette=
//                   short= lights= upload_failed= uploads= reason="..."`: which limb lists are skinned on the GPU
//                   (RsNpcModel.h, THE SKIN) and the bake's count of them: registered, baked, refused (reason: one
//                   refusal's; a backend that cannot bake is one), replays, then the frames a skinned list was
//                   interpreted since launch by why (no palette: 20 fps; a palette shorter than the list; more lights
//                   than the replay carries; the poses not sent), and pose sets sent. Works with no scene
//   skin off|all|on|<text>
//                   sets it and drops the skinned registrations, so the next draws register again. The same line
//   blendtest       `op=blendtest result=ok on=0|1 t=<t>`: the pose-blend test (frame_interpolation.h)
//   blendtest <seconds> <t>|off
//                   holds every limb NPC between two poses <seconds> apart, every frame at blend t. The same line
//   mtx             `op=mtx result=ok mtx=on|off|verify bodies= slots= unwritten= arena= room= derived= missing= verified=
//                   bad=`: whether limb matrices are left out of the display-list arena (RsNpcModel.h, THE UNWRITTEN
//                   MATRICES). bodies, slots: the limb NPCs the last tick drew on the palette route, and their matrices;
//                   unwritten, arena: how many of the bodies had none written, and had them in the arena; room: the
//                   matrices a tick may leave out. Then counted since the last mtx command that set something: derived,
//                   the matrices the interpreter worked out (0 while every NPC is skinned); missing, loads that found no
//                   pose, which draw nothing; under verify, how many it compared with a written one, and bad, how many
//                   of those differed in any bit. MISSING AND BAD MUST STAY 0. Works with no scene
//   mtx on|off|verify
//                   sets it. The same line
//   mtx room <slots>|default
//                   a smaller room, to test what happens past it: the bodies that do not fit use the arena. The same line
//
// Refusals, each with rc 1:
//   op=status result=error error=no_scene    no play state (title screen, file select); play's too
//   op=blend result=error error=bad_value    a word other than on, off or default
//   op=fade result=error error=bad_value     not a number from 0 to 5, nor default
//   op=palette result=error error=bad_value  a word other than on or off
//   op=mtx result=error error=bad_value      another word, or a room that is not a number from 1
//   op=blendtest result=error error=bad_value  seconds not in (0, 10] or t not in [0, 1]
//   op=play result=error error=bad_index     no NPC <idx>
//   op=play result=error error=no_sequence   that NPC (or, for all, every one) has no sequence <name>
//   op=usage result=error usage="..."        an unknown subcommand or a wrong number of words
int32_t RsNpcModelConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_NPC_MODEL_CONSOLE_H

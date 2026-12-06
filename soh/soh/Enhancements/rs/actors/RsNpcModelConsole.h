#ifndef SOH_RS_NPC_MODEL_CONSOLE_H
#define SOH_RS_NPC_MODEL_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The one renderer behind both console surfaces for Rs_NpcModel's limb route (sturdy-bassoon#321), RsBoatConsole's
// arrangement: the human `rsnpc ...` command joins `lines` into the ImGui console, and `agenttest rsnpc ...` writes
// each as its own `[agenttest] rs_npc <line>` marker.
//
// Each limb NPC's motion is its own choice, written in its limb list (`"blend": false` draws RS's own frame steps;
// absent, it blends the two RS frames either side of now). `blend on|off` overrides every NPC's and `default` hands
// each its own back. Not saved, and in no menu: a look for the owner and the agent loop, not a player setting
// (RsNpcModel.h, WHETHER IT BLENDS).
//
// `args[0]` is the subcommand:
//   status          one `npc idx=<i> id=<RS NPC id> own=blend|steps draws=blend|steps walking=0|1 x= z=` per limb
//                   NPC in the scene, oldest first (own: its list's choice, steps for a rot.z 2 comparison copy;
//                   draws: what it draws now, the override over own), then `op=status result=ok count=<n>
//                   override=default|on|off`
//   blend           `op=blend result=ok override=default|on|off`, the override in force. Works with no scene
//   blend on|off|default
//                   sets it: on, every limb NPC blends; off, none does; default, each its own. The same line
//
// Refusals, each with rc 1:
//   op=status result=error error=no_scene    no play state (title screen, file select)
//   op=blend result=error error=bad_value    a word other than on, off or default
//   op=usage result=error usage="..."        an unknown subcommand or a wrong number of words
int32_t RsNpcModelConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_NPC_MODEL_CONSOLE_H

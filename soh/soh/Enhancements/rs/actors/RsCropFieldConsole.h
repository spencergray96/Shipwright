#ifndef SOH_RS_CROP_FIELD_CONSOLE_H
#define SOH_RS_CROP_FIELD_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The one renderer behind `cropfield ...` and `agenttest cropfield ...` (sturdy-bassoon#320), whose markers are
// `[agenttest] rs_cropfield <line>`. Everything set here holds for the session; nothing is saved. rc=1: refused.
//
//   status                 `op=status result=ok fields= ok= tiles= cut= blocks= lists= stub= drops= height= by_block= instance= items=`:
//                          fields in the scene and how many found their table; lists: display lists the last draw
//                          submitted; instance: one actor's bytes; items: every
//                          item lying in the scene
//   list                   a `field idx= state= tiles= cut= blocks= lists= drawn= x= y= z=` line each, then `op=list`
//   near [<n>]             the <n> (default 6) tiles nearest Link: `tile idx= tile= cut= x= y= z= dist=`
//   cut <idx> <tile|all>   cut it as a blade does, drops and all
//   reset                  every tile standing again, as a new visit makes it
//   stub sway|still|none   what a cut tile leaves
//   drops <0-100>          how often a cut tile rolls the bushes' drop table
//   height <1-200>         how high above the ground a blade still cuts
//   blocks on|off          off draws every tile alone, to measure what the blocks save
int32_t RsCropFieldConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_CROP_FIELD_CONSOLE_H

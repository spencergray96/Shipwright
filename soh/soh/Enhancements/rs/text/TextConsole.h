#ifndef SOH_RS_TEXT_CONSOLE_H
#define SOH_RS_TEXT_CONSOLE_H

#include <stdint.h>
#include <string>
#include <vector>

// The one parser + renderer behind both console surfaces for text files (sturdy-bassoon#170): the human
// `rstext ...` command, and `agenttest rstext ...`, a `[agenttest] rs_text <line>` marker a line.
//
// `args[0]` is the subcommand:
//   status          op=status keys= built_in= files= swap=none|on|refused swap_files= swapped= added= problem=""
//                   `added` counts keys only the swap folder has: a misspelt one replaces nothing
//   list [prefix]   the keys that start with prefix, one `key= swapped=0|1 file=""` line each
//   get <key>       op=get key= swapped= file="", then raw="" as the file has it and text="" as a player reads it
//   reload          reads text-swap/ again. result=ok, or result=error error=refused with the text in
//                   force unchanged; then the status fields either way, problem="" saying why
//
// Returns 0 for a success or a read, 1 for an unknown key, a refused reload or a bad subcommand.
int32_t RsTextConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

#endif // SOH_RS_TEXT_CONSOLE_H

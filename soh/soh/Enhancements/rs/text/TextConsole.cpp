#include "TextConsole.h"

#include <ship/debug/Console.h>

#include "TextFile.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/rs/prefs/FloorText.h"

namespace {

// A value nothing uses has passed no gate, so a quote in one is possible and would break the field.
std::string Quoted(std::string s) {
    for (char& c : s) {
        if (c == '"') {
            c = '\'';
        } else if (c >= 0 && c < ' ') {
            c = ' ';
        }
    }
    return "\"" + s + "\"";
}

std::string Describe() {
    const RsTextFileStatus status = RsTextFile_Status();
    const char* swap = status.swap == RS_TEXT_SWAP_ON ? "on" : status.swap == RS_TEXT_SWAP_REFUSED ? "refused" : "none";
    return "keys=" + std::to_string(status.keys) + " built_in=" + std::to_string(status.builtIn) +
           " files=" + std::to_string(status.files) + " swap=" + swap +
           " swap_files=" + std::to_string(status.swapFiles) + " swapped=" + std::to_string(status.swapped) +
           " added=" + std::to_string(status.added) + " problem=" + Quoted(status.problem);
}

const char* kUsage = "usage: rstext status | list [prefix] | get <key> | reload";

} // namespace

int32_t RsTextConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "" : args[0];
    if (sub == "status") {
        lines.push_back("op=status " + Describe());
        return 0;
    }
    if (sub == "list") {
        const std::vector<RsTextFileEntry> entries = RsTextFile_List(args.size() > 1 ? args[1] : "");
        lines.push_back("op=list count=" + std::to_string(entries.size()));
        for (const RsTextFileEntry& entry : entries) {
            lines.push_back("key=" + entry.key + " swapped=" + (entry.swapped ? "1" : "0") + " file=" +
                            Quoted(entry.file));
        }
        return 0;
    }
    if (sub == "get") {
        if (args.size() > 1) {
            for (const RsTextFileEntry& entry : RsTextFile_List(args[1])) {
                if (entry.key == args[1]) {
                    lines.push_back("op=get key=" + entry.key + " swapped=" + (entry.swapped ? "1" : "0") +
                                    " file=" + Quoted(entry.file));
                    lines.push_back("raw=" + Quoted(entry.value));
                    lines.push_back("text=" + Quoted(RsFloorText_Compose(entry.value)));
                    return 0;
                }
            }
        }
        lines.push_back("op=get result=error error=no_such_key");
        return 1;
    }
    if (sub == "reload") {
        std::string problem;
        const bool ok = RsTextFile_Reload(&problem);
        lines.push_back(std::string("op=reload result=") + (ok ? "ok " : "error error=refused ") + Describe());
        return ok ? 0 : 1;
    }
    lines.push_back(kUsage);
    return 1;
}

namespace {

const ConsoleSink::Command textCommand(
    "rstext", RsTextConsole_Run,
    "Text files (sturdy-bassoon#170): status | list [prefix] | get <key> | reload. Names and dialogue read "
    "from JSON, which files in text-swap/ beside the game can replace. reload reads that folder again, so a "
    "wording change shows at the next textbox.",
    { { "status|list|get|reload", Ship::ArgumentType::TEXT }, { "key", Ship::ArgumentType::TEXT, true } });

// What the dev console lists for the next word (sturdy-bassoon#292).
const ConsoleSink::Hints textHints("rstext", R"(
status              how many keys, and whether a swap is on
list <prefix>       the keys that start with a prefix, or all
get <key>           one key as written and as a player reads it
reload              read the text-swap folder again
)");

} // namespace

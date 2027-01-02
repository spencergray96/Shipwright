#ifndef SOH_RS_TEXT_FILE_H
#define SOH_RS_TEXT_FILE_H

#include <stdint.h>
#include <string>
#include <vector>

// TEXT FILES (sturdy-bassoon#170): player-facing prose read from JSON at run time, so a name or a whole
// conversation can be reworded, or swapped out, without a compile.
//
// OPT-IN, one string at a time. A definition's display string may be the prose itself, as always, or may
// say `{text:some.key}` - the whole string, or a name inside a sentence - and the two mix freely:
//
//     "{text:cooks_assistant.offer}"
//     "Take this to the {text:name.cook}."
//
// Two layers:
//
//   SHIPPED  `rs/text/*.json` in the archives (soh/assets/custom/rs/text/, packed into soh.o2r by the
//            build). Read once, on the first lookup. Every key a definition names must be here.
//   SWAP     `text-swap/*.json`, loose files beside the game. A key there replaces the shipped one; the
//            rest stay shipped. Applied on the first frame, when everything has registered, and again by
//            `rstext reload`.
//
// THE SWAP CANNOT BREAK THE GAME. Registration proves every definition against the SHIPPED text, and a
// swap is then checked against every registered definition before it is kept. One bad line refuses the
// whole swap, names its file and key, and leaves the text that was in force. (An archive in mods/ that holds
// one of the shipped paths IS the shipped layer, and gets no such net.)
//
// A file is JSON objects with strings at the ends, and a key is the path to one: {"name": {"cook": ...}}
// is `name.cook`. Words are [a-z0-9_]. A word starting with '_' is a note to a reader and is skipped. A
// value may use tokens itself, `{text:...}` or `{floor:N}`, which is how a name is swapped in one place.
//
// READ TIME, like `{floor:N}` and through the same door: RsFloorText_Expand and QuestMarkup_Parse resolve
// keys first, so everything composed through them gets this, and a reload shows at the next textbox.

// `text` with every `{text:key}` replaced, in `*out`. False when one could not be, with the reason in
// `*problem` (safe to print: no quote, no '%') and the offset of the token in `*pos`; `*out` is then empty.
// Both may be NULL. NULL text resolves to "", because saying so is the caller's own check. Never logs or asserts.
bool RsTextFile_Resolve(const char* text, std::string* out, std::string* problem = nullptr, int32_t* pos = nullptr);

// A validator's one-liner. When `*text` names keys, puts what it resolves to in `*hold` and points `*text`
// at it, so the checks after it see what a player will; otherwise leaves both alone.
bool RsTextFile_ResolveInPlace(const char** text, std::string* hold, std::string* problem);

// Reads the swap folder again and applies it. False when it was refused, with the reason in `*problem`;
// the text in force is then unchanged. No folder, or an empty one, is a success that leaves shipped text.
bool RsTextFile_Reload(std::string* problem);

enum RsTextSwapState {
    RS_TEXT_SWAP_NONE = 0, // no swap files
    RS_TEXT_SWAP_ON = 1,
    RS_TEXT_SWAP_REFUSED = 2, // the last one read was refused; RsTextFileStatus.problem says why
};

struct RsTextFileStatus {
    int32_t keys;     // in force, both layers
    int32_t files;    // shipped files read
    int32_t swapFiles; // swap files in force
    int32_t swapped;  // shipped keys the swap replaces
    int32_t added;    // keys only the swap has: a helper of its own, or a misspelt key that replaces nothing
    RsTextSwapState swap;
    std::string problem; // what was wrong with the shipped files, or with a refused swap. "" for neither
};
RsTextFileStatus RsTextFile_Status();

struct RsTextFileEntry {
    std::string key;
    std::string value; // as written in the file, tokens and all
    std::string file;
    bool swapped; // from the swap folder
};
// The entries whose key starts with `prefix`, in key order. "" is every one.
std::vector<RsTextFileEntry> RsTextFile_List(const std::string& prefix);

#endif // SOH_RS_TEXT_FILE_H

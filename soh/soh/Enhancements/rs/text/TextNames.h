#ifndef SOH_RS_TEXT_NAMES_H
#define SOH_RS_TEXT_NAMES_H

#include <string>
#include <vector>

// BUILT-IN NAMES (sturdy-bassoon#170): the names that live in a table in the code, or in data the grid tool
// generates, each with a text key of its own. Nothing is written by hand for one: a new row in the gear list, the
// item catalogue, a dungeon or a world's chunks has its key as soon as it exists, and a text file may replace it.
//
//   gear.<token>.name                              RsGear.cpp
//   item.<token>.name | .plural                    RsItemCatalogue.cpp, counted items
//   key_item.<token>.name | .pickup                RsItemCatalogue.cpp; pickup only where the row has one
//   dungeon.<slug>.title | dungeon.<slug>.area.<id>   ("-" as "_") the dungeon's layout (sturdy-bassoon tools/grid-scene-tool)
//   map.<x>_<y>.title                              a world chunk, by RS map square
//
// The table keeps the shipped name, and is the one place it is written. Whoever draws one asks
// RsTextFile_Name(key, the table's own).
struct RsTextName {
    std::string key;
    std::string value; // the table's own
    bool box;          // a whole textbox, so '&' may break its lines
    // Most pixels it may be drawn in at `scale`, with `suffix` after it; 0 for a place that wraps or shrinks to fit.
    float maxWidth;
    float scale;
    std::string suffix;
};

// Every one, in no order that means anything.
std::vector<RsTextName> RsTextNames_All();

// Whether every one a text file has changed can be drawn where it goes; if not, why in `*problem` and which in `*key`
// (may be NULL). A table's own name is not asked about: no file is to blame for it, and no swap is refused over it.
bool RsTextNames_Hold(std::string* problem, std::string* key = nullptr);

#endif // SOH_RS_TEXT_NAMES_H

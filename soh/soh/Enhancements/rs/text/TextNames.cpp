// The built-in names (sturdy-bassoon#170). See TextNames.h.
#include "TextNames.h"

#include "TextFile.h"
#include "soh/Enhancements/rs/dungeons/Dungeons.h"
#include "soh/Enhancements/rs/equipment/RsGear.h"
#include "soh/Enhancements/rs/items/RsItems.h"
#include "soh/Enhancements/rs/menu/MapReveal.h"
#include "soh/Enhancements/rs/menu/RsMenu.h"
#include "soh/Enhancements/rs/prefs/FloorText.h"

namespace {

// A name that is drawn on a line of its own accord: in a box that wraps, or a panel that shrinks it.
RsTextName Line(const std::string& key, const std::string& value) {
    return { key, value, false, 0.0f, 1.0f, "" };
}

// Dialogue's rulebook (NpcDialogue.cpp, ProseIsClean): an item's name lands in a textbox, and every one of them in a
// console line. '&' breaks a line, which only a whole box may do.
bool CharsAreClean(const std::string& text, bool box) {
    for (const char c : text) {
        if (c == '%' || c == '#' || c == '"' || c == '^' || (c >= 0 && c < ' ') || (c == '&' && !box)) {
            return false;
        }
    }
    return !text.empty();
}

} // namespace

std::vector<RsTextName> RsTextNames_All() {
    std::vector<RsTextName> names;
    for (int32_t i = 0; i < RsGear_Count(); i++) {
        const RsGearDef* def = RsGear_At(i);
        names.push_back(Line(std::string("gear.") + def->token + ".name", def->name));
    }
    for (int32_t i = 0; i < RS_ITEM_COUNT; i++) {
        const RsItemDef* def = RsItems_Def(i);
        names.push_back(Line(std::string("item.") + def->token + ".name", def->name));
        names.push_back(Line(std::string("item.") + def->token + ".plural", def->plural));
    }
    for (int32_t i = 0; i < RS_KEY_ITEM_COUNT; i++) {
        const RsKeyItemDef* def = RsKeyItems_Def(i);
        names.push_back(Line(std::string("key_item.") + def->token + ".name", def->name));
        if (def->pickupText != nullptr) {
            names.push_back(
                { std::string("key_item.") + def->token + ".pickup", def->pickupText, true, 0.0f, 1.0f, "" });
        }
    }
    // A dungeon's title and room are drawn on the pause map at a fixed size (RsDungeonMap_DrawPage), so they have to
    // fit the page: the title beside the longest of its floor labels.
    const RsMenuRect page = RsMenu_PageRect();
    const float pageWidth = (float)(page.x1 - page.x0);
    for (const RsDungeon& dungeon : RsDungeon_All()) {
        std::string label;
        for (const RsDungeonFloor& floor : dungeon.layout->floors) {
            if (floor.label.size() > label.size()) {
                label = floor.label;
            }
        }
        names.push_back({ RsDungeon_TitleKey(dungeon), dungeon.layout->title, false, pageWidth,
                          RS_DUNGEON_TITLE_SCALE, " - " + label });
        for (size_t a = 0; a < dungeon.layout->areas.size(); a++) {
            names.push_back({ RsDungeon_AreaKey(dungeon, (int32_t)a), dungeon.layout->areas[a].name, false, pageWidth,
                              RS_DUNGEON_AREA_SCALE, "" });
        }
    }
    for (const RsMapChunk* chunk : RsMapReveal_AllChunks()) {
        names.push_back(Line(RsMapReveal_TitleKey(*chunk), chunk->title));
    }
    return names;
}

bool RsTextNames_Hold(std::string* problem, std::string* key) {
    for (const RsTextName& name : RsTextNames_All()) {
        if (!RsTextFile_Changes(name.key, name.value)) {
            continue;
        }
        if (key != nullptr) {
            *key = name.key;
        }
        // Tokens first, so a bad one is reported as itself and not as the diagnostic it would draw.
        const std::string raw = RsTextFile_RawName(name.key, name.value);
        std::string text;
        std::string why;
        if (!RsTextFile_Resolve(raw.c_str(), &text, &why)) {
            *problem = "name " + name.key + ": " + why;
            return false;
        }
        const RsFloorTokenResult token = RsFloorText_Validate(text.c_str());
        if (token.error != RS_FLOOR_TOKEN_OK) {
            *problem = "name " + name.key + ": floor token " + RsFloorText_ErrorName(token.error) + " at offset " +
                       std::to_string(token.pos);
            return false;
        }
        if (!CharsAreClean(text, name.box)) {
            *problem = "name " + name.key + ": it is empty, or carries percent, hash, quote, caret, a line break" +
                       (name.box ? "" : ", an ampersand");
            return false;
        }
        for (int32_t convention = 0; name.maxWidth > 0 && convention < RS_FLOOR_CONVENTION_COUNT; convention++) {
            const std::string drawn = RsFloorText_ExpandUnder(text, convention) + name.suffix;
            if (RsMenu_TextWidth(drawn.c_str(), name.scale) > name.maxWidth) {
                *problem = "name " + name.key + ": it is too wide for the pause map (" +
                           std::to_string((int32_t)name.maxWidth) + " pixels)";
                return false;
            }
        }
    }
    return true;
}

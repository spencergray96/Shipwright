#pragma once
/*
 * DUNGEON MAPS (the Varrock Sewers prototype): a scene cut into named AREAS, and the HUD and pause maps drawn from them.
 *
 * AN AREA IS NOT AN ENGINE ROOM. The scene is one room, always drawn whole; an area is only a set of floor tiles, so
 * two areas may meet at any number of doors and open thresholds. The grid tool works the areas out from the map's own
 * walls (sturdy-bassoon tools/grid-scene-tool/src/shared/dungeonMap.ts) and writes them to dungeons/<slug>.inc.
 *
 * WHICH AREA. The tile under Link's feet, with a little stickiness: he has to be kStick units past the line before the
 * area changes, so standing on a threshold never flickers the map. The change also moves the red arrow to where he
 * came in, as vanilla's room change does, and marks the area visited. Visited areas belong to the save file (section
 * "rsDungeonMaps") and are written when the game saves.
 *
 * FLOORS. A floor is a grid-tool level with its own areas. Which one Link is on comes from his height alone
 * (FloorAt), so steps, a hole and the menu staircase all work the same way, and nothing has to announce a move.
 * The pause page shows one floor, his own to begin with; A on the map goes to the next one he has been on.
 *
 * LIVE RELOAD. The data is one JSON document, compiled in. `dungeonmap reload` reads a newer one from a file beside
 * the exe, for tuning names, areas and open boundaries in a running game (gen-dungeon-map.ts --live).
 *
 * THE HUD MAP has three styles, to compare (CVAR_RS_DUNGEON_MAP_STYLE, `dungeonmap style`):
 *   room   only the area Link is in, in vanilla's cyan, tucked into the bottom-right corner; no glow and no frame
 *   floor  the whole floor, small: visited areas dim, his own pulsing
 *   round  the mod's round minimap (RsMinimap.h): the same circle, place, radius and colours, visited areas only
 * All three are flat polygons from the same data: no texture, nothing to pack.
 *
 * THE DOORS are vanilla's sliding dungeon door (Door_Shutter), stood from the same data through the transition actor
 * list, both sides room 0. The doorway's wall is in the scene's collision and not in its picture, as in vanilla.
 */
#include <stdbool.h>
#include <stdint.h>

#include "soh/Enhancements/enhancementTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

#include <z64.h>

#define CVAR_RS_DUNGEON_MAP_STYLE CVAR_ENHANCEMENT("RsDungeonMapStyle")

typedef enum {
    RS_DUNGEON_MAP_ROOM = 0,
    RS_DUNGEON_MAP_FLOOR,
    RS_DUNGEON_MAP_ROUND,
    RS_DUNGEON_MAP_STYLES,
} RsDungeonMapStyle;

// True in a scene that has dungeon areas.
bool RsDungeonMap_Handles(PlayState* play);
// The HUD map, into OVERLAY_DISP. Call it every frame: it also tracks the area. `visible` false draws nothing.
void RsDungeonMap_Draw(PlayState* play, bool visible);

#ifdef __cplusplus
}

#include <string>
#include <vector>

// The pause scroll's map page in a dungeon: the floor with its fog, inside (x0, y0, x1, y1) in the menu's game space.
void RsDungeonMap_DrawPage(PlayState* play, float x0, float y0, float x1, float y1);
// The map's own rectangle on that page: its cursor item.
void RsDungeonMap_PageBox(float x0, float y0, float x1, float y1, float* x, float* y, float* w, float* h);
// Shows the next floor Link has been on. False, changing nothing, if that is only the one on show.
bool RsDungeonMap_PageNextFloor();
// Back to Link's own floor: the page has been left.
void RsDungeonMap_PageReset();
// `dungeonmap`: status | areas | style room|floor|round | reveal | fog | reload [compiled]
int32_t RsDungeonMapConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);
#endif

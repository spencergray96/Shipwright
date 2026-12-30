#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The `minimap` console command (sturdy-bassoon#306): the round HUD minimap in RS scenes, and its settings.
// One renderer behind two sinks: the human `minimap <sub>`, and `agenttest minimap <sub>`, which writes each
// line as an `rs_minimap <line>` marker.
//
//   minimap [status]
//       op=status scene=0x<id> handled=1 drawn=<0|1> mode=<north|rotate> radius=<tiles> link_px=<x>,<y>
//         rot_deg=<deg> blocks=<n> words=<n> arrows=<n> icons=<n> entrance=<0|1> alpha=<minimapAlpha>
//         minimap_off=<R_MINIMAP_DISABLED> filter=<bilerp|point> snap=<on|off> snap_px=<step> centre=<x>,<y>
//         storey_mode=<mode> link_storey=<k> walls=<image|lines> wall_width=<n> diag_width=<n> diag_strength=<%>
//         wall_edge=<crisp|soft> lines=<n> wall_px=<w> diag_px=<w>
//       lines: wall lines drawn last frame (0 in image); wall_px, diag_px: the two widths in screen pixels (#364).
//       snap_px: last frame's north-up scroll step in HUD ortho units (240 / the render height; 0 when nothing
//       was snapped - rotate mode, or snap off).
//       drawn is last frame's: the map was visible (not toggled off with L, hidden, paused or faded to 0).
//       blocks, words and arrows are what that frame drew: world map blocks, the Gfx words of the minimap's heap
//       list (OVERLAY_DISP itself takes one), and arrows with any part inside the circle, Link's included;
//       icons: map icons (#307) with any part inside the circle; entrance: the red entrance arrow showed. centre is
//       the circle's centre in the
//       HUD ortho's centre-origin, y-up N64 pixels; rot_deg the map's turn (0 north-up).
//       or, in a scene without one (vanilla's minimap draws there, or none):
//       op=status scene=0x<id> handled=0 reason=<no_play|no_scene|no_map|bad_file|stale_archive> mode=<m>
//         radius=<tiles>
//   minimap icons
//       op=icons scene=0x<id> table=<rows> on_map=<n> minimap=<0|1> in_view=<n> clipped=<n> radius=<tiles>
//         mode=<north|rotate> texel_n64=<N64 px a texel>
//       then one line per table icon whose tile is on this scene's map (RsMapIcons.h):
//       op=icon name=<name> token=<sprite> rs=<x>,<y> plane=<p> world=<x>,<z>
//         state=<drawn|clipped|out_of_view|other_storey|no_sprite|no_minimap> tiles=<from Link> screen=<x>,<y>
//       state is last frame's: drawn wholly inside the circle, clipped across its edge, out_of_view wholly past it,
//       other_storey its plane is not in the layer drawn, no_sprite the token is not packed, no_minimap the minimap
//       drew no icons (toggled off, hidden, paused, faded under vanilla's arrow gate). in_view counts drawn + clipped.
//       screen is the centre in centre-origin, y-up N64 px; tiles -1 with no minimap.
//   minimap mode north|rotate
//       sets the mode (saved), live. Then the status line.
//   minimap radius <tiles>|default
//       sets the radius in RS tiles (saved, 8-160; default 45), live: the zoom. Then the status line.
//   minimap filter bilerp|point
//       the map's texture filter (not saved; bilerp by default). point is the old look, kept for the flicker A/B.
//       Then the status line.
//   minimap snap on|off
//       north-up, the map's scroll on whole screen pixels (not saved; on by default). off is round 2's sub-pixel
//       scroll, kept for the shimmer A/B. Then the status line.
//   minimap walls image|lines                 the picture's own pixels, or lines at the screen's resolution (#364)
//   minimap wallwidth <n>|default             straight walls as lines, hundredths of an RS tile (10-200, default 50)
//   minimap diagwidth <n>|default             diagonals as lines, the same unit (default 50)
//   minimap diagstrength <percent>|default    diagonals' opacity (10-100, default 100)
//   minimap walledge crisp|soft               a line's edge blends over one screen pixel, or over its whole width
//       all saved, live. Then the status line; a value out of range answers error=bad_<sub>.
//
// rc: 0 for every read and every write that took; 1 for an unknown subcommand or a refused argument.
int32_t RsMinimapConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines);

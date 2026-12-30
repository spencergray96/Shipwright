#ifndef SOH_RS_ITEM_ICONS_LIVE_H
#define SOH_RS_ITEM_ICONS_LIVE_H

#include <stdint.h>
#include <string>
#include <vector>

// RS item icons changed while the game runs (sturdy-bassoon#366), so an icon's look can be tuned without a rebuild or a
// restart. sturdy-bassoon's `npm run pack:rs-items -- --live <this folder>` writes an icon's pixels to
// rs-items-live/<token>.rgba16 beside soh.exe, and the ground icon's to rs-items-live/ground/<token>.rgba16: the bytes
// the archive's texture holds, big-endian rgba5551, RS_ITEM_ICON_W x RS_ITEM_ICON_H. This copies them over the loaded
// texture, so everything that draws the icon by its path shows the new one from its next frame. Only memory changes: a
// restart shows mods/rs-items.o2r again. The `gear icon` console is the way in (RsGearConsole.h).

struct RsItemIconReload {
    std::string token;
    bool ground;
    const char* error; // nullptr when it was reloaded, else not_packed, unreadable, bad_size or bad_texture
};

// Loads every live file, or with `token` that one's (inventory and ground). Empty when there is no such file.
std::vector<RsItemIconReload> RsItemIconsLive_Reload(const std::string& token);

// While on, a live file written from now on is loaded within a second, paused or not. Off at every start.
void RsItemIconsLive_Watch(bool on);
bool RsItemIconsLive_Watching();

// The live files there are, and how many the watch has loaded since the game started.
int32_t RsItemIconsLive_Files();
int32_t RsItemIconsLive_WatchReloads();

#endif // SOH_RS_ITEM_ICONS_LIVE_H

#ifndef SOH_RS_MENU_VANILLA_PAGES_H
#define SOH_RS_MENU_VANILLA_PAGES_H

#include <stdint.h>
#include <string>
#include <vector>

// The three vanilla pause pages, ported onto the scroll (sturdy-bassoon#111 stage 8): Select Item
// (`items`), Equipment (`equipment`) and Quest Status (`quest_status`). A STRAIGHT PORT, NOT A
// REDESIGN - for each page, vanilla's item positions, vanilla's cursor movement and the real contents
// of gSaveContext, placed on the plain parchment with none of kaleido's backdrop framing (no page
// quads or kaleido's page arrows). Our own menus get built by modifying these. Vanilla's info panel - the
// name, the prompts and the L/R icons - is drawn under the scroll by the menu since #132 (NamePanel.cpp).
//
// THE POSITIONS are kaleido's own tables (KaleidoScope_InitVertices, z_kaleido_scope_PAL.c), which
// are PAGE-LOCAL - vanilla draws each page onto a face of its rotating cube, x right and y UP from
// the face's centre. Each page maps them into RsMenu_PageRect() with ONE uniform scale and ONE offset,
// so every relative position stays exact: screen x = offsetX + x, screen y = offsetY - y. The scale is
// 1 on all three. Vertices are integers in the menu's 320x240 space, so any other scale would round
// relative positions by up to half a unit - the one thing a port must not do. The offset centres the
// page's drawn extent in the rect; Equipment's is 218 wide against the rect's 216, so it runs one unit
// into the hands' clearance strip on either side (still five units clear of the hands).
//
// THE MOVEMENT is kaleido's cursor code (z_kaleido_item.c, z_kaleido_equipment.c, z_kaleido_collect.c)
// run over the live inventory every update tick to build the cursor graph's edges - adjacency stays
// the graph's (RsMenu.h). Wherever vanilla would leave the page for a page arrow, the edge goes to the
// hand on that side; the hands' inward edges are vanilla's "step off the page arrow" scans.
//
// NODE IDS ARE VANILLA'S CURSOR POINTS: `items_NN`, `equip_NN`, `status_NN`, with NN pauseCtx's
// cursorPoint for that page (items: slot, 6 across; equipment: x + 4 * y, x 0 the upgrades column;
// quest status: the QUEST_ index, 24 the heart pieces). So a node id reads straight across to what
// kaleido's own cursor would say, which is what the differential test compares.
//
// No z64.h here, on purpose: MenuConsole.cpp includes this, and it cannot share a translation unit
// with z64.h (fast/interpreter.h, C4005 GIMMCMD).

// One slot of a ported page, as `menu dump` reports it. `item` is the ITEM_ id the slot shows (or
// would show - the quest page's unowned slots still name what goes there), `itemName` its enum token
// (`ITEM_HOOKSHOT`), `owned` whether it is in the save, `node` whether the cursor can stand on it
// right now, `grey` whether it draws greyed for the current age.
struct RsMenuSlotInfo {
    std::string node;
    int32_t slot;
    int16_t x, y, w, h; // the drawn box, in the menu's 320x240 space
    int32_t item;
    std::string itemName;
    bool owned;
    bool isNode;
    bool grey;
};

// #301: the slot tracks, the Items page's only (a proof of concept). One row of RS slider track per row of
// slots; a socket is a notch circle, one under every slot, owned or not. `x0..x1, y0..y1` is the track's
// drawn band and a socket's `x, y` its circle's centre, both in the menu's 320x240 space.
struct RsMenuSocketInfo {
    int32_t slot;
    int16_t x, y;
    bool owned;
};
struct RsMenuTrackRowInfo {
    int32_t row;
    int16_t x0, y0, x1, y1;
    int32_t pieces; // sprite pieces the row is built from
    std::vector<RsMenuSocketInfo> sockets;
};

struct RsMenuPortInfo {
    std::string pageId;
    int32_t pageIndex; // 0-based ring index, -1 before registration
    float scale;
    int16_t offsetX, offsetY;
    int16_t x0, y0, x1, y1; // the page's drawn extent after mapping
    std::vector<RsMenuSlotInfo> slots;
    // #301, empty on a page without tracks. The three counts are the page's LAST draw: quads emitted, pieces
    // whose sprite was missing (no mods/rs-sprites.o2r), and how many draws there have been.
    std::vector<RsMenuTrackRowInfo> trackRows;
    int32_t trackQuads = 0;
    int32_t trackMissing = 0;
    uint32_t trackDraws = 0;
};

// Registers the three pages, in vanilla's order after the Quest Journal, with the Gear page after Items.
// Idempotent - ShipInit functions re-run on every config and preset load.
void RsMenuVanillaPages_Register();
// All three and the Gear page (GearPage.cpp), whether or not one is the visible page: the slot lists are pure functions of the save.
std::vector<RsMenuPortInfo> RsMenuVanillaPages_Describe();

// Kaleido's own cursor, read live (never written) - the vanilla half of the differential test.
// `valid` is false with no PlayState. `special` is 0 on the page, 1 on the left page arrow, 2 on the
// right one. `sub` is pauseCtx->unk_1E4, kaleido's sub-state (0 is "taking input", 3 the item-equip
// animation, 7 the equipment page's equip lockout).
struct RsMenuKaleidoCursor {
    bool valid;
    int32_t state;
    int32_t debugState;
    int32_t page;
    int32_t point;
    int32_t x, y;
    int32_t special;
    int32_t item;
    int32_t slot;
    int32_t sub;
    // #132: kaleido's name panel - namedItem (-1 for PAUSE_ITEM_NONE), nameDisplayTimer and nameColorSet. The
    // vanilla half of the scroll's name-panel comparison.
    int32_t named;
    std::string namedName; // its ITEM_ token, "-" for none - what the scroll's `name_panel_item=` prints
    int32_t nameTimer;
    int32_t nameGrey;
};
RsMenuKaleidoCursor RsMenu_KaleidoCursor();

// #125: the gameplay HUD as the interface sees it this tick, read live under either menu - what a
// screenshot of the HUD is asserted against. `mode`/`prevMode` are gSaveContext.hudVisibilityMode and
// prevHudVisibilityMode; `status` is buttonStatus[0..8] (B, C-left, C-down, C-right, A, D-up, D-down,
// D-left, D-right; 0 enabled, 255 disabled, anything else a temp-B item); `alpha` is the interface's
// per-element alpha, the thing that actually decides what draws: B, A, C-left, C-down, C-right, D-up,
// D-down, D-left, D-right, hearts, magic (and rupees and keys), minimap, START. `bLabel` is the B
// button's loaded action label (DO_ACTION_*) and `bLabelShown` whether B draws it instead of its item
// (vanilla pause loads DO_ACTION_SAVE and shows it). `valid` is false with no PlayState.
struct RsMenuHudState {
    bool valid;
    int32_t mode;
    int32_t prevMode;
    int32_t status[9];
    int32_t alpha[13];
    int32_t bLabel;
    int32_t bLabelShown;
    // #130: the top margin and how many of the raised elements take it (RsMenu_HudRaise); the magic
    // meter as level, capacity (the bar's length) and current; and B's move as the interface would get it
    // this frame - asked through VB_SHIFT_HUD_B_BUTTON itself, so it is the hook's answer, not a copy.
    int32_t marginTop;
    int32_t raisedOn;
    int32_t raiseElements;
    int32_t magicLevel;
    int32_t magicCapacity;
    int32_t magic;
    int32_t bShiftX;
    int32_t bShiftY;
};
RsMenuHudState RsMenu_HudState();

// #125: the flying equip icon (EquipFlight.cpp). `state` is kaleido's sEquipState (0 a magic arrow's
// fade-in, 1 its flight to the Bow, 2 its flash, 3 the flight to the button); `item` the ITEM_ id it
// draws (0xBF+ while a magic arrow's effect plays); `target` 0-2 C-left/down/right, 3-6 the D-pad
// slots; `x/y` its top-left, screen-centred (x - 160, 120 - y); `size` its edge in pixels; `flights`
// and `landings` count this session's. Landings lag flights by one while a flight is up.
struct RsMenuEquipFlightState {
    bool active;
    int32_t state;
    int32_t item;
    int32_t target;
    int32_t x, y;
    int32_t alpha;
    int32_t size;
    int32_t moveTimer;
    int32_t flights;
    int32_t landings;
    int32_t ticks;  // update ticks the current (or last) flight has taken
    int32_t holdAt; // the test-only hold, -1 off
    // #133, TEST-ONLY. The quad exactly as this tick would draw it, in the same screen space, BEFORE
    // the renderer interpolates it - which makes it the LATTICE a frame capture is measured against:
    // a drawn rectangle that is not one of the poses `flight hold 0..n` enumerates could only have
    // come from the renderer. Floats because the whole point of #133 is the positions between ticks.
    float qLeft, qTop, qSide;
    bool loop;  // the flight repeats instead of landing
    bool probe; // the icon draws as a flat magenta rectangle, so a pixel scan can find its corners
};
RsMenuEquipFlightState RsVanilla_EquipFlightState();
// #127: song playback on the Quest Status page (QuestStatusPage.cpp). `state` is kaleido's song
// sub-state (0 none, 8 preview, 9 lead-in, 2 demo, 4 armed, 5 playing, 6 result); `point` the song's
// cursor point, `songIdx` the ocarina song; `notes` the notes shown so far (255 past the last), `count`
// how many. The two staves are the ocarina's globals, read live, so this reads true under vanilla pause
// too: `playback*` is the game's demo, `playing*` the player's attempt (state = the song index on a hit,
// 255 on a miss). `muted` is the page's own mute, `bgmMutedByAudio` the audio thread's flag on the BGM
// player itself. Counters: previews started, demos played, hits, misses.
struct RsMenuSongState {
    int32_t state;
    int32_t point;
    int32_t songIdx;
    int32_t count;
    int32_t notes[8];
    bool muted;
    int32_t playbackPos, playbackState, playbackButton;
    int32_t playingPos, playingState, playingButton;
    int32_t bgmMutedByAudio;
    int32_t previews, demos, hits, misses;
};
RsMenuSongState RsMenu_SongState();

// TEST-ONLY: stop a flight advancing once it has taken `tick` ticks (-1 lets it go), so a run can read
// and screenshot one pose of a half-second animation. `menu flight hold <n>|release`.
void RsVanilla_SetEquipFlightHold(int32_t tick);
// --- #133's two test-only instruments, and they exist because of the agent loop rather than the game.
//
// A flight is well under a second and a command round trip is seconds, so no run can photograph a
// chosen frame of one - the same problem `sweep loop` and `sweep hold` solve for the roll, from the
// same two ends. `flight hold` (above) already parks a flight at a tick; these two are the other half.
//
// THE LOOP replays the flight FOREVER and never lands it: the save is not written, no item is
// equipped and no icon swaps, so a burst of captures can sample a live excursion for as long as it
// likes without shuffling a save. It replays the last flight the menu actually started, so the run
// equips once and then loops that. False when no flight has been started this session.
bool RsVanilla_StartEquipFlightLoop();
void RsVanilla_StopEquipFlightLoop();
// THE PROBE draws the flying icon as a FLAT MAGENTA RECTANGLE - no texture, no alpha fade - so a pixel
// scan recovers its corner and its side exactly, which are the two channels #133's smoothness claim is
// about. An item icon is a 32x32 texture with transparent edges and colours that change per item, and
// neither its position nor its size can be read off one reliably. Magenta because nothing on the HUD
// or the parchment is magenta (the menu's own probe uses it for the rolls, and the two are never on
// together in a run). Not a CVar: nothing survives the session.
void RsVanilla_SetEquipFlightProbe(bool on);

// The save fields equipping writes, read live - what the half-2 comparison compares. `buttons` is
// equips.buttonItems (B, C-left, C-down, C-right, then the four D-pad slots), `slots` cButtonSlots,
// `equipment` equips.equipment (sword | shield << 4 | tunic << 8 | boots << 12), `swordless` the
// INFTABLE_SWORDLESS bit and `inf29` the whole of infTable[29], which vanilla's sword equip zeroes.
struct RsMenuEquipState {
    int32_t buttons[8];
    int32_t slots[7];
    uint16_t equipment;
    bool swordless;
    uint16_t inf29;
    int32_t swordHealth;
    int32_t bgsFlag;
    bool dpadEquips; // SoH's DpadEquips CVar, which decides whether the D-pad slots exist
    int32_t equipsDone; // equips the ported pages have performed this session (C, D-pad and A)
    // The LIVE Player - what Link in the world is wearing, which the save fields above do not say
    // (#123: the save changed and Link did not). Player_SetEquipmentData's four writes, and what its
    // Player_SetModelGroup derives from them. `player` is false with no Player; the rest are then -1.
    bool player;
    int32_t playerSword; // currentSwordItemId, an ITEM_ id
    int32_t playerShield, playerTunic, playerBoots; // PLAYER_SHIELD_/TUNIC_/BOOTS_
    int32_t modelGroup, modelAnimType, leftHandType, rightHandType, sheathType;
    int32_t linkAge; // gSaveContext.linkAge: 0 adult, 1 child
    int32_t playerSyncs; // times the scroll's close has run Player_SetEquipmentData this session
    // What is in his hands (#353), -1 with no Player. `heldAction` is heldItemAction, a PLAYER_IA_; `firstPerson` is
    // PLAYER_STATE1_FIRST_PERSON; `nockedArrow` is the held arrow's ARROW_ type, -1 with none on the string.
    int32_t heldAction, firstPerson, nockedArrow;
};
RsMenuEquipState RsMenu_EquipState();

// Vanilla's close hands the save's equipment to the live Player (z_kaleido_scope_PAL.c:4882,
// Player_SetEquipmentData); the scroll's close does the same, through this. Equipping from the pages
// writes only the save, as kaleido does, so without it Link keeps what he wore when the menu opened.
struct PlayState;
void RsMenuVanillaPages_SyncPlayer(struct PlayState* play);

// TEST-ONLY: the fixture the movement tests need - a SPARSE inventory, because the debug save owns
// nearly everything and a full grid never exercises kaleido's skip-empty-slots rules. Every kind but
// `age` writes gSaveContext directly and nothing else (no save, no HUD refresh); `age` reloads the
// scene. Run it on a scratch save:
//   `item <slot> <ITEM_ id | 255>`, `equip <bit 0-15> <0|1>` (the owned-equipment bits),
//   `upgrade <UPG_ type 0-7> <value>`, `quest <QUEST_ bit 0-23> <0|1>`,
//   `sword <bgsFlag 0|1> <swordHealth 0-8>` (the Biggoron/broken-knife cases; the knife's owned bit is
//   `equip 3 1`), `age <0|1> 0` (0 adult, 1 child: SoH's own SwitchAge, a scene reload, so wait for
//   the next `ready` - and a no-op when Link is that age already).
// False on an unknown kind or an out-of-range argument.
bool RsMenu_TestSetInventory(const std::string& kind, int32_t a, int32_t b);

#endif // SOH_RS_MENU_VANILLA_PAGES_H

// Which area Link is in, and the HUD and pause maps drawn from it: see DungeonMap.h.
#include "DungeonMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <spdlog/spdlog.h>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/debug/Console.h>

#include "DungeonDoor.h"
#include "Dungeons.h"
#include "soh/Enhancements/console/ConsoleSink.h"
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/Enhancements/rs/maps/RsMinimap.h"
#include "soh/Enhancements/rs/menu/RsMenu.h"
#include "soh/Enhancements/rs/menu/RsMenuRaw.h"
#include "soh/cvar_prefixes.h"
#include "soh/frame_interpolation.h"

extern "C" {
#include "global.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "objects/gameplay_keep/gameplay_keep.h"
extern PlayState* gPlayState;
float OTRGetDimensionFromLeftEdge(float v);
float OTRGetDimensionFromRightEdge(float v);
}

namespace {

using Area = RsDungeonArea;
using Rect = RsDungeonRect;
using Half = RsDungeonHalf;
using Cut = RsDungeonCut;

// The dungeon the state below belongs to: the one Link is in, or was in last.
RsDungeon* sDungeon = nullptr;

const RsDungeonLayout& Map() {
    return *sDungeon->layout;
}
int32_t AreaCount() {
    return (int32_t)Map().areas.size();
}

// --- tuning --------------------------------------------------------------------------------------------------------
constexpr float kPi = 3.14159265358979f;
constexpr float kFix = 128.0f;     // vertex units a tile: 162 tiles fit an s16
constexpr float kStick = 14.0f;    // scene units past the line before the area changes
// Link is on the highest floor he is less than this far below: going up he joins it near the top of the steps, and
// coming down he keeps it a little longer, so standing on one step never flickers the map.
constexpr float kFloorUp = 36.0f;
constexpr float kFloorKeep = 60.0f;
// The box, top-left N64 px. Vanilla's is 64 x 64 with its right edge at 300 (its texture's art, at R_DGN_MINIMAP_X/Y);
// this one keeps the edge and the height and is wider, since the sewers' long halls lie east-west.
constexpr float kBoxLeft = 212.0f;
constexpr float kBoxTop = 152.0f;
constexpr float kBoxW = 88.0f;
constexpr float kBoxH = 64.0f;
constexpr float kBoxPad = 2.0f;
// Vanilla's floor fill is 4/15 of its line (its I4 minimap textures). Its glow and its frame are left out: the owner
// found the glow blurry and the frame in the way (2026-12-26). The area is tucked into the box's bottom-right corner,
// where vanilla's fitted frames sit.
constexpr float kFillAlpha = 4.0f / 15.0f;
constexpr float kRoomScaleMax = 3.4f; // N64 px a tile: a small area is not blown up past this
constexpr float kLine = 0.8f;         // wall line width, N64 px
constexpr uint8_t kRoundBg[3] = { 0x10, 0x11, 0x14 };     // the round minimap's own disc
constexpr uint8_t kRoundFloor[3] = { 0x4a, 0x55, 0x68 };  // a visited area
constexpr uint8_t kRoundHere[3] = { 0x7d, 0x8f, 0xad };   // Link's area
constexpr uint8_t kRoundWall[3] = { 0xe8, 0xec, 0xf2 };
constexpr uint8_t kDoor[3] = { 0xff, 0xc8, 0x40 };
constexpr uint8_t kVisited[3] = { 0, 52, 150 };           // vanilla's pause map blue, darker so the pulse reads

// --- the state -----------------------------------------------------------------------------------------------------
int32_t sArea = -1;
int32_t sFloor = 0;       // the floor of sArea
int32_t sEntryFloor = 0;
int32_t sViewFloor = -1;  // the pause page's floor; -1 follows Link
const PlayState* sPlay = nullptr; // the scene load the state belongs to
uint32_t sPlayFrames = 0;
float sEntryX = 0, sEntryZ = 0;
s16 sEntryYaw = 0;
int32_t sChanges = 0;
int32_t sWords = 0;
bool sDrawn = false;
float sLinkAngle = 0.0f, sEntryAngle = 0.0f;

struct P {
    float x, y;
};

// Scene units -> tiles, y north. The export mirrors x and recentres (geometry.ts, gridWorldToScene).
P ToTile(float x, float z) {
    const RsDungeonLayout& m = Map();
    return { m.width / 2.0f - x / m.unitsPerTile, z / m.unitsPerTile + m.depth / 2.0f };
}

int32_t AreaAt(float x, float z, int32_t floor) {
    const RsDungeonLayout& m = Map();
    const P p = ToTile(x, z);
    const int32_t tx = (int32_t)std::floor(p.x), ty = (int32_t)std::floor(p.y);
    if (tx < 0 || ty < 0 || tx >= m.width || ty >= m.depth) {
        return -1;
    }
    return (int32_t)m.floors[floor].tileArea[ty * m.width + tx] - 1;
}

int32_t FloorAt(float y, int32_t was) {
    const auto& floors = Map().floors;
    int32_t f = 0;
    for (int32_t i = 1; i < (int32_t)floors.size(); i++) {
        if (y > floors[i].y - (i <= was ? kFloorKeep : kFloorUp)) {
            f = i;
        }
    }
    return f;
}

// A bit per floor the pause page can show: one with a visited area, or every one once the Map item is held.
uint32_t VisitedFloors() {
    uint32_t floors = 0;
    const bool map = sDungeon->items >> RS_DUNGEON_MAP & 1;
    for (int32_t a = 0; a < AreaCount(); a++) {
        if (map || (sDungeon->visited >> a & 1)) {
            floors |= 1u << Map().areas[a].floor;
        }
    }
    return floors;
}

void PollLiveFile();

void Track(PlayState* play) {
    const Player* player = GET_PLAYER(play);
    const float x = player->actor.world.pos.x, z = player->actor.world.pos.z;
    // A fresh load, even of the same scene: the area is worked out again and the red arrow starts at the spawn. A new
    // PlayState may land at the old one's address, so its own clock running backwards tells too.
    RsDungeon* dungeon = RsDungeon_Current();
    if (sDungeon != dungeon || sPlay != play || play->state.frames < sPlayFrames) {
        sDungeon = dungeon;
        sArea = -1;
        sFloor = sEntryFloor = 0;
        sViewFloor = -1;
    }
    sPlay = play;
    sPlayFrames = play->state.frames;
    PollLiveFile();
    const int32_t floor = FloorAt(player->actor.world.pos.y, sArea < 0 ? 0 : sFloor);
    const int32_t here = AreaAt(x, z, floor);
    if (here < 0) {
        return;
    }
    if (here == sArea) {
        sDungeon->visited |= 1u << here; // a file loaded under him starts from its own areas, and he is standing in this one
        return;
    }
    if (sArea >= 0) {
        // A door's walk fades the HUD out, and Link can be past the line before it is gone: the area he is leaving
        // stays until then, or the next one shows for the fade's last ticks.
        if (play->interfaceCtx.minimapAlpha != 0 && RsDungeonDoor_LinkInDoor(play)) {
            return;
        }
        for (int32_t i = 0; i < 4; i++) {
            const float dx = i == 0 ? kStick : i == 1 ? -kStick : 0.0f;
            const float dz = i == 2 ? kStick : i == 3 ? -kStick : 0.0f;
            if (AreaAt(x + dx, z + dz, floor) == sArea) {
                return; // still on the line
            }
        }
    }
    sArea = here;
    sFloor = sEntryFloor = floor;
    sDungeon->visited |= 1u << here;
    sEntryX = x;
    sEntryZ = z;
    sEntryYaw = player->actor.shape.rot.y;
    sChanges++;
}

RsDungeonMapStyle Style() {
    return (RsDungeonMapStyle)std::clamp(CVarGetInteger(CVAR_RS_DUNGEON_MAP_STYLE, RS_DUNGEON_MAP_ROOM), 0,
                                         RS_DUNGEON_MAP_STYLES - 1);
}
const char* StyleName(RsDungeonMapStyle s) {
    return s == RS_DUNGEON_MAP_ROOM ? "room" : s == RS_DUNGEON_MAP_FLOOR ? "floor" : "round";
}

// --- drawing: flat convex polygons in tiles, under a matrix the caller loaded ------------------------------------------
struct Painter {
    GraphicsContext* gfxCtx;
    std::vector<Gfx>* dl;
    const std::vector<P>* clip = nullptr; // a convex polygon, counter-clockwise, or none
    std::vector<P> in, out;

    void State() {
        dl->push_back(gsDPPipeSync());
        dl->push_back(gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF));
        dl->push_back(gsSPLoadGeometryMode(G_SHADING_SMOOTH));
        dl->push_back(gsDPSetOtherMode(G_AD_NOTPATTERN | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT | G_TF_POINT | G_TT_NONE |
                                           G_TL_TILE | G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                                       G_AC_NONE | G_ZS_PIXEL | G_RM_XLU_SURF | G_RM_XLU_SURF2));
        dl->push_back(gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE));
    }
    void Colour(const uint8_t* c, float alpha) {
        dl->push_back(gsDPPipeSync());
        dl->push_back(gsDPSetPrimColor(0, 0, c[0], c[1], c[2], (uint8_t)std::clamp(alpha, 0.0f, 255.0f)));
    }
    void Poly(std::initializer_list<P> pts) {
        in.assign(pts);
        Poly();
    }
    void Poly() {
        if (clip != nullptr) {
            const size_t m = clip->size();
            for (size_t e = 0; e < m && in.size() >= 3; e++) {
                const P& a = (*clip)[e];
                const P& b = (*clip)[(e + 1) % m];
                auto side = [&](const P& q) { return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x); };
                out.clear();
                for (size_t i = 0; i < in.size(); i++) {
                    const P& p = in[i];
                    const P& q = in[(i + 1) % in.size()];
                    const float sp = side(p), sq = side(q);
                    if (sp >= 0) {
                        out.push_back(p);
                    }
                    if ((sp >= 0) != (sq >= 0)) {
                        const float t = sp / (sp - sq);
                        out.push_back({ p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t });
                    }
                }
                in.swap(out);
            }
        }
        const int32_t n = (int32_t)in.size();
        for (int32_t start = 1; start < n - 1; start += 30) {
            const int32_t count = std::min(31, n - start);
            Vtx* v = (Vtx*)Graph_Alloc(gfxCtx, (size_t)(count + 1) * sizeof(Vtx));
            for (int32_t i = 0; i <= count; i++) {
                const P& p = in[i == 0 ? 0 : start + i - 1];
                v[i] = {};
                v[i].v.ob[0] = (int16_t)std::lround(p.x * kFix);
                v[i].v.ob[1] = (int16_t)std::lround(p.y * kFix);
                v[i].v.cn[0] = v[i].v.cn[1] = v[i].v.cn[2] = v[i].v.cn[3] = 255;
            }
            dl->push_back(gsSPVertex(v, count + 1, 0));
            for (int32_t i = 1; i < count; i++) {
                dl->push_back(gsSP1Triangle(0, i, i + 1, 0));
            }
        }
    }
    // A line `width` tiles wide, square ends (they close the corners).
    void Line(float x0, float y0, float x1, float y1, float width) {
        const float dx = x1 - x0, dy = y1 - y0;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d <= 0.0f) {
            return;
        }
        const float h = width * 0.5f, ux = dx / d * h, uy = dy / d * h;
        Poly({ { x0 - ux - uy, y0 - uy + ux }, { x0 - ux + uy, y0 - uy - ux }, { x1 + ux + uy, y1 + uy - ux },
               { x1 + ux - uy, y1 + uy + ux } });
    }
    void Floor(int32_t area) {
        for (const Rect& r : Map().rects) {
            if (r.area == area) {
                Poly({ { (float)r.x0, (float)r.y0 }, { (float)r.x1, (float)r.y0 }, { (float)r.x1, (float)r.y1 },
                       { (float)r.x0, (float)r.y1 } });
            }
        }
        for (const Half& h : Map().halves) {
            if (h.area != area) {
                continue;
            }
            const float x = (float)h.x, y = (float)h.y;
            const P sw = { x, y }, se = { x + 1, y }, ne = { x + 1, y + 1 }, nw = { x, y + 1 };
            switch (h.shape) {
                case 2:
                    Poly({ sw, ne, nw });
                    break;
                case 3:
                    Poly({ sw, se, ne });
                    break;
                case 4:
                    Poly({ se, ne, nw });
                    break;
                default:
                    Poly({ sw, se, nw });
                    break;
            }
        }
    }
    void Walls(int32_t area, float width) {
        for (const Rect& w : Map().walls) {
            if (w.area == area) {
                Line((float)w.x0, (float)w.y0, (float)w.x1, (float)w.y1, width);
            }
        }
    }
    // The doors of the areas in `areas`; an open threshold is simply a gap in the walls.
    void Doors(uint32_t areas, float width) {
        for (const Cut& c : Map().cuts) {
            if (c.door && ((areas >> c.a | areas >> c.b) & 1)) {
                const float at = (float)c.at, from = (float)c.from, to = (float)c.to;
                c.vertical ? Line(at, from, at, to, width) : Line(from, at, to, at, width);
            }
        }
    }
};

// Vanilla's pause pulse for the current room: 20 ticks each way between two colours.
void Pulse(uint32_t frame, uint8_t* c) {
    const int32_t t = frame % 40;
    const float k = (t < 20 ? t : 40 - t) / 20.0f;
    c[0] = 0;
    c[1] = (uint8_t)(80 + 120 * k);
    c[2] = (uint8_t)(255 - 115 * k);
}

// The visited areas of one floor.
uint32_t VisitedOn(int32_t floor) {
    uint32_t bits = 0;
    for (int32_t a = 0; a < AreaCount(); a++) {
        if (Map().areas[a].floor == floor) {
            bits |= sDungeon->visited & 1u << a;
        }
    }
    return bits;
}

// The floor with its fog, for the floor style and the pause page. `px`: N64 px a tile.
void PaintFloor(Painter& p, int32_t floor, uint32_t frame, float px, float alpha) {
    const uint32_t shown = VisitedOn(floor);
    p.State();
    p.Colour(kVisited, alpha * 0.75f);
    for (int32_t a = 0; a < AreaCount(); a++) {
        if ((shown >> a & 1) && a != sArea) {
            p.Floor(a);
        }
    }
    if (sArea >= 0 && sFloor == floor) {
        uint8_t c[3];
        Pulse(frame, c);
        p.Colour(c, alpha);
        p.Floor(sArea);
    }
    const uint8_t line[3] = { 200, 240, 255 };
    p.Colour(line, alpha);
    for (int32_t a = 0; a < AreaCount(); a++) {
        if (shown >> a & 1) {
            p.Walls(a, 0.5f / px);
        }
    }
    if (sDungeon->items >> RS_DUNGEON_MAP & 1) { // the Map item: the rest of the floor, faint
        p.Colour(line, alpha * 0.35f);
        for (int32_t a = 0; a < AreaCount(); a++) {
            if (!(shown >> a & 1) && Map().areas[a].floor == floor) {
                p.Walls(a, 0.5f / px);
            }
        }
    }
    p.Colour(kDoor, alpha);
    p.Doors(shown, 1.0f / px);
}

float WrapPi(float a) {
    return a - 2 * kPi * std::floor((a + kPi) / (2 * kPi));
}

// Vanilla's arrow turn (RsMinimap.cpp, ArrowAngle), kept continuous for interpolation. Here the map's right is
// scene -x and its up is scene +z.
float ArrowAngle(float prev, s16 yaw, bool mirror) {
    const float yr = yaw * (kPi / 32768.0f);
    const float ux = std::sin(yr) * (mirror ? 1.0f : -1.0f), uy = std::cos(yr);
    const float target = (32767.0f - std::atan2(ux, -uy) * (32768.0f / kPi)) / 10240.0f;
    return prev + WrapPi(target - prev);
}

// The arrow model at (sx, sy), centre-origin y-up. Its matrix ops are recorded whether or not it shows.
void Arrow(GraphicsContext* gfxCtx, std::vector<Gfx>& dl, float sx, float sy, float angle, Color_RGB8 c, bool show,
           bool nested) {
    Matrix_Push();
    Matrix_Translate(sx, sy, 0.0f, nested ? MTXMODE_APPLY : MTXMODE_NEW);
    Matrix_Scale(0.4f, 0.4f, 0.4f, MTXMODE_APPLY);
    Matrix_RotateX(-1.6f, MTXMODE_APPLY);
    Matrix_RotateY(angle, MTXMODE_APPLY);
    Mtx* m = Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__);
    Matrix_Pop();
    if (!show) {
        return;
    }
    Gfx setup[2];
    Gfx_SetupDL(setup, SETUPDL_42);
    dl.push_back(gsDPPipeSync());
    dl.push_back(setup[0]);
    dl.push_back(gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE));
    dl.push_back(gsSPMatrix(m, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
    dl.push_back(gsDPSetPrimColor(0, 0xFF, c.r, c.g, c.b, 255));
    dl.push_back(gsSPDisplayListOTRFilePath(gCompassArrowDL)); // an OTR path: the gs form does not resolve it
}

// The centre of a box whose top-left is (left, top) in N64 px, following the minimap's HUD cosmetics (RsMinimap.cpp).
P Centre(float left, float top, float w, float h) {
    const int32_t posType = CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0);
    const bool margins = CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.UseMargins"), 0) != 0;
    const float posX = (float)CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosX"), 0);
    const float posY = (float)CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosY"), 0);
    const float mL = margins ? (float)CVarGetInteger(CVAR_COSMETIC("HUD.Margin.L"), 0) : 0.0f;
    const float mR = margins ? (float)CVarGetInteger(CVAR_COSMETIC("HUD.Margin.R"), 0) : 0.0f;
    top += margins ? (float)CVarGetInteger(CVAR_COSMETIC("HUD.Margin.B"), 0) : 0.0f;
    if (posType == ANCHOR_LEFT) {
        left = OTRGetDimensionFromLeftEdge(left + posX + mL);
    } else if (posType == ANCHOR_NONE) {
        left = posX;
    } else {
        left = OTRGetDimensionFromRightEdge(left + (posType == ANCHOR_RIGHT ? posX : 0.0f) + mR);
    }
    if (posType != ORIGINAL_LOCATION) {
        top += posY;
    }
    return { left + w / 2 - SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2 - (top + h / 2) };
}

} // namespace

extern "C" bool RsDungeonMap_Handles(PlayState* play) {
    return play != nullptr && RsDungeon_IsScene(play->sceneNum);
}

// File-static, not in the anonymous namespace: OPEN_DISPS (RsMinimap.cpp says why).
extern "C" void RsDungeonMap_Draw(PlayState* play, bool visible) {
    Track(play);
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    static std::vector<Gfx> dl; // the interpreter walks it after the frame is built; cleared at the next draw
    dl.clear();

    const RsDungeonMapStyle style = Style();
    const float alpha = (float)(uint8_t)play->interfaceCtx.minimapAlpha;
    const bool held = !Map().needsMapItem || (sDungeon->items >> RS_DUNGEON_MAP & 1);
    const bool show = visible && held && alpha > 0 && sArea >= 0;
    const bool mirror = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0;
    const Player* player = GET_PLAYER(play);
    const P link = ToTile(player->actor.world.pos.x, player->actor.world.pos.z);
    const P entry = ToTile(sEntryX, sEntryZ);

    // Where the map sits: `mid` (tiles) lands on `at` (screen), `scale` N64 px a tile.
    P mid = link, at = Centre(kBoxLeft, kBoxTop, kBoxW, kBoxH);
    float scale = 1.0f;
    if (style == RS_DUNGEON_MAP_ROUND) {
        const float d = 2.0f * RS_MINIMAP_SCREEN_RADIUS;
        at = Centre(248.0f, 164.0f, d, d); // RsMinimap's box
        scale = (float)RS_MINIMAP_SCREEN_RADIUS / RsMinimap_RadiusTiles();
    } else {
        const Area all = { "", "", 0, 0, 0, Map().width, Map().depth };
        const bool room = style == RS_DUNGEON_MAP_ROOM && sArea >= 0;
        const Area& b = room ? Map().areas[sArea] : all;
        mid = { (b.x0 + b.x1) / 2.0f, (b.y0 + b.y1) / 2.0f };
        const float pad = 2.0f * kBoxPad;
        scale = std::min({ (kBoxW - pad) / (b.x1 - b.x0), (kBoxH - pad) / (b.y1 - b.y0), kRoomScaleMax });
        if (room) {
            const float w = (b.x1 - b.x0) * scale + pad, h = (b.y1 - b.y0) * scale + pad;
            at = Centre(kBoxLeft + kBoxW - w, kBoxTop + kBoxH - h, w, h);
        }
    }
    const float flip = mirror ? -1.0f : 1.0f;
    auto toScreen = [&](const P& t) { return P{ at.x + (t.x - mid.x) * scale * flip, at.y + (t.y - mid.y) * scale }; };

    // Keyed by area and style, so a change of either jumps instead of sliding across for one tick.
    static const char sKey = 0;
    FrameInterpolation_RecordOpenChild(&sKey, sDungeon->scene * 10000 + (style == RS_DUNGEON_MAP_ROOM ? sArea + 1 : 1000 + style * 10 + sFloor));
    Matrix_Translate(at.x, at.y, 0.0f, MTXMODE_NEW);
    Matrix_Scale(flip * scale / kFix, scale / kFix, 1.0f, MTXMODE_APPLY);
    Matrix_Translate(-mid.x * kFix, -mid.y * kFix, 0.0f, MTXMODE_APPLY);
    Mtx* map = Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__);

    Painter p{ gfxCtx, &dl };
    std::vector<P> circle;
    if (show) {
        dl.push_back(gsDPPipeSync());
        dl.push_back(gsSPMatrix(map, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
        if (style == RS_DUNGEON_MAP_ROOM) {
            Color_RGB8 c = { 0, 255, 255 }; // vanilla's minimap colour and its cosmetic
            if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.Changed"), 0)) {
                c = CVarGetColor24(CVAR_COSMETIC("HUD.Minimap.Value"), c);
            }
            const uint8_t rgb[3] = { c.r, c.g, c.b };
            p.State();
            p.Colour(rgb, alpha * kFillAlpha);
            p.Floor(sArea);
            p.Colour(rgb, alpha);
            p.Walls(sArea, kLine / scale);
            p.Colour(kDoor, alpha);
            p.Doors(1u << sArea, 1.8f / scale);
        } else if (style == RS_DUNGEON_MAP_FLOOR) {
            PaintFloor(p, sFloor, play->state.frames, scale, alpha);
        } else {
            constexpr int32_t kSides = 48;
            const float r = (float)RsMinimap_RadiusTiles();
            std::vector<P> disc(kSides);
            circle.resize(kSides);
            for (int32_t i = 0; i < kSides; i++) {
                const float a = 2 * kPi * i / kSides;
                circle[i] = { link.x + std::cos(a) * r, link.y + std::sin(a) * r };
                const float rim = r + 1.0f / scale;
                disc[i] = { link.x + std::cos(a) * rim, link.y + std::sin(a) * rim };
            }
            p.State();
            p.Colour(kRoundBg, alpha);
            p.in = disc;
            p.Poly();
            p.clip = &circle;
            const uint32_t shown = VisitedOn(sFloor);
            for (int32_t a = 0; a < AreaCount(); a++) {
                if (shown >> a & 1) {
                    p.Colour(a == sArea ? kRoundHere : kRoundFloor, alpha);
                    p.Floor(a);
                }
            }
            p.Colour(kRoundWall, alpha);
            for (int32_t a = 0; a < AreaCount(); a++) {
                if (shown >> a & 1) {
                    p.Walls(a, 0.6f / scale);
                }
            }
            p.Colour(kDoor, alpha);
            p.Doors(shown, 1.4f / scale);
        }
    }

    // The arrows, behind vanilla's own alpha gate: Link's, then the red one over it.
    const bool arrows = show && alpha >= 0xAA;
    sLinkAngle = ArrowAngle(sLinkAngle, player->actor.shape.rot.y, mirror);
    sEntryAngle = ArrowAngle(sEntryAngle, sEntryYaw, mirror);
    const P ls = toScreen(link), es = toScreen(entry);
    const bool entryIn = style != RS_DUNGEON_MAP_ROUND ||
                         std::hypot(es.x - at.x, es.y - at.y) < RS_MINIMAP_SCREEN_RADIUS - 2.0f;
    Arrow(gfxCtx, dl, ls.x, ls.y, sLinkAngle, RsMinimap_LinkColor(), arrows, false);
    Arrow(gfxCtx, dl, es.x, es.y, sEntryAngle, RsMinimap_EntranceColor(), arrows && entryIn, false);
    FrameInterpolation_RecordCloseChild();

    sDrawn = show;
    sWords = (int32_t)dl.size();
    if (dl.empty()) {
        return;
    }
    dl.push_back(gsDPPipeSync());
    dl.push_back(gsSPEndDisplayList());
    OPEN_DISPS(gfxCtx);
    gSPDisplayList(OVERLAY_DISP++, dl.data());
    CLOSE_DISPS(gfxCtx);
}

namespace {
struct PageBox {
    float cx, cy, scale; // the map's centre in the menu's game space, and its px a tile
};
PageBox PageLayout(float x0, float y0, float x1, float y1) {
    const float top = y0 + 26.0f; // room for the two lines of text
    return { (x0 + x1) / 2, (top + y1) / 2,
             std::min((x1 - x0 - 8) / Map().width, (y1 - top - 4) / Map().depth) };
}
int32_t ViewFloor() {
    return sViewFloor >= 0 && sViewFloor < (int32_t)Map().floors.size() ? sViewFloor : sFloor;
}
} // namespace

void RsDungeonMap_PageBox(float x0, float y0, float x1, float y1, float* x, float* y, float* w, float* h) {
    const PageBox b = PageLayout(x0, y0, x1, y1);
    *w = Map().width * b.scale;
    *h = Map().depth * b.scale;
    *x = b.cx - *w / 2;
    *y = b.cy - *h / 2;
}

bool RsDungeonMap_PageNextFloor() {
    const uint32_t visited = VisitedFloors() | 1u << sFloor;
    const int32_t count = (int32_t)Map().floors.size(), view = ViewFloor();
    for (int32_t i = 1; i < count; i++) {
        const int32_t f = (view + i) % count;
        if (visited >> f & 1) {
            sViewFloor = f;
            return true;
        }
    }
    return false;
}

void RsDungeonMap_PageReset() {
    sViewFloor = -1;
}

void RsDungeonMap_DrawPage(PlayState* play, float x0, float y0, float x1, float y1) {
    GraphicsContext* gfxCtx = nullptr;
    std::vector<Gfx>* dl = nullptr;
    if (!RsMenu_BeginRawDraw(&gfxCtx, &dl)) {
        return;
    }
    const RsDungeonLayout& m = Map();
    const int32_t view = ViewFloor();
    const PageBox box = PageLayout(x0, y0, x1, y1);
    const float scale = box.scale;
    const P at = { box.cx - SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2 - box.cy };
    const P mid = { m.width / 2.0f, m.depth / 2.0f };
    static uint32_t sTick = 0; // the world's own clock stands still under the menu
    sTick++;

    Matrix_Push();
    Matrix_Translate(at.x, at.y, 0.0f, MTXMODE_APPLY);
    Matrix_Scale(scale / kFix, scale / kFix, 1.0f, MTXMODE_APPLY);
    Matrix_Translate(-mid.x * kFix, -mid.y * kFix, 0.0f, MTXMODE_APPLY);
    dl->push_back(gsSPMatrix(Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
    Matrix_Pop();
    Painter p{ gfxCtx, dl };
    PaintFloor(p, view, sTick, scale, 255.0f);

    const Player* player = GET_PLAYER(play);
    const P link = ToTile(player->actor.world.pos.x, player->actor.world.pos.z);
    const P entry = ToTile(sEntryX, sEntryZ);
    Arrow(gfxCtx, *dl, at.x + (link.x - mid.x) * scale, at.y + (link.y - mid.y) * scale, sLinkAngle, RsMinimap_LinkColor(),
          view == sFloor, true);
    Arrow(gfxCtx, *dl, at.x + (entry.x - mid.x) * scale, at.y + (entry.y - mid.y) * scale, sEntryAngle,
          RsMinimap_EntranceColor(), view == sEntryFloor, true);
    // Leave the modelview the page was handed.
    dl->push_back(gsSPMatrix(Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));

    const int16_t cx = (int16_t)((x0 + x1) / 2);
    RsMenu_DrawTextCentred((RsDungeon_Title(*sDungeon) + " - " + m.floors[view].label).c_str(), cx, (int16_t)(y0 + 2),
                           RS_DUNGEON_TITLE_SCALE, 255, 255, 255, 255);
    if (sArea >= 0 && view == sFloor) {
        RsMenu_DrawTextCentred(RsDungeon_AreaName(*sDungeon, sArea).c_str(), cx, (int16_t)(y0 + 15),
                               RS_DUNGEON_AREA_SCALE, 120, 220, 255, 255);
    }
}

namespace {

// --- the live file ---------------------------------------------------------------------------------------------------
// dungeon-maps/<slug>.json beside the exe, written by gen-dungeon-map.ts --live. Never read until `dungeonmap reload`,
// so a leftover one cannot hide what a build compiled in; from then on a newer one is picked up within a second.
// It is one dungeon's at a time: the one the command was typed in.
std::filesystem::file_time_type sLiveTime;
const RsDungeon* sLive = nullptr;

std::filesystem::path LivePath() {
    return std::filesystem::path(Ship::Context::GetPathRelativeToAppDirectory("dungeon-maps")) / (sDungeon->slug + ".json");
}

// Puts `next` in use. Link's own area is carried by id, as the visited ones are.
void Use(const RsDungeonLayout* next) {
    const std::string was = sArea >= 0 ? Map().areas[sArea].id : "";
    RsDungeon_SetLayout(*sDungeon, next);
    sArea = -1;
    for (size_t i = 0; i < next->areas.size(); i++) {
        if (next->areas[i].id == was) {
            sArea = (int32_t)i;
        }
    }
    sFloor = sArea >= 0 ? next->areas[sArea].floor : 0;
    sEntryFloor = std::min(sEntryFloor, (int32_t)next->floors.size() - 1);
    sViewFloor = -1;
}

bool ReadLive(std::string* error) {
    std::error_code ec;
    const std::filesystem::path path = LivePath();
    const auto time = std::filesystem::last_write_time(path, ec);
    std::ifstream in(path, std::ios::binary);
    if (ec || !in) {
        *error = "no_file";
        return false;
    }
    sLiveTime = time;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::unique_ptr<RsDungeonLayout> next = RsDungeonLayout_Parse(sDungeon->slug, text, error);
    if (next == nullptr) {
        return false;
    }
    Use(next.release());
    return true;
}

void PollLiveFile() {
    static int32_t sWait = 0;
    if (sLive != sDungeon || ++sWait < 20) {
        return;
    }
    sWait = 0;
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(LivePath(), ec);
    std::string error;
    if (!ec && time != sLiveTime) {
        if (ReadLive(&error)) {
            SPDLOG_INFO("DungeonMap: reread the live file");
        } else {
            SPDLOG_ERROR("DungeonMap: the live file does not read, keeping the last one: {}", error);
        }
    }
}

} // namespace

int32_t RsDungeonMapConsole_Run(const std::vector<std::string>& args, std::vector<std::string>& lines) {
    const std::string sub = args.empty() ? "status" : args[0];
    char buf[480];
    if (!RsDungeonMap_Handles(gPlayState) || sDungeon != RsDungeon_Current()) { // or not drawn there yet
        lines.push_back("op=" + sub + " result=error error=not_in_a_dungeon");
        return 1;
    }
    if (sub == "style") {
        int32_t want = -1;
        for (int32_t i = 0; i < RS_DUNGEON_MAP_STYLES; i++) {
            if (args.size() >= 2 && args[1] == StyleName((RsDungeonMapStyle)i)) {
                want = i;
            }
        }
        if (want < 0) {
            lines.push_back("op=style result=error error=bad_style want=room|floor|round");
            return 1;
        }
        CVarSetInteger(CVAR_RS_DUNGEON_MAP_STYLE, want);
        CVarSave();
    } else if (sub == "reveal") {
        sDungeon->visited = (uint32_t)((1ull << AreaCount()) - 1);
    } else if (sub == "fog") {
        sDungeon->visited = sArea >= 0 ? 1u << sArea : 0;
    } else if (sub == "areas") {
        for (int32_t a = 0; a < AreaCount(); a++) {
            std::snprintf(buf, sizeof(buf), "op=area index=%d id=%s floor=%s visited=%d here=%d name=\"%s\"", a,
                          Map().areas[a].id.c_str(), Map().floors[Map().areas[a].floor].label.c_str(),
                          (int)(sDungeon->visited >> a & 1), a == sArea ? 1 : 0, RsDungeon_AreaName(*sDungeon, a).c_str());
            lines.push_back(buf);
        }
        return 0;
    } else if (sub == "reload") {
        std::string error;
        if (args.size() >= 2 && args[1] == "compiled") {
            sLive = nullptr;
            std::unique_ptr<RsDungeonLayout> compiled = RsDungeon_CompiledLayout(*sDungeon);
            if (compiled != nullptr) {
                Use(compiled.release());
            }
        } else if (ReadLive(&error)) {
            sLive = sDungeon;
        } else {
            lines.push_back("op=reload result=error error=\"" + error + "\" want=" + sDungeon->slug + ".json in dungeon-maps, by gen-dungeon-map.ts --live");
            return 1;
        }
    } else if (sub != "status") {
        lines.push_back("usage: dungeonmap [status] | areas | style room|floor|round | reveal | fog | reload [compiled]");
        return 1;
    }
    const Player* player = GET_PLAYER(gPlayState);
    const P t = ToTile(player->actor.world.pos.x, player->actor.world.pos.z);
    std::snprintf(buf, sizeof(buf),
                  "op=status dungeon=%s drawn=%d style=%s area=%d name=\"%s\" visited=0x%X changes=%d tile=%.2f,%.2f "
                  "entry=%.0f,%.0f words=%d doors=%d floor=%s entry_floor=%s view=%s floors_visited=0x%X source=%s",
                  sDungeon->slug.c_str(), sDrawn ? 1 : 0, StyleName(Style()), sArea,
                  sArea >= 0 ? RsDungeon_AreaName(*sDungeon, sArea).c_str() : "",
                  sDungeon->visited, sChanges, t.x, t.y, sEntryX, sEntryZ, sWords, gPlayState->transiActorCtx.numActors,
                  Map().floors[sFloor].label.c_str(), Map().floors[sEntryFloor].label.c_str(),
                  Map().floors[ViewFloor()].label.c_str(), VisitedFloors(), sLive == sDungeon ? "live" : "compiled");
    lines.push_back(buf);
    return 0;
}

namespace {

const ConsoleSink::Command dungeonMapCommand(
    "dungeonmap", RsDungeonMapConsole_Run,
    "The map of the dungeon Link is in: status | areas | style room|floor|round | reveal | fog | reload.",
    { { "status|areas|style|reveal|fog|reload", Ship::ArgumentType::TEXT, true },
      { "argument", Ship::ArgumentType::TEXT, true } });

const ConsoleSink::Hints dungeonMapHints("dungeonmap", R"(
status                  the area Link is in, the style and what last drew
areas                   every area, and which are visited
style                   the HUD map's look (saved)
  room                  vanilla's: only the area Link is in (default)
  floor                 the whole floor, visited areas only
  round                 the round minimap's look, centred on Link
reveal                  marks every area visited (the next save keeps it)
reload                  reads the live file gen-dungeon-map.ts --live wrote, and every later write of it
  compiled              back to the map this build was made with
fog                     forgets every area but this one (the next save keeps it)
)");

} // namespace

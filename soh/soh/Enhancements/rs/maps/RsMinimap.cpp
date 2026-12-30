// The HUD minimap in RS scenes (sturdy-bassoon#306): see RsMinimap.h.
#include "RsMinimap.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>

#include "WorldMap.h"
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/Enhancements/rs/sprites/RsSprites.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/cvar_prefixes.h"
#include "soh/frame_interpolation.h"

extern "C" {
#include <z64.h>
#include "global.h"
#include "functions.h"
#include "macros.h"
#include "objects/gameplay_keep/gameplay_keep.h"
extern PlayState* gPlayState;
// z_map_exp.c (sturdy-bassoon#306): where and which way Link came into the scene, as the red arrow uses it.
void Minimap_GetPlayerInitial(s16* x, s16* z, s16* direction);
// OTRGlobals.h declares these for C only.
uint32_t OTRGetGameRenderHeight();
float OTRGetDimensionFromLeftEdge(float v);
float OTRGetDimensionFromRightEdge(float v);
}

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr int32_t kSides = 64;  // the circle's polygon
constexpr float kAnchorCell = 128.0f; // the anchor's grid, in image pixels
constexpr float kFix = 4.0f;    // vertex units an image pixel: sub-pixel circle edges, the whole image in s16
// Where the circle's bounding box sits by default, in N64 top-left pixels: vanilla's overworld map corner
// (R_OW_MINIMAP_X/Y's 238/164 start, nudged so a 64 px circle sits inside 248..312 x 164..228).
constexpr float kBoxLeft = 248.0f;
constexpr float kBoxTop = 164.0f;
// The map's background colour (TLUT entry 0, #101114), for the disc under it.
constexpr uint8_t kBg[3] = { 0x10, 0x11, 0x14 };

// This frame's mapping, set by RsMinimap_Draw and read by the arrow redirect and WorldToScreen.
struct Frame {
    bool drawing = false; // inside RsMinimap_Draw's arrow section
    bool visible = false;
    int16_t scene = -1;
    float lpx = 0, lpy = 0;    // Link's pixel
    float scale = 1;           // screen px an image px
    float rot = 0;             // radians, applied to geometry space (y up)
    bool mirror = false;
    float cx = 0, cy = 0;      // the centre, centre-origin y-up N64 px
    float rimPx = 0;           // RS_MINIMAP_SCREEN_RADIUS
    std::vector<Gfx>* dl = nullptr;
    GraphicsContext* gfxCtx = nullptr;
    Mtx* mapMtx = nullptr;     // the map's modelview this frame: the map-space arrows draw under it
};
Frame sFrame;
RsMinimapStats sStats = {};
float sRotUnwrapped = 0.0f;     // the map's turn, kept continuous so interpolation never spins it the long way
float sLinkArrowUnwrapped = 0.0f;
bool sBilerp = true;            // `minimap filter`: bilinear (default) or point sampling, for the #306 flicker A/B
bool sSnap = true;              // `minimap snap`: north-up scroll on whole screen pixels (default), for the A/B
float sSnapGrid = 0.0f;         // last frame's snap step in HUD ortho units (0: none), for the status line
bool sLastArrowOut = false;     // the last RsMinimap_DrawArrow left nothing inside the circle
// The arrow's silhouette, measured off vanilla's gCompassArrowDL at its 0.4 scale: a triangle 7.6 N64 px from
// tip to base and 3.8 across the base, its origin in the middle of that length.
constexpr float kArrowHalfLen = RS_MINIMAP_ARROW_HALF_LEN;
constexpr float kArrowHalfWidth = RS_MINIMAP_ARROW_HALF_WIDTH;

std::vector<Gfx>& Dl() {
    static std::vector<Gfx> dl; // the interpreter walks it after the frame is built; cleared at the next draw
    return dl;
}

float WrapPi(float a) {
    while (a > kPi) {
        a -= 2 * kPi;
    }
    while (a < -kPi) {
        a += 2 * kPi;
    }
    return a;
}

// The nearest value to `prev` that is `target` modulo 2 pi.
float Unwrap(float prev, float target) {
    return prev + WrapPi(target - prev);
}

// Image pixel delta -> screen delta (centre-origin, y up): y flipped, scaled, rotated, mirrored.
void PixelDeltaToScreen(float dx, float dy, float* sx, float* sy) {
    const float gx = dx * sFrame.scale;
    const float gy = -dy * sFrame.scale;
    const float c = std::cos(sFrame.rot), s = std::sin(sFrame.rot);
    float rx = gx * c - gy * s;
    const float ry = gx * s + gy * c;
    if (sFrame.mirror) {
        rx = -rx;
    }
    *sx = rx;
    *sy = ry;
}

// World position -> screen, where it really is (no pin: the owner, 2026-11-07, "arrows belong to the map").
// *inside: the point is within the circle. False with no map.
bool ToScreen(float x, float z, float* sx, float* sy, bool* inside) {
    float px = 0, py = 0;
    if (!RsWorldMap_WorldToPixel(sFrame.scene, x, z, &px, &py)) {
        return false;
    }
    float dx = 0, dy = 0;
    PixelDeltaToScreen(px - sFrame.lpx, py - sFrame.lpy, &dx, &dy);
    *sx = sFrame.cx + dx;
    *sy = sFrame.cy + dy;
    if (inside != nullptr) {
        *inside = std::sqrt(dx * dx + dy * dy) <= sFrame.rimPx;
    }
    return true;
}

// A world heading (yaw, the way Link's own faces: sin/cos on x/z) -> its direction on this minimap's screen,
// as the angle vanilla's arrow rotation takes. Vanilla maps world x to screen right and z to screen down, and turns
// gCompassArrowDL by (0x7FFF - yaw) / 0x400 / 10 radians; this finds the yaw that would point the same way on
// screen and uses the same formula (unquantized).
float ArrowAngle(float x, float z, s16 yaw) {
    const float yr = yaw * (kPi / 32768.0f);
    float p0x = 0, p0y = 0, p1x = 0, p1y = 0;
    RsWorldMap_WorldToPixel(sFrame.scene, x, z, &p0x, &p0y);
    RsWorldMap_WorldToPixel(sFrame.scene, x + std::sin(yr) * 100.0f, z + std::cos(yr) * 100.0f, &p1x, &p1y);
    float ux = 0, uy = 0;
    PixelDeltaToScreen(p1x - p0x, p1y - p0y, &ux, &uy);
    const float screenYaw = std::atan2(ux, -uy); // vanilla's: (sin, -cos) is (right, up)
    return (32767.0f - screenYaw * (32768.0f / kPi)) / 10240.0f;
}

void PushArrow(float sx, float sy, float angle, Color_RGB8 color, bool emit) {
    std::vector<Gfx>& dl = *sFrame.dl;
    // (sx, sy) is already in the HUD ortho's own (widened, centre-origin) space: Centre() applied the anchor.
    Matrix_Translate(sx, sy, 0.0f, MTXMODE_NEW);
    Matrix_Scale(0.4f, 0.4f, 0.4f, MTXMODE_APPLY);
    Matrix_RotateX(-1.6f, MTXMODE_APPLY);
    Matrix_RotateY(angle, MTXMODE_APPLY);
    Mtx* m = Matrix_NewMtx(sFrame.gfxCtx, (char*)__FILE__, __LINE__);
    if (!emit) {
        return;
    }
    dl.push_back(gsSPMatrix(m, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
    dl.push_back(gsDPSetPrimColor(0, 0xFF, color.r, color.g, color.b, 255));
    dl.push_back(gsSPDisplayListOTRFilePath(gCompassArrowDL)); // an OTR path: the gs form does not resolve it
    sStats.arrows++;
}

// The circle's polygon in image pixels, clipped to a rect (Sutherland-Hodgman). Convex in, convex out.
struct P {
    float x, y;
};
void ClipEdge(std::vector<P>& in, std::vector<P>& out, int axis, float bound, bool keepGreater) {
    out.clear();
    const size_t n = in.size();
    for (size_t i = 0; i < n; i++) {
        const P& a = in[i];
        const P& b = in[(i + 1) % n];
        const float av = axis == 0 ? a.x : a.y;
        const float bv = axis == 0 ? b.x : b.y;
        const bool ain = keepGreater ? av >= bound : av <= bound;
        const bool bin = keepGreater ? bv >= bound : bv <= bound;
        if (ain) {
            out.push_back(a);
        }
        if (ain != bin) {
            const float t = (bound - av) / (bv - av);
            out.push_back({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t });
        }
    }
    in.swap(out);
}

std::vector<P> sCircle;
std::vector<P> sPoly, sScratch;

void SetVtx(Vtx* v, float px, float py, float loadX, float loadY) {
    v->v.ob[0] = (int16_t)std::lround(px * kFix);
    v->v.ob[1] = (int16_t)std::lround(-py * kFix);
    v->v.ob[2] = 0;
    v->v.flag = 0;
    v->v.tc[0] = (int16_t)std::lround((px - loadX) * 32.0f);
    v->v.tc[1] = (int16_t)std::lround((py - loadY) * 32.0f);
    v->v.cn[0] = v->v.cn[1] = v->v.cn[2] = v->v.cn[3] = 255;
}

// A convex polygon as a fan, in gSPVertex loads of at most 32: each load repeats the fan's first vertex. `set`
// writes one vertex from its polygon point (position and texture coordinate).
template <class SetFn> void PushFanWith(std::vector<Gfx>& dl, const std::vector<P>& poly, SetFn set) {
    const int32_t n = (int32_t)poly.size();
    if (n < 3) {
        return;
    }
    for (int32_t start = 1; start < n - 1; start += 30) {
        const int32_t count = std::min(31, n - start); // vertices start..start+count-1, plus the first
        Vtx* v = (Vtx*)Graph_Alloc(sFrame.gfxCtx, (size_t)(count + 1) * sizeof(Vtx));
        set(&v[0], poly[0]);
        for (int32_t i = 0; i < count; i++) {
            set(&v[i + 1], poly[start + i]);
        }
        dl.push_back(gsSPVertex(v, count + 1, 0));
        for (int32_t i = 1; i < count; i++) {
            dl.push_back(gsSP1Triangle(0, i, i + 1, 0));
        }
    }
}

// The map's own fan: texture coordinates are image pixels relative to the block's load.
void PushFan(std::vector<Gfx>& dl, const std::vector<P>& poly, float loadX, float loadY) {
    PushFanWith(dl, poly, [&](Vtx* v, const P& p) { SetVtx(v, p.x, p.y, loadX, loadY); });
}

// Keeps the part of convex `in` on the inside of every edge of the convex polygon `clip` (the side its centre
// (cx, cy) is on). Sutherland-Hodgman again, against arbitrary edges.
void ClipConvex(std::vector<P>& in, std::vector<P>& out, const std::vector<P>& clip, float cx, float cy) {
    const size_t m = clip.size();
    for (size_t e = 0; e < m && in.size() >= 3; e++) {
        const P& a = clip[e];
        const P& b = clip[(e + 1) % m];
        const float ex = b.x - a.x, ey = b.y - a.y;
        const float sideC = ex * (cy - a.y) - ey * (cx - a.x);
        auto side = [&](const P& q) { return (ex * (q.y - a.y) - ey * (q.x - a.x)) * sideC; };
        out.clear();
        const size_t n = in.size();
        for (size_t i = 0; i < n; i++) {
            const P& p = in[i];
            const P& q = in[(i + 1) % n];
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

// An arrow printed on the map (the owner, 2026-11-07): a flat triangle in image pixels at (px, py), pointing along
// the image-space unit vector (ux, uy), drawn under the map's own matrix so it scrolls and turns with the map, and
// clipped to the circle like the map under it. Each call sets its own state, so it can come from any hook.
// Answers whether any of it is inside the circle.
bool DrawMapArrow(float px, float py, float ux, float uy, Color_RGB8 color) {
    const float len = kArrowHalfLen / sFrame.scale;
    const float wid = kArrowHalfWidth / sFrame.scale;
    const float nx = -uy, ny = ux;
    const float bx = px - ux * len, by = py - uy * len;
    sPoly.assign({ { px + ux * len, py + uy * len }, { bx + nx * wid, by + ny * wid }, { bx - nx * wid, by - ny * wid } });
    ClipConvex(sPoly, sScratch, sCircle, sFrame.lpx, sFrame.lpy);
    if (sPoly.size() < 3) {
        return false;
    }
    std::vector<Gfx>& dl = *sFrame.dl;
    dl.push_back(gsDPPipeSync());
    dl.push_back(gsSPMatrix(sFrame.mapMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
    dl.push_back(gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF));
    dl.push_back(gsSPLoadGeometryMode(G_SHADING_SMOOTH));
    dl.push_back(gsDPSetOtherMode(G_AD_NOTPATTERN | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT | G_TF_POINT | G_TT_NONE |
                                      G_TL_TILE | G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                                  G_AC_NONE | G_ZS_PIXEL | G_RM_XLU_SURF | G_RM_XLU_SURF2));
    dl.push_back(gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE));
    dl.push_back(gsDPSetPrimColor(0, 0, color.r, color.g, color.b, 255));
    PushFan(dl, sPoly, 0.0f, 0.0f);
    sStats.arrows++;
    return true;
}

// A world position and yaw -> its image pixel and the image-space unit vector it points along.
void MapPose(float x, float z, s16 yaw, float* px, float* py, float* ux, float* uy) {
    const float yr = yaw * (kPi / 32768.0f);
    float qx = 0, qy = 0;
    RsWorldMap_WorldToPixel(sFrame.scene, x, z, px, py);
    RsWorldMap_WorldToPixel(sFrame.scene, x + std::sin(yr) * 100.0f, z + std::cos(yr) * 100.0f, &qx, &qy);
    const float dx = qx - *px, dy = qy - *py;
    const float d = std::sqrt(dx * dx + dy * dy);
    *ux = d > 0 ? dx / d : 0.0f;
    *uy = d > 0 ? dy / d : -1.0f;
}

// Screen delta (centre-origin, y up, N64 px) -> image pixel delta: PixelDeltaToScreen undone.
void ScreenDeltaToPixel(float sx, float sy, float* dx, float* dy) {
    if (sFrame.mirror) {
        sx = -sx;
    }
    const float c = std::cos(sFrame.rot), s = std::sin(sFrame.rot);
    const float gx = sx * c + sy * s;
    const float gy = -sx * s + sy * c;
    *dx = gx / sFrame.scale;
    *dy = -gy / sFrame.scale;
}

// A map icon (#307): the sprite at `path` (tw x th texels, rw x rh RS pixels) as a quad centred on image pixel
// (px, py), upright on screen, RS_MINIMAP_ICON_TEXEL N64 px an RS PIXEL: sized by the RS picture, not the texels, so
// an upscaled repack (#312) draws sharper at the same size. Its corners are worked out in image pixels (screen right and up
// mapped back through the map's turn and scale), so it draws under the map's own matrix like the arrows: it scrolls
// and turns with the map and rides the north-up snap, where its vertices are the same every frame. Clipped to the
// circle, its texture coordinates following each clipped vertex.
RsMinimapIconState DrawMapIcon(const char* path, int32_t tw, int32_t th, int32_t rw, int32_t rh, float px, float py) {
    const float hw = rw * RS_MINIMAP_ICON_TEXEL * 0.5f;
    const float hh = rh * RS_MINIMAP_ICON_TEXEL * 0.5f;
    float rx = 0, ry = 0, ux = 0, uy = 0; // one N64 px right, and up, on screen, in image pixels
    ScreenDeltaToPixel(1.0f, 0.0f, &rx, &ry);
    ScreenDeltaToPixel(0.0f, 1.0f, &ux, &uy);
    const P tl = { px - rx * hw + ux * hh, py - ry * hw + uy * hh };
    const P across = { rx * 2 * hw, ry * 2 * hw }; // top-left -> top-right: s 0..tw
    const P down = { -ux * 2 * hh, -uy * 2 * hh }; // top-left -> bottom-left: t 0..th
    sPoly.assign({ tl, { tl.x + across.x, tl.y + across.y }, { tl.x + across.x + down.x, tl.y + across.y + down.y },
                   { tl.x + down.x, tl.y + down.y } });
    const std::vector<P> whole = sPoly;
    ClipConvex(sPoly, sScratch, sCircle, sFrame.lpx, sFrame.lpy);
    if (sPoly.size() < 3) {
        return RS_MINIMAP_ICON_OUT_OF_VIEW;
    }
    // Sutherland-Hodgman copies a vertex that is inside every edge untouched, so an icon wholly inside comes back
    // as the same four points.
    bool clipped = sPoly.size() != whole.size();
    for (size_t i = 0; !clipped && i < whole.size(); i++) {
        clipped = sPoly[i].x != whole[i].x || sPoly[i].y != whole[i].y;
    }

    std::vector<Gfx>& dl = *sFrame.dl;
    dl.push_back(gsDPPipeSync());
    dl.push_back(gsSPMatrix(sFrame.mapMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
    dl.push_back(gsSPLoadGeometryMode(G_SHADING_SMOOTH));
    dl.push_back(gsDPSetOtherMode(G_AD_NOTPATTERN | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE |
                                      G_TL_TILE | G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                                  G_AC_NONE | G_ZS_PIXEL | G_RM_XLU_SURF | G_RM_XLU_SURF2));
    dl.push_back(gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON));
    dl.push_back(gsDPSetCombineMode(G_CC_MODULATERGBA_PRIM, G_CC_MODULATERGBA_PRIM));
    dl.push_back(gsDPSetPrimColor(0, 0, 255, 255, 255, 255));
    // A tile load, clamped, as RsSprites_EmitRect's: the bilinear edge reads its own last texel.
    Gfx load[24];
    Gfx* p = load;
    gDPLoadTextureTile(p++, (u8*)path, G_IM_FMT_RGBA, G_IM_SIZ_32b, tw, th, 0, 0, tw - 1, th - 1, 0,
                       G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                       G_TX_NOLOD);
    dl.insert(dl.end(), load, p);
    // Texture coordinate of a point: solve q - tl = a * across + b * down.
    const float det = across.x * down.y - across.y * down.x;
    PushFanWith(dl, sPoly, [&](Vtx* v, const P& q) {
        const float dx = q.x - tl.x, dy = q.y - tl.y;
        const float a = det != 0 ? (dx * down.y - dy * down.x) / det : 0.0f;
        const float b = det != 0 ? (across.x * dy - across.y * dx) / det : 0.0f;
        v->v.ob[0] = (int16_t)std::lround(q.x * kFix);
        v->v.ob[1] = (int16_t)std::lround(-q.y * kFix);
        v->v.ob[2] = 0;
        v->v.flag = 0;
        v->v.tc[0] = (int16_t)std::lround(a * tw * 32.0f);
        v->v.tc[1] = (int16_t)std::lround(b * th * 32.0f);
        v->v.cn[0] = v->v.cn[1] = v->v.cn[2] = v->v.cn[3] = 255;
    });
    dl.push_back(gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF));
    sStats.icons++;
    return clipped ? RS_MINIMAP_ICON_CLIPPED : RS_MINIMAP_ICON_DRAWN;
}

void OnBlock(Gfx** gfx,int16_t bx, int16_t by, int16_t bw, int16_t bh, int16_t loadX, int16_t loadY, void* user) {
    std::vector<Gfx>& dl = *sFrame.dl;
    // ForEachBlock wrote this block's load at *gfx, inside dl's spare room; take it into dl's length.
    dl.resize((size_t)(*gfx - dl.data()));
    sPoly = sCircle;
    ClipEdge(sPoly, sScratch, 0, (float)bx, true);
    ClipEdge(sPoly, sScratch, 0, (float)(bx + bw), false);
    ClipEdge(sPoly, sScratch, 1, (float)by, true);
    ClipEdge(sPoly, sScratch, 1, (float)(by + bh), false);
    PushFan(dl, sPoly, loadX, loadY);
    // Room for the next block's load, which ForEachBlock writes through *gfx.
    const size_t at = dl.size();
    dl.resize(at + 32);
    *gfx = &dl[at];
    (*(int32_t*)user)++;
}

// --- the walls as lines (#364) ----------------------------------------------------------------------------
// One frame's line drawing: where its vertices are measured from, and the widths, all in IMAGE pixels.
struct Lines {
    float ax = 0, ay = 0; // the anchor: vertices are (image px - anchor) * fix
    float fix = 16.0f;
    float gridX = 0;      // north-up: a screen pixel in image pixels (0: not snapped)
    float gridY = 0;
    bool odd = false;     // the straight walls are an odd number of screen pixels wide
    float wall = 0, diag = 0;       // half widths
    float wallRamp = 0, diagRamp = 0; // half the blended edge's width
    float diagAlpha = 1;
    float insideSq = 0;   // a point nearer Link than this (squared) is inside the 64-gon
    int32_t count = 0;
};
Lines sLines;

// One convex strip of a line, its alpha falling from 1 to 0 between `inner` and `outer` from the line through (px, py)
// with unit normal (nx, ny); clipped to the circle.
void PushStrip(const P& a, const P& b, const P& c, const P& d, float px, float py, float nx, float ny, float inner,
               float outer, float alpha) {
    sPoly.assign({ a, b, c, d });
    bool inside = true;
    for (const P& q : sPoly) {
        const float dx = q.x - sFrame.lpx, dy = q.y - sFrame.lpy;
        inside = inside && dx * dx + dy * dy <= sLines.insideSq;
    }
    if (!inside) {
        ClipConvex(sPoly, sScratch, sCircle, sFrame.lpx, sFrame.lpy);
    }
    PushFanWith(*sFrame.dl, sPoly, [&](Vtx* v, const P& q) {
        const float off = std::fabs((q.x - px) * nx + (q.y - py) * ny);
        const float t = std::clamp((outer - off) / (outer - inner), 0.0f, 1.0f);
        v->v.ob[0] = (int16_t)std::lround((q.x - sLines.ax) * sLines.fix);
        v->v.ob[1] = (int16_t)std::lround(-(q.y - sLines.ay) * sLines.fix);
        v->v.ob[2] = 0;
        v->v.flag = 0;
        v->v.tc[0] = v->v.tc[1] = 0;
        v->v.cn[0] = v->v.cn[1] = v->v.cn[2] = 255;
        v->v.cn[3] = (uint8_t)std::lround(255.0f * alpha * t);
    });
}

// A wall coordinate moved onto the screen's pixel grid (north-up): a pixel's centre for an odd width, its edge for an
// even one, so equal walls cover equal pixels. The anchor is on the grid, so it can be measured from.
float SnapLine(float v, float anchor, float grid) {
    if (grid <= 0.0f) {
        return v;
    }
    const float r = (v - anchor) / grid;
    return anchor + (sLines.odd ? std::floor(r) + 0.5f : std::round(r)) * grid;
}

void OnEdge(float x0, float y0, float x1, float y1, bool meets0, bool meets1, void*) {
    const bool diagonal = x0 != x1 && y0 != y1;
    x0 = SnapLine(x0, sLines.ax, sLines.gridX);
    x1 = SnapLine(x1, sLines.ax, sLines.gridX);
    y0 = SnapLine(y0, sLines.ay, sLines.gridY);
    y1 = SnapLine(y1, sLines.ay, sLines.gridY);
    const float len = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    if (len <= 0.0f) {
        return;
    }
    const float half = diagonal ? sLines.diag : sLines.wall;
    const float ramp = diagonal ? sLines.diagRamp : sLines.wallRamp;
    const float inner = std::max(half - ramp, 0.0f), outer = half + ramp;
    const float ux = (x1 - x0) / len, uy = (y1 - y0) / len;
    const float nx = -uy, ny = ux;
    // An end that meets another wall reaches into it to close the corner: a straight one by its half width, a
    // diagonal by tan(22.5 degrees) of it, whose corners then stay inside the straight wall's. A free end stops flat
    // at its point, so a doorway keeps its whole width.
    const float reach = diagonal ? half * 0.4142f : half;
    const P a = { x0 - (meets0 ? ux * reach : 0.0f), y0 - (meets0 ? uy * reach : 0.0f) };
    const P b = { x1 + (meets1 ? ux * reach : 0.0f), y1 + (meets1 ? uy * reach : 0.0f) };
    auto at = [&](const P& p, float off) { return P{ p.x + nx * off, p.y + ny * off }; };
    const float alpha = diagonal ? sLines.diagAlpha : 1.0f;
    if (inner > 0.0f) {
        PushStrip(at(a, -inner), at(b, -inner), at(b, inner), at(a, inner), x0, y0, nx, ny, inner, outer, alpha);
    }
    PushStrip(at(a, inner), at(b, inner), at(b, outer), at(a, outer), x0, y0, nx, ny, inner, outer, alpha);
    PushStrip(at(a, -outer), at(b, -outer), at(b, -inner), at(a, -inner), x0, y0, nx, ny, inner, outer, alpha);
    sLines.count++;
}

// The circle's centre on screen (centre-origin, y up), following vanilla's minimap cosmetics: the anchor, PosX/Y
// and the HUD margins, the way Minimap_Draw places its overworld map.
void Centre(float* cx, float* cy) {
    const int32_t posType = CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0);
    const bool margins = CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.UseMargins"), 0) != 0;
    const float posX = (float)CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosX"), 0);
    const float posY = (float)CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosY"), 0);
    const float mL = margins ? (float)CVarGetInteger(CVAR_COSMETIC("HUD.Margin.L"), 0) : 0.0f;
    const float mR = margins ? (float)CVarGetInteger(CVAR_COSMETIC("HUD.Margin.R"), 0) : 0.0f;
    const float mB = margins ? (float)CVarGetInteger(CVAR_COSMETIC("HUD.Margin.B"), 0) : 0.0f;
    const float r = (float)RS_MINIMAP_SCREEN_RADIUS;
    float left = 0.0f; // the box's left edge, in the HUD's widened top-left pixels
    float top = kBoxTop + mB;
    if (posType == ANCHOR_LEFT) {
        left = OTRGetDimensionFromLeftEdge(kBoxLeft + posX + mL);
        top += posY;
    } else if (posType == ANCHOR_RIGHT) {
        left = OTRGetDimensionFromRightEdge(kBoxLeft + posX + mR);
        top += posY;
    } else if (posType == ANCHOR_NONE) {
        left = posX;
        top += posY;
    } else {
        left = OTRGetDimensionFromRightEdge(kBoxLeft + mR);
    }
    *cx = left + r - SCREEN_WIDTH / 2;
    *cy = SCREEN_HEIGHT / 2 - (top + r);
}

} // namespace

extern "C" Color_RGB8 RsMinimap_LinkColor(void) {
    Color_RGB8 color = { 200, 255, 0 };
    if (CVarGetInteger(CVAR_COSMETIC("HUD.MinimapPosition.Changed"), 0)) {
        color = CVarGetColor24(CVAR_COSMETIC("HUD.MinimapPosition.Value"), color);
    }
    return color;
}

extern "C" Color_RGB8 RsMinimap_EntranceColor(void) {
    Color_RGB8 color = { 200, 0, 0 };
    if (CVarGetInteger(CVAR_COSMETIC("HUD.MinimapEntrance.Changed"), 0)) {
        color = CVarGetColor24(CVAR_COSMETIC("HUD.MinimapEntrance.Value"), color);
    }
    return color;
}

// Vanilla's sPlayerInitial*, its direction kept in vanilla's 1/64-turn steps, as a world yaw.
extern "C" void RsMinimap_EntrancePose(f32* x, f32* z, s16* yaw) {
    s16 ex = 0, ez = 0, edir = 0;
    Minimap_GetPlayerInitial(&ex, &ez, &edir);
    *x = ex;
    *z = ez;
    *yaw = (s16)(0x7FFF - edir * 0x400);
}

extern "C" bool RsMinimap_Handles(PlayState* play) {
    return play != nullptr && RsWorldMap_Info(play->sceneNum, nullptr);
}

extern "C" bool RsMinimap_Rotate(void) {
    return CVarGetInteger(CVAR_RS_MINIMAP_ROTATE, 0) != 0;
}

extern "C" void RsMinimap_SetRotate(bool rotate) {
    CVarSetInteger(CVAR_RS_MINIMAP_ROTATE, rotate ? 1 : 0);
    CVarSave();
}

extern "C" int32_t RsMinimap_RadiusTiles(void) {
    return std::clamp(CVarGetInteger(CVAR_RS_MINIMAP_RADIUS, RS_MINIMAP_RADIUS_DEFAULT), RS_MINIMAP_RADIUS_MIN,
                      RS_MINIMAP_RADIUS_MAX);
}

extern "C" void RsMinimap_SetRadiusTiles(int32_t tiles) {
    CVarSetInteger(CVAR_RS_MINIMAP_RADIUS, std::clamp(tiles, RS_MINIMAP_RADIUS_MIN, RS_MINIMAP_RADIUS_MAX));
    CVarSave();
}

extern "C" RsMinimapWalls RsMinimap_Walls(void) {
    return CVarGetInteger(CVAR_RS_MINIMAP_WALLS, RS_MINIMAP_WALLS_DEFAULT) == RS_MINIMAP_WALLS_LINES
               ? RS_MINIMAP_WALLS_LINES
               : RS_MINIMAP_WALLS_IMAGE;
}

extern "C" void RsMinimap_SetWalls(RsMinimapWalls walls) {
    CVarSetInteger(CVAR_RS_MINIMAP_WALLS, (int32_t)walls);
    CVarSave();
}

namespace {
bool SaveInRange(const char* cvar, int32_t v, int32_t lo, int32_t hi) {
    if (v < lo || v > hi) {
        return false;
    }
    CVarSetInteger(cvar, v);
    CVarSave();
    return true;
}
} // namespace

extern "C" int32_t RsMinimap_WallWidth(void) {
    return std::clamp(CVarGetInteger(CVAR_RS_MINIMAP_WALL_WIDTH, RS_MINIMAP_WALL_WIDTH_DEFAULT),
                      RS_MINIMAP_WALL_WIDTH_MIN, RS_MINIMAP_WALL_WIDTH_MAX);
}

extern "C" bool RsMinimap_SetWallWidth(int32_t hundredths) {
    return SaveInRange(CVAR_RS_MINIMAP_WALL_WIDTH, hundredths, RS_MINIMAP_WALL_WIDTH_MIN, RS_MINIMAP_WALL_WIDTH_MAX);
}

extern "C" int32_t RsMinimap_DiagWidth(void) {
    return std::clamp(CVarGetInteger(CVAR_RS_MINIMAP_DIAG_WIDTH, RS_MINIMAP_DIAG_WIDTH_DEFAULT),
                      RS_MINIMAP_WALL_WIDTH_MIN, RS_MINIMAP_WALL_WIDTH_MAX);
}

extern "C" bool RsMinimap_SetDiagWidth(int32_t hundredths) {
    return SaveInRange(CVAR_RS_MINIMAP_DIAG_WIDTH, hundredths, RS_MINIMAP_WALL_WIDTH_MIN, RS_MINIMAP_WALL_WIDTH_MAX);
}

extern "C" int32_t RsMinimap_DiagStrength(void) {
    return std::clamp(CVarGetInteger(CVAR_RS_MINIMAP_DIAG_STRENGTH, RS_MINIMAP_DIAG_STRENGTH_DEFAULT),
                      RS_MINIMAP_DIAG_STRENGTH_MIN, RS_MINIMAP_DIAG_STRENGTH_MAX);
}

extern "C" bool RsMinimap_SetDiagStrength(int32_t percent) {
    return SaveInRange(CVAR_RS_MINIMAP_DIAG_STRENGTH, percent, RS_MINIMAP_DIAG_STRENGTH_MIN,
                       RS_MINIMAP_DIAG_STRENGTH_MAX);
}

extern "C" bool RsMinimap_WallSoft(void) {
    return CVarGetInteger(CVAR_RS_MINIMAP_WALL_SOFT, 0) != 0;
}

extern "C" void RsMinimap_SetWallSoft(bool soft) {
    CVarSetInteger(CVAR_RS_MINIMAP_WALL_SOFT, soft ? 1 : 0);
    CVarSave();
}

extern "C" void RsMinimap_GetStats(RsMinimapStats* out) {
    if (out == nullptr) {
        return;
    }
    *out = sStats;
    // Stale when the minimap has not run for a frame (a vanilla scene, the pause).
    if (gPlayState == nullptr || gPlayState->state.frames - sStats.frame > 1) {
        out->handled = RsMinimap_Handles(gPlayState);
        out->drawn = false;
        out->blocks = out->arrows = out->icons = out->words = out->lines = 0;
    }
}

extern "C" bool RsMinimap_WorldToScreen(f32 x, f32 z, f32* sx, f32* sy, bool* inside) {
    if (!sFrame.drawing) {
        return false;
    }
    float a = 0, b = 0;
    if (!ToScreen(x, z, &a, &b, inside)) {
        return false;
    }
    if (sx != nullptr) {
        *sx = a;
    }
    if (sy != nullptr) {
        *sy = b;
    }
    return true;
}

extern "C" bool RsMinimap_DrawArrow(PlayState* play, f32 x, f32 z, s16 yaw, Color_RGB8 color) {
    if (!sFrame.drawing || play == nullptr) {
        return false;
    }
    float px = 0, py = 0, ux = 0, uy = 0;
    MapPose(x, z, yaw, &px, &py, &ux, &uy);
    sLastArrowOut = !DrawMapArrow(px, py, ux, uy, color);
    return true;
}

extern "C" RsMinimapIconState RsMinimap_DrawIcon(const char* token, f32 x, f32 z, f32* sx, f32* sy) {
    // The icons' hook runs only behind the arrows' gate (visible, minimapAlpha >= 0xAA), where the circle is built.
    if (!sFrame.drawing || !sFrame.visible || sCircle.empty()) {
        return RS_MINIMAP_ICON_NOT_DRAWING;
    }
    float a = 0, b = 0, px = 0, py = 0;
    if (!ToScreen(x, z, &a, &b, nullptr) || !RsWorldMap_WorldToPixel(sFrame.scene, x, z, &px, &py)) {
        return RS_MINIMAP_ICON_NOT_DRAWING;
    }
    if (sx != nullptr) {
        *sx = a;
    }
    if (sy != nullptr) {
        *sy = b;
    }
    RsSpriteInfo info;
    const char* path = RsSprites_Path(token);
    if (path == nullptr || !RsSprites_Info(token, &info)) {
        return RS_MINIMAP_ICON_NO_SPRITE;
    }
    return DrawMapIcon(path, info.width, info.height, info.rsWidth, info.rsHeight, px, py);
}

extern "C" const char* RsMinimap_IconStateName(RsMinimapIconState state) {
    switch (state) {
        case RS_MINIMAP_ICON_DRAWN:
            return "drawn";
        case RS_MINIMAP_ICON_CLIPPED:
            return "clipped";
        case RS_MINIMAP_ICON_OUT_OF_VIEW:
            return "out_of_view";
        case RS_MINIMAP_ICON_NO_SPRITE:
            return "no_sprite";
        default:
            return "no_minimap";
    }
}

extern "C" bool RsMinimap_LastArrowOutOfView(void) {
    return sFrame.drawing && sLastArrowOut;
}

extern "C" bool RsMinimap_Snap(void) {
    return sSnap;
}

extern "C" void RsMinimap_SetSnap(bool snap) {
    sSnap = snap;
}

extern "C" float RsMinimap_SnapGrid(void) {
    return sSnapGrid;
}

extern "C" bool RsMinimap_Bilerp(void) {
    return sBilerp;
}

extern "C" void RsMinimap_SetBilerp(bool bilerp) {
    sBilerp = bilerp;
}

// File-static, not in the anonymous namespace: OPEN_DISPS redeclares FrameInterpolation_RecordOpenChild at block
// scope, and inside an anonymous namespace MSVC gives that C++ linkage (RsMenu.cpp says the same).
extern "C" void RsMinimap_Draw(PlayState* play, bool visible) {
    RsWorldMapInfo info;
    if (play == nullptr || !RsWorldMap_Info(play->sceneNum, &info)) {
        return;
    }
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    Player* player = GET_PLAYER(play);
    std::vector<Gfx>& dl = Dl();
    dl.clear();

    const uint8_t alpha = (uint8_t)play->interfaceCtx.minimapAlpha;
    const bool rotate = RsMinimap_Rotate();
    const int32_t radiusTiles = RsMinimap_RadiusTiles();
    const float radiusPx = (float)(radiusTiles * info.pxPerTile);

    sFrame.scene = play->sceneNum;
    sFrame.gfxCtx = gfxCtx;
    sFrame.dl = &dl;
    sFrame.visible = visible && alpha > 0;
    sFrame.mirror = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0;
    sFrame.rimPx = (float)RS_MINIMAP_SCREEN_RADIUS;
    sFrame.scale = sFrame.rimPx / radiusPx;
    RsWorldMap_WorldToPixel(play->sceneNum, player->actor.world.pos.x, player->actor.world.pos.z, &sFrame.lpx,
                            &sFrame.lpy);
    Centre(&sFrame.cx, &sFrame.cy);

    // The turn: rotate mode points the camera's forward direction up the screen. Measured through WorldToPixel so
    // the grid frame's own turn never has to be derived by hand.
    float rotTarget = 0.0f;
    if (rotate) {
        const float cy = Camera_GetCamDirYaw(GET_ACTIVE_CAM(play)) * (kPi / 32768.0f);
        float fx = 0, fy = 0;
        RsWorldMap_WorldToPixel(play->sceneNum, player->actor.world.pos.x + std::sin(cy) * 100.0f,
                                player->actor.world.pos.z + std::cos(cy) * 100.0f, &fx, &fy);
        const float gx = fx - sFrame.lpx, gy = -(fy - sFrame.lpy); // geometry space, y up
        rotTarget = kPi / 2 - std::atan2(gy, gx);
    }
    sRotUnwrapped = Unwrap(sRotUnwrapped, rotTarget);
    sFrame.rot = sRotUnwrapped;

    sStats.blocks = 0;
    sStats.arrows = 0;
    sStats.icons = 0;

    FrameInterpolation_RecordOpenChild(&sFrame, 0);

    // The map's matrix, recorded every frame whether or not it draws (interpolation matches ops by position).
    // Geometry (px * 4, -py * 4) -> screen: Link's pixel to the origin, scale, turn, mirror, then the centre.
    Matrix_Translate(sFrame.cx, sFrame.cy, 0.0f, MTXMODE_NEW);
    Matrix_Scale(sFrame.mirror ? -1.0f : 1.0f, 1.0f, 1.0f, MTXMODE_APPLY);
    Matrix_RotateZ(sFrame.rot, MTXMODE_APPLY);
    Matrix_Scale(sFrame.scale / kFix, sFrame.scale / kFix, 1.0f, MTXMODE_APPLY);
    Matrix_Translate(-sFrame.lpx * kFix, sFrame.lpy * kFix, 0.0f, MTXMODE_APPLY);
    // The disc's matrix is that, unsnapped: the circle stays put on screen.
    Mtx* discMtx = Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__);
    // North-up, the map's scroll lands on whole SCREEN pixels (the owner, round 3): with the scale fixed, every
    // texel then keeps the same place in the pixel grid frame to frame, so a wall line keeps its width. The step is
    // one output pixel in the HUD ortho's units (240 of them span the render height). Recorded every frame, a zero
    // step in rotate mode, and snapped again on every interpolated frame (FrameInterpolation_MatrixSnapTranslation),
    // so 60 fps snaps the in-between positions too. Only the map and what is printed on it ride it: the disc, the
    // circle's position and Link's arrow do not move.
    const uint32_t renderH = OTRGetGameRenderHeight();
    sSnapGrid = (sSnap && !rotate && renderH > 0) ? (float)SCREEN_HEIGHT / (float)renderH : 0.0f;
    // The HUD ortho reaches the GPU as s15.16, truncated: 1/160 is 409/65536, 1/120 is 546/65536 (#309). So a screen
    // pixel is a little more than 240 / H units, most of all in x, and a step without it drifts off the pixel grid
    // across the circle.
    const float snapX = sSnapGrid * (65536.0f / (160.0f * 409.0f));
    const float snapY = sSnapGrid * (65536.0f / (120.0f * 546.0f));
    FrameInterpolation_MatrixSnapTranslation(snapX, snapY);
    Mtx* mapMtx = Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__);
    sFrame.mapMtx = mapMtx;

    // The wall lines' matrix (#364): the map's, but finer and measured from an ANCHOR near Link. A tick's matrix is
    // s15.16, truncated, and a whole-map coordinate in fine units would lose a screen pixel to that; from the anchor it
    // loses a fraction of one. North-up the scale is a whole number of 65536ths, `unit`, and `fix` makes up the
    // difference, so nothing is lost and the units can be as fine as s16 allows (a quarter is added so that no float
    // rounding truncates to the one below). Rotating, the turn's sines are truncated whatever the scale, so `fix`
    // balances that against the vertices' own rounding. North-up the anchor sits on the screen's pixel grid, so the lines' translation snaps exactly as
    // the map's does. The anchor moves a cell at a time. A cell's matrix is recorded under a key of its own, and a new
    // cell is recorded one tick before it is drawn from, so the frames between always have two ticks of the same
    // anchor to interpolate: no line steps on the tick it moves.
    const bool lines = RsMinimap_Walls() == RS_MINIMAP_WALLS_LINES;
    const float screenPx = sFrame.scale * (float)std::max(renderH, 1u) / (float)SCREEN_HEIGHT; // an image px, on screen
    const float wantFix = rotate ? std::max(std::sqrt(0.5f * sFrame.scale * 65536.0f / (radiusPx + kAnchorCell / 2)), 16.0f)
                                 : std::min(24000.0f / (radiusPx + 1.5f * kAnchorCell), 128.0f);
    const float unit = std::ceil(sFrame.scale / wantFix * 65536.0f);
    sLines.fix = sFrame.scale * 65536.0f / unit;
    const float lineScale = (unit + 0.25f) / 65536.0f / (sFrame.scale / kFix); // applied over the map's scale
    sLines.gridX = snapX / sFrame.scale;
    sLines.gridY = snapY / sFrame.scale;
    auto recordCell = [&](int32_t cellX, int32_t cellY, float* ax, float* ay) {
        auto onGrid = [](float v, float grid) { return grid > 0.0f ? std::round(v / grid) * grid : v; };
        *ax = onGrid(cellX * kAnchorCell, sLines.gridX);
        *ay = onGrid(cellY * kAnchorCell, sLines.gridY);
        FrameInterpolation_RecordOpenChild(&sLines, cellX * 0x10000 + cellY);
        Matrix_Push();
        Matrix_Translate(*ax * kFix, -*ay * kFix, 0.0f, MTXMODE_APPLY);
        Matrix_Scale(lineScale, lineScale, 1.0f, MTXMODE_APPLY);
        FrameInterpolation_MatrixSnapTranslation(snapX, snapY);
        Mtx* m = Matrix_NewMtx(gfxCtx, (char*)__FILE__, __LINE__);
        Matrix_Pop();
        FrameInterpolation_RecordCloseChild();
        return m;
    };
    const int32_t cellX = (int32_t)std::floor(sFrame.lpx / kAnchorCell + 0.5f);
    const int32_t cellY = (int32_t)std::floor(sFrame.lpy / kAnchorCell + 0.5f);
    static int32_t sCellX = 0, sCellY = 0; // the cell drawn from: last tick's
    static int16_t sCellScene = -1;
    // A new scene, or a jump past the next cell (a teleport), starts again from Link's cell: the old one is too far for
    // s16 vertices.
    if (sCellScene != play->sceneNum || std::abs(cellX - sCellX) > 1 || std::abs(cellY - sCellY) > 1) {
        sCellScene = play->sceneNum;
        sCellX = cellX;
        sCellY = cellY;
    }
    Mtx* lineMtx = recordCell(sCellX, sCellY, &sLines.ax, &sLines.ay);
    if (cellX != sCellX || cellY != sCellY) {
        float ax = 0, ay = 0;
        recordCell(cellX, cellY, &ax, &ay);
        sCellX = cellX;
        sCellY = cellY;
    }
    sLines.count = 0;
    float wallPx = std::max(RsMinimap_WallWidth() / 100.0f * info.pxPerTile * screenPx, 1.0f);
    if (sSnapGrid > 0.0f) {
        wallPx = std::round(wallPx); // whole pixels on the pixel grid
    }
    const float diagPx = std::max(RsMinimap_DiagWidth() / 100.0f * info.pxPerTile * screenPx, 1.0f);

    if (sFrame.visible) {
        // The circle in image pixels, around Link.
        sCircle.resize(kSides);
        for (int32_t i = 0; i < kSides; i++) {
            const float a = (2 * kPi * i) / kSides;
            sCircle[i] = { sFrame.lpx + std::cos(a) * radiusPx, sFrame.lpy - std::sin(a) * radiusPx };
        }
        dl.reserve(1024);
        dl.push_back(gsDPPipeSync());
        dl.push_back(gsSPMatrix(discMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
        dl.push_back(gsSPLoadGeometryMode(G_SHADING_SMOOTH));
        dl.push_back(gsDPSetOtherMode(G_AD_NOTPATTERN | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT |
                                          (sBilerp ? G_TF_BILERP : G_TF_POINT) | G_TT_NONE | G_TL_TILE |
                                          G_TD_CLAMP | G_TP_PERSP | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                                      G_AC_NONE | G_ZS_PIXEL | G_RM_XLU_SURF | G_RM_XLU_SURF2));
        // The disc under the map, a pixel wider on screen: the rim, and dark wherever the circle is off the image.
        {
            dl.push_back(gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF));
            dl.push_back(gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE));
            dl.push_back(gsDPSetPrimColor(0, 0, kBg[0], kBg[1], kBg[2], alpha));
            const float k = (sFrame.rimPx + 1.0f) / sFrame.rimPx;
            std::vector<P> disc(kSides);
            for (int32_t i = 0; i < kSides; i++) {
                disc[i] = { sFrame.lpx + (sCircle[i].x - sFrame.lpx) * k, sFrame.lpy + (sCircle[i].y - sFrame.lpy) * k };
            }
            PushFan(dl, disc, 0.0f, 0.0f);
        }
        // The map, block by block, under the snapped matrix. Its clip edge can sit up to a pixel off the disc's; both
        // are the background colour there, so it never shows.
        dl.push_back(gsDPPipeSync());
        dl.push_back(gsSPMatrix(mapMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
        dl.push_back(gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON));
        dl.push_back(gsDPSetCombineMode(G_CC_MODULATERGBA_PRIM, G_CC_MODULATERGBA_PRIM));
        dl.push_back(gsDPSetPrimColor(0, 0, 255, 255, 255, alpha));
        int32_t blocks = 0;
        const size_t at = dl.size();
        dl.resize(at + 32);
        Gfx* p = &dl[at];
        RsWorldMap_ForEachBlockEx(&p, play->sceneNum, sFrame.lpx - radiusPx, sFrame.lpy - radiusPx, 2 * radiusPx,
                                  2 * radiusPx, OnBlock, &blocks, lines ? RS_WORLD_MAP_EDGELESS : 0u);
        dl.resize((size_t)(p - dl.data()));
        sStats.blocks = blocks;
        dl.push_back(gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF));
        uint8_t wall[3];
        if (lines && RsWorldMap_WallColour(play->sceneNum, wall)) {
            // Crisp, a line's edge blends over one screen pixel; soft, over its whole width, as the picture's own
            // walls read through the bilinear filter. Both are the stated width at half strength.
            const bool soft = RsMinimap_WallSoft();
            sLines.odd = std::lround(wallPx) % 2 != 0;
            sLines.wall = wallPx * 0.5f / screenPx;
            sLines.diag = diagPx * 0.5f / screenPx;
            sLines.wallRamp = soft ? sLines.wall : 0.5f / screenPx;
            sLines.diagRamp = soft ? sLines.diag : 0.5f / screenPx;
            sLines.diagAlpha = RsMinimap_DiagStrength() / 100.0f;
            const float in = radiusPx * std::cos(kPi / kSides);
            sLines.insideSq = in * in;
            dl.push_back(gsDPPipeSync());
            dl.push_back(gsSPMatrix(lineMtx, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW));
            dl.push_back(gsSPLoadGeometryMode(G_SHADE | G_SHADING_SMOOTH));
            dl.push_back(gsDPSetCombineLERP(0, 0, 0, PRIMITIVE, SHADE, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, SHADE, 0,
                                            PRIMITIVE, 0));
            dl.push_back(gsDPSetPrimColor(0, 0, wall[0], wall[1], wall[2], alpha));
            const float m = 4.0f; // past the circle, so a cut end's flat side never shows inside it
            RsWorldMap_ForEachEdge(play->sceneNum, sFrame.lpx - radiusPx - m, sFrame.lpy - radiusPx - m,
                                   2 * (radiusPx + m), 2 * (radiusPx + m), OnEdge, nullptr);
        }
    }

    // The arrows, behind vanilla's gate (minimapAlpha >= 0xAA). The vehicles' (and #307's icons) are printed on the
    // map under Link's; Link's is vanilla's own arrow at the centre; the red entrance arrow, printed on the map, goes
    // on top as vanilla's does.
    const bool arrows = sFrame.visible && alpha >= 0xAA;
    sFrame.drawing = true;
    if (arrows) {
        GameInteractor_ExecuteOnMinimapDrawCompassIconsUnderPlayer();
        Gfx setup[2];
        Gfx_SetupDL(setup, SETUPDL_42);
        dl.push_back(gsDPPipeSync());
        dl.push_back(setup[0]);
        dl.push_back(gsDPSetCombineLERP(PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                                        PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0));
        dl.push_back(gsDPSetEnvColor(0, 0, 0, 255));
        dl.push_back(gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE));
    }
    // Link's arrow, at the centre: recorded every frame, emitted only when shown.
    const Color_RGB8 linkColor = RsMinimap_LinkColor();
    sLinkArrowUnwrapped =
        Unwrap(sLinkArrowUnwrapped, ArrowAngle(player->actor.world.pos.x, player->actor.world.pos.z,
                                               player->actor.shape.rot.y));
    PushArrow(sFrame.cx, sFrame.cy, sLinkArrowUnwrapped, linkColor, arrows);
    if (arrows) {
        // The red entrance arrow: where Link came into the scene, facing the way he faced (vanilla's
        // sPlayerInitial*, its direction kept in vanilla's 1/64-turn steps).
        f32 ex = 0, ez = 0;
        s16 eyaw = 0;
        RsMinimap_EntrancePose(&ex, &ez, &eyaw);
        float px = 0, py = 0, ux = 0, uy = 0;
        MapPose(ex, ez, eyaw, &px, &py, &ux, &uy);
        sStats.entranceShown = DrawMapArrow(px, py, ux, uy, RsMinimap_EntranceColor());
        GameInteractor_ExecuteOnMinimapDrawCompassIcons();
    } else {
        sStats.entranceShown = false;
    }
    sFrame.drawing = false;

    FrameInterpolation_RecordCloseChild();

    sStats.handled = true;
    sStats.drawn = sFrame.visible;
    sStats.rotate = rotate;
    sStats.radiusTiles = radiusTiles;
    sStats.linkPx = sFrame.lpx;
    sStats.linkPy = sFrame.lpy;
    sStats.rotDeg = WrapPi(sFrame.rot) * (180.0f / kPi);
    sStats.centerX = sFrame.cx;
    sStats.centerY = sFrame.cy;
    sStats.alpha = alpha;
    sStats.lines = sLines.count;
    sStats.wallPx = wallPx;
    sStats.diagPx = diagPx;
    sStats.frame = play->state.frames;

    if (dl.empty()) {
        sStats.words = 0;
        return;
    }
    dl.push_back(gsDPPipeSync());
    dl.push_back(gsSPEndDisplayList());
    sStats.words = (int32_t)dl.size();
    OPEN_DISPS(gfxCtx);
    gSPDisplayList(OVERLAY_DISP++, dl.data());
    CLOSE_DISPS(gfxCtx);
}

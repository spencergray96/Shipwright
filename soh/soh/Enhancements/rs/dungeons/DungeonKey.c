// Our dungeons' small key, on the floor and on the HUD: see DungeonKey.h.
#include "DungeonKey.h"

#include <libultraship/bridge/consolevariablebridge.h>

#include "global.h"
#include "Dungeons.h"
#include "objects/gameplay_keep/gameplay_keep.h"
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/OTRGlobals.h"
#include "soh/cvar_prefixes.h"
#include "textures/parameter_static/parameter_static.h"

// z_parameter.c
extern const char* digitTextures[];
Gfx* Gfx_TextureIA8(Gfx* displayListHead, void* texture, s16 textureWidth, s16 textureHeight, s16 rectLeft, s16 rectTop,
                    s16 rectWidth, s16 rectHeight, u16 dsdx, u16 dtdy);
Gfx* Gfx_TextureI8(Gfx* displayListHead, void* texture, s16 textureWidth, s16 textureHeight, s16 rectLeft, s16 rectTop,
                   s16 rectWidth, s16 rectHeight, u16 dsdx, u16 dtdy);

#define KEY_SCALE 0.03f
#define KEY_TEXT 0x60 // "You got a Small Key!"

// --- on the floor -----------------------------------------------------------------------------------------------------

void RsDungeonKey_Init(Actor* thisx, PlayState* play) {
    if (Flags_GetCollectible(play, thisx->params)) {
        Actor_Kill(thisx);
        return;
    }
    Actor_SetScale(thisx, KEY_SCALE);
    ActorShape_Init(&thisx->shape, 350.0f, ActorShadow_DrawCircle, 6.0f);
}

void RsDungeonKey_Destroy(Actor* thisx, PlayState* play) {
}

static void RsDungeonKey_DrawHeld(PlayState* play, GetItemEntry* entry) {
    GetItem_Draw(play, GID_KEY_SMALL);
}

// What Link holds up. ITEM_NONE, so his code gives him nothing: the key is counted below, when he has it. The rest is
// RsQuestItem.c's entry, whose comments say why each field is what it is.
static GetItemEntry RsDungeonKey_Entry(void) {
    GetItemEntry entry = GET_ITEM_NONE;

    entry.itemId = ITEM_NONE;
    entry.gi = 1;
    entry.textId = KEY_TEXT;
    entry.objectId = OBJECT_GAMEPLAY_KEEP;
    entry.modIndex = MOD_NONE;
    entry.tableId = MOD_NONE;
    entry.getItemId = GI_TEXT_0;
    entry.collectable = true;
    entry.getItemFrom = ITEM_FROM_FREESTANDING;
    entry.getItemCategory = ITEM_CATEGORY_LESSER;
    entry.drawItemId = ITEM_NONE;
    entry.drawModIndex = MOD_NONE;
    entry.drawFunc = RsDungeonKey_DrawHeld;
    return entry;
}

void RsDungeonKey_Update(Actor* thisx, PlayState* play) {
    if (Actor_HasParent(thisx, play)) { // Link took the offer
        RsDungeon_AddKey();
        Flags_SetCollectible(play, thisx->params);
        Actor_Kill(thisx);
    } else if (play->gameOverCtx.state == GAMEOVER_INACTIVE) {
        GiveItemEntryFromActor(thisx, play, RsDungeonKey_Entry(), 30.0f, 10.0f);
    }
}

void RsDungeonKey_Draw(Actor* thisx, PlayState* play) {
    OPEN_DISPS(play->state.gfxCtx);

    POLY_OPA_DISP = Play_SetFog(play, POLY_OPA_DISP);
    POLY_OPA_DISP = Gfx_SetupDL_66(POLY_OPA_DISP);
    gSPSegment(POLY_OPA_DISP++, 0x08, (uintptr_t)gDropKeySmallTex);
    gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(play->state.gfxCtx), G_MTX_MODELVIEW | G_MTX_LOAD);
    gSPDisplayList(POLY_OPA_DISP++, (Gfx*)gItemDropDL);

    CLOSE_DISPS(play->state.gfxCtx);
}

// --- on the HUD -------------------------------------------------------------------------------------------------------

// The player's own HUD settings for the key counter (Cosmetics Editor).
static s32 RsDungeonKey_CounterX(void) {
    const s32 type = CVarGetInteger(CVAR_COSMETIC("HUD.SmallKey.PosType"), 0);
    const s32 margins = CVarGetInteger(CVAR_COSMETIC("HUD.SmallKey.UseMargins"), 0);
    const s32 x = CVarGetInteger(CVAR_COSMETIC("HUD.SmallKey.PosX"), 0);
    const s32 left = margins ? CVarGetInteger(CVAR_COSMETIC("HUD.Margin.L"), 0) : 0;

    switch (type) {
        case ANCHOR_LEFT:
            return (s32)OTRGetDimensionFromLeftEdge((f32)(x + left));
        case ANCHOR_RIGHT:
            return (s32)OTRGetDimensionFromRightEdge((f32)(x + (margins ? CVarGetInteger(CVAR_COSMETIC("HUD.Margin.R"), 0) : 0)));
        case ANCHOR_NONE:
            return x;
        case HIDDEN:
            return -9999;
        default:
            return OTRGetRectDimensionFromLeftEdge((f32)(26 + left));
    }
}

static s32 RsDungeonKey_CounterY(void) {
    const s32 margin = CVarGetInteger(CVAR_COSMETIC("HUD.SmallKey.UseMargins"), 0)
                           ? CVarGetInteger(CVAR_COSMETIC("HUD.Margin.B"), 0)
                           : 0;

    return margin + (CVarGetInteger(CVAR_COSMETIC("HUD.SmallKey.PosType"), 0) == ORIGINAL_LOCATION
                         ? 190
                         : CVarGetInteger(CVAR_COSMETIC("HUD.SmallKey.PosY"), 0));
}

void RsDungeonKey_DrawCounter(PlayState* play) {
    const s32 keys = RsDungeon_Keys();
    const u8 alpha = (u8)play->interfaceCtx.magicAlpha;
    const s16 y = (s16)RsDungeonKey_CounterY();
    s16 x = (s16)RsDungeonKey_CounterX();
    Color_RGB8 color = { 200, 230, 255 };

    if (keys < 0) {
        return;
    }
    if (CVarGetInteger(CVAR_COSMETIC("HUD.KeyCount.Changed"), 0)) {
        color = CVarGetColor24(CVAR_COSMETIC("HUD.KeyCount.Value"), color);
    }
    OPEN_DISPS(play->state.gfxCtx);

    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, color.r, color.g, color.b, alpha);
    gDPSetEnvColor(OVERLAY_DISP++, 0, 0, 20, 255);
    OVERLAY_DISP = Gfx_TextureIA8(OVERLAY_DISP, (void*)gSmallKeyCounterIconTex, 16, 16, x, y, 16, 16, 1 << 10, 1 << 10);

    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, alpha);
    gDPSetCombineLERP(OVERLAY_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    x += 16;
    if (keys >= 10) {
        OVERLAY_DISP = Gfx_TextureI8(OVERLAY_DISP, (void*)digitTextures[keys / 10 % 10], 8, 16, x, y, 8, 16, 1 << 10, 1 << 10);
        x += 8;
    }
    OVERLAY_DISP = Gfx_TextureI8(OVERLAY_DISP, (void*)digitTextures[keys % 10], 8, 16, x, y, 8, 16, 1 << 10, 1 << 10);

    CLOSE_DISPS(play->state.gfxCtx);
}

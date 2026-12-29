/*
 * RsCropField.c - a field of wheat Link can cut (sturdy-bassoon#320). RsCropField.h has the design.
 *
 * Same /W3 /WX rules as the other rs/ actors: explicit casts, no `s32 pad`, no ICHAIN.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "RsCropField.h"
#include "RsActorParams.h"
#include "RsActors.h"
#include "global.h"
#include "overlays/actors/ovl_En_Boom/z_en_boom.h"
#include "overlays/effects/ovl_Effect_Ss_Kakera/z_eff_ss_kakera.h"

void RsCropField_Init(Actor* thisx, PlayState* play);
void RsCropField_Destroy(Actor* thisx, PlayState* play);
void RsCropField_Update(Actor* thisx, PlayState* play);
void RsCropField_Draw(Actor* thisx, PlayState* play);

s32 gRsCropStub = RS_CROP_STUB_SWAY;
s32 gRsCropDropPercent = 30; // a swing cuts several tiles, a bush is one: at 100 every swing is a shower
s32 gRsCropHitHeight = 44;   // a bush's; the wheat stands 37
s32 gRsCropBlocks = 1;

// What cuts a bush (En_Kusa's bumper): swords, their spins and jumps, the hammer, blasts.
#define CROP_CUT_FLAGS 0x4FC00758
#define CROP_TILE_RADIUS 16     // of a 40-unit tile
#define CROP_CLIPPINGS_TILE 5   // a tile's flying straws
#define CROP_CLIPPINGS_CUT 30   // and a whole cut's: the soft-sprite pool is 160 for everything

static Vec3f sHiliteOrigin = { 0.0f, 0.0f, 0.0f };

// One flying straw: a thin quad seen from both sides, lit as the wheat is, in the lightest of its four colours. The
// second cycle keeps the fog Gfx_SetupDL_25Opa set up.
static Vtx sStrawVtx[] = {
    VTX(-20, -160, 0, 0, 0, 0, 90, 90, 255),
    VTX(20, -160, 0, 0, 0, 0, 90, 90, 255),
    VTX(20, 160, 0, 0, 0, 0, 90, 90, 255),
    VTX(-20, 160, 0, 0, 0, 0, 90, 90, 255),
};
static Gfx sStrawDL[] = {
    gsDPPipeSync(),
    gsSPTexture(0, 0, 0, G_TX_RENDERTILE, G_OFF),
    gsDPSetCombineLERP(PRIMITIVE, 0, SHADE, 0, 0, 0, 0, 1, 0, 0, 0, COMBINED, 0, 0, 0, COMBINED),
    gsSPClearGeometryMode(G_CULL_BACK | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR),
    gsSPSetGeometryMode(G_LIGHTING),
    gsDPSetPrimColor(0, 0, 183, 182, 86, 255),
    gsSPVertex(sStrawVtx, 4, 0),
    gsSP2Triangles(0, 1, 2, 0, 0, 2, 3, 0),
    gsSPEndDisplayList(),
};

static void RsCropField_Marker(RsCropField* this, const char* event) {
    char line[200];
    snprintf(line, sizeof(line), "rs_cropfield event=%s field=%d state=%s tiles=%d blocks=%d x=%d y=%d z=%d", event,
             (int)RS_CROPFIELD_PARAMS_GET_FIELD(this->actor.params), ArchiveProps_AnimMissName(this->miss),
             this->field != NULL ? (int)this->field->tileCount : 0,
             this->field != NULL ? (int)this->field->blockCount : 0, (int)lroundf(this->actor.world.pos.x),
             (int)lroundf(this->actor.world.pos.y), (int)lroundf(this->actor.world.pos.z));
    RsAgent_Marker(line);
}

const ArchivePropsCropField* RsCropField_Get(RsCropField* this, PlayState* play) {
    s32 miss = ARCHIVE_PROPS_ANIM_OK;

    // Again after a release, and while its room had not declared its lists yet, as Rs_AnimProp does.
    if (this->generation == ArchiveProps_Generation() &&
        (this->field != NULL || this->miss != ARCHIVE_PROPS_ANIM_NO_LIST)) {
        return this->field;
    }
    this->generation = ArchiveProps_Generation();
    this->field = ArchiveProps_CropField(play, this->actor.room, this->actor.home.rot.x,
                                         RS_CROPFIELD_PARAMS_GET_FIELD(this->actor.params), this->actor.home.rot.z,
                                         RS_CROPFIELD_TILES_MAX, &miss);
    this->miss = (s16)miss;
    if (this->field != NULL) {
        // The cull volume holds the whole field, and Link anywhere he can reach it from with the camera behind him.
        this->actor.uncullZoneForward = (f32)RS_CROPFIELD_DRAW_DISTANCE + this->field->radius;
        this->actor.uncullZoneScale = this->field->radius + 600.0f;
        this->actor.uncullZoneDownward = this->field->radius + 600.0f;
    }
    return this->field;
}

void RsCropField_Init(Actor* thisx, PlayState* play) {
    RsCropField* this = (RsCropField*)thisx;

    this->field = NULL;
    this->generation = 0;
    this->miss = ARCHIVE_PROPS_ANIM_NO_LIST;
    this->cutCount = 0;
    this->lists = 0;
    this->sweepCount = 0;
    this->roundCount = 0;
    memset(this->cut, 0, sizeof(this->cut));
    // The lists are in world space, and the row's rot is data.
    thisx->shape.rot.x = 0;
    thisx->shape.rot.z = 0;
    RsCropField_Get(this, play);
    RsCropField_Marker(this, "spawn");
}

void RsCropField_Destroy(Actor* thisx, PlayState* play) {
}

// The boomerang turns for home with the first item it touches, which would be the one it has just cut loose, a tile or
// two into the field. So an item that comes loose while it is out does not meet it (meeting it is all an item's
// collider is for) until Link has it back, and his next throw can fetch it. One flag for every field: whichever updates
// first puts them all right, by the empty damage flags only this file gives an item, so no item is remembered by
// pointer.
static s32 sItemsHeldBack = false;
#define CROP_ITEM_BUMPER 0x00000010 // En_Item00's own: the boomerang

// `event=fetch` when the boomerang takes hold of an item and `event=home` when Link has it back, for a test to read,
// whichever field updates first. It holds one: touching a second on the way home, it lets go of the first where that is
// (vanilla), so the last `fetch` is what came home. The pointer is only compared.
static void RsCropField_WatchFetch(PlayState* play) {
    static const Actor* sHeld = NULL;
    static s32 sHeldItem = -1;
    const Actor* held = NULL;
    char line[96];
    Actor* a;

    if (GET_PLAYER(play)->stateFlags1 & PLAYER_STATE1_BOOMERANG_THROWN) {
        for (a = play->actorCtx.actorLists[ACTORCAT_MISC].head; a != NULL; a = a->next) {
            if (a->id == ACTOR_EN_BOOM && ((EnBoom*)a)->grabbed != NULL) {
                held = ((EnBoom*)a)->grabbed;
            }
        }
        if (held != NULL && held != sHeld && held->id == ACTOR_EN_ITEM00) {
            sHeldItem = held->params & 0xFF;
            snprintf(line, sizeof(line), "rs_cropfield event=fetch item=%d x=%d z=%d", (int)sHeldItem,
                     (int)lroundf(held->world.pos.x), (int)lroundf(held->world.pos.z));
            RsAgent_Marker(line);
        }
    } else if (sHeldItem >= 0) {
        snprintf(line, sizeof(line), "rs_cropfield event=home item=%d", (int)sHeldItem);
        RsAgent_Marker(line);
        sHeldItem = -1;
    }
    sHeld = held;
}

static void RsCropField_FreeItems(PlayState* play) {
    Actor* a;

    if (!sItemsHeldBack || (GET_PLAYER(play)->stateFlags1 & PLAYER_STATE1_BOOMERANG_THROWN)) {
        return;
    }
    for (a = play->actorCtx.actorLists[ACTORCAT_MISC].head; a != NULL; a = a->next) {
        if (a->id == ACTOR_EN_ITEM00 && ((EnItem00*)a)->collider.info.bumper.dmgFlags == 0) {
            ((EnItem00*)a)->collider.info.bumper.dmgFlags = CROP_ITEM_BUMPER;
        }
    }
    sItemsHeldBack = false;
}

static void RsCropField_Clippings(PlayState* play, const Vec3f* tile, f32 height, s32 count) {
    s32 i;

    for (i = 0; i < count; i++) {
        Vec3f pos;
        Vec3f velocity;

        pos.x = tile->x + Rand_CenteredFloat(28.0f);
        pos.y = tile->y + height * (0.3f + Rand_ZeroFloat(0.6f));
        pos.z = tile->z + Rand_CenteredFloat(28.0f);
        velocity.x = Rand_CenteredFloat(7.0f);
        velocity.y = 2.0f + Rand_ZeroFloat(7.0f);
        velocity.z = Rand_CenteredFloat(7.0f);
        // En_Kusa's own numbers, less its size: gravity -100, and gone in 40 ticks.
        EffectSsKakera_Spawn(play, &pos, &velocity, &pos, -100, 64, 40, 3, 0, (s16)(5 + Rand_ZeroFloat(4.0f)), 0, 0,
                             40, KAKERA_COLOR_NONE, OBJECT_GAMEPLAY_KEEP, sStrawDL);
    }
}

void RsCropField_Cut(RsCropField* this, PlayState* play, const s16* tiles, s32 count, const char* by) {
    const ArchivePropsCropField* field = RsCropField_Get(this, play);
    char ids[96] = "";
    char drops[64] = "";
    s32 idsAt = 0;
    s32 dropsAt = 0;
    s32 cut = 0;
    s32 rolled = 0;
    s32 dropped = 0;
    s32 i;

    if (field == NULL) {
        return;
    }
    for (i = 0; i < count; i++) {
        const s32 t = tiles[i];
        Vec3f pos;

        if (t < 0 || t >= field->tileCount || this->cut[t]) {
            continue;
        }
        this->cut[t] = 1;
        this->cutCount++;
        pos = field->tiles[t].pos;
        if (cut * CROP_CLIPPINGS_TILE < CROP_CLIPPINGS_CUT) {
            RsCropField_Clippings(play, &pos, field->height, CROP_CLIPPINGS_TILE);
        }
        if (cut == 0) {
            // One sound a cut, however many tiles: it would play over itself, and there are 16 sound sources.
            SoundSource_PlaySfxAtFixedWorldPos(play, &pos, 20, NA_SE_EV_PLANT_BROKEN);
        }
        cut++;
        if (idsAt < (s32)sizeof(ids) - 8) {
            idsAt += snprintf(ids + idsAt, sizeof(ids) - (size_t)idsAt, "%s%d", idsAt ? "," : "", (int)t);
        }
        if (Rand_ZeroFloat(100.0f) < (f32)gRsCropDropPercent) {
            // Table 0, a field bush's. It returns nothing, so its items are what now heads their actor list (a fairy,
            // which it can also make, is in another and goes uncounted).
            Actor* head = play->actorCtx.actorLists[ACTORCAT_MISC].head;
            Actor* a;

            rolled++;
            Item_DropCollectibleRandom(play, NULL, &pos, 0);
            for (a = play->actorCtx.actorLists[ACTORCAT_MISC].head; a != NULL && a != head; a = a->next) {
                dropped++;
                if (a->id == ACTOR_EN_ITEM00 && (GET_PLAYER(play)->stateFlags1 & PLAYER_STATE1_BOOMERANG_THROWN)) {
                    ((EnItem00*)a)->collider.info.bumper.dmgFlags = 0; // until it is caught: RsCropField_FreeItems
                    sItemsHeldBack = true;
                }
                if (a->id == ACTOR_EN_ITEM00 && dropsAt < (s32)sizeof(drops) - 8) {
                    dropsAt += snprintf(drops + dropsAt, sizeof(drops) - (size_t)dropsAt, "%s%d", dropsAt ? "," : "",
                                        (int)(a->params & 0xFF));
                }
            }
        }
    }
    if (cut > 0) {
        char line[320];
        snprintf(line, sizeof(line), "rs_cropfield event=cut field=%d by=%s count=%d tiles=%s left=%d rolls=%d drops=%d items=%s",
                 (int)RS_CROPFIELD_PARAMS_GET_FIELD(this->actor.params), by, (int)cut, ids,
                 (int)(field->tileCount - this->cutCount), (int)rolled, (int)dropped, dropsAt ? drops : "-");
        RsAgent_Marker(line);
    }
}

// The sweep the flying boomerang's last draw made, beside the attacks this field's draw took. ACTORCAT_MISC updates after
// ACTORCAT_PROP, so it has not moved since. 1 when there is one.
static s32 RsCropField_TakeBoomerang(RsCropField* this, PlayState* play) {
    Actor* a;

    if (!(GET_PLAYER(play)->stateFlags1 & PLAYER_STATE1_BOOMERANG_THROWN) ||
        this->sweepCount >= RS_CROPFIELD_ATTACKS_MAX) {
        return false;
    }
    for (a = play->actorCtx.actorLists[ACTORCAT_MISC].head; a != NULL; a = a->next) {
        const EnBoom* boom = (EnBoom*)a;

        // Its first draw only notes where it is (func_80090480): the quad is a sweep once it starts from there.
        if (a->id == ACTOR_EN_BOOM && a->update != NULL && boom->boomerangInfo.active &&
            memcmp(&boom->collider.dim.quad[0], &boom->boomerangInfo.base, sizeof(Vec3f)) == 0) {
            memcpy(this->sweeps[this->sweepCount++], boom->collider.dim.quad, sizeof(boom->collider.dim.quad));
            return true;
        }
    }
    return false;
}

static s32 RsCropField_IsHit(const RsCropField* this, const Vec3f* tile, TriNorm* tris, s32 triCount) {
    const f32 height = (f32)gRsCropHitHeight;
    Cylinder16 cyl;
    Vec3f at;
    s32 i;

    for (i = 0; i < this->roundCount; i++) {
        const RsCropRound* round = &this->rounds[i];
        const f32 dx = tile->x - round->pos.x;
        const f32 dz = tile->z - round->pos.z;
        const f32 reach = round->radius + CROP_TILE_RADIUS;

        if (dx * dx + dz * dz < reach * reach && round->pos.y < tile->y + height &&
            round->pos.y + round->height > tile->y) {
            return true;
        }
    }
    cyl.radius = CROP_TILE_RADIUS;
    cyl.height = (s16)height;
    cyl.yShift = 0;
    cyl.pos.x = (s16)tile->x;
    cyl.pos.y = (s16)tile->y;
    cyl.pos.z = (s16)tile->z;
    for (i = 0; i < triCount; i++) {
        if (Math3D_CylTriVsIntersect(&cyl, &tris[i], &at)) {
            return true;
        }
    }
    return false;
}

void RsCropField_Update(Actor* thisx, PlayState* play) {
    RsCropField* this = (RsCropField*)thisx;
    const ArchivePropsCropField* field;
    TriNorm tris[RS_CROPFIELD_ATTACKS_MAX * 2];
    s16 hit[RS_CROPFIELD_TILES_MAX];
    s32 hits = 0;
    s32 i;
    const char* by = this->sweepCount == 0 ? "round" : this->roundCount == 0 ? "blade" : "both";

    RsCropField_FreeItems(play);
    RsCropField_WatchFetch(play);
    if (RsCropField_TakeBoomerang(this, play) && this->sweepCount == 1 && this->roundCount == 0) {
        by = "boomerang";
    }
    if (this->sweepCount == 0 && this->roundCount == 0) {
        return;
    }
    field = RsCropField_Get(this, play);
    if (field != NULL && this->cutCount < field->tileCount) {
        for (i = 0; i < this->sweepCount; i++) {
            // CollisionCheck_AC_QuadVsCyl's two triangles.
            Vec3f* quad = this->sweeps[i];

            Math3D_TriNorm(&tris[i * 2], &quad[2], &quad[3], &quad[1]);
            Math3D_TriNorm(&tris[i * 2 + 1], &quad[2], &quad[1], &quad[0]);
        }
        for (i = 0; i < field->tileCount; i++) {
            if (!this->cut[i] && RsCropField_IsHit(this, &field->tiles[i].pos, tris, this->sweepCount * 2)) {
                hit[hits++] = (s16)i;
            }
        }
        if (hits > 0) {
            RsCropField_Cut(this, play, hit, hits, by);
        }
    }
    this->sweepCount = 0;
    this->roundCount = 0;
}

// The attacks that cut a bush, as this tick's list has them now: every update has run, and Link has just been drawn
// (ACTORCAT_PLAYER comes before ACTORCAT_PROP). The list is emptied before the next update.
static void RsCropField_TakeAttacks(RsCropField* this, PlayState* play) {
    s32 i;

    this->sweepCount = 0;
    this->roundCount = 0;
    for (i = 0; i < play->colChkCtx.colATCount; i++) {
        Collider* at = play->colChkCtx.colAT[i];
        RsCropRound* round = &this->rounds[this->roundCount];

        if (at == NULL || !(at->atFlags & AT_TYPE_PLAYER)) {
            continue;
        }
        if (at->shape == COLSHAPE_QUAD && this->sweepCount < RS_CROPFIELD_ATTACKS_MAX) {
            const ColliderQuad* quad = (ColliderQuad*)at;
            if (quad->info.toucher.dmgFlags & CROP_CUT_FLAGS) {
                memcpy(this->sweeps[this->sweepCount++], quad->dim.quad, sizeof(quad->dim.quad));
            }
        } else if (at->shape == COLSHAPE_CYLINDER && this->roundCount < RS_CROPFIELD_ATTACKS_MAX) {
            const ColliderCylinder* cyl = (ColliderCylinder*)at;
            if ((cyl->info.toucher.dmgFlags & CROP_CUT_FLAGS) && cyl->dim.radius > 0) {
                Math_Vec3s_ToVec3f(&round->pos, (Vec3s*)&cyl->dim.pos);
                round->pos.y += cyl->dim.yShift;
                round->radius = cyl->dim.radius;
                round->height = cyl->dim.height;
                this->roundCount++;
            }
        } else if (at->shape == COLSHAPE_JNTSPH && this->roundCount < RS_CROPFIELD_ATTACKS_MAX) {
            const ColliderJntSph* sph = (ColliderJntSph*)at; // a bomb's or a bombchu's one sphere
            if (sph->count > 0 && (sph->elements[0].info.toucher.dmgFlags & CROP_CUT_FLAGS) &&
                sph->elements[0].dim.worldSphere.radius > 0) {
                Math_Vec3s_ToVec3f(&round->pos, &sph->elements[0].dim.worldSphere.center);
                round->radius = sph->elements[0].dim.worldSphere.radius;
                round->pos.y -= round->radius;
                round->height = 2.0f * round->radius;
                this->roundCount++;
            }
        }
    }
}

static Gfx* RsCropField_Pick(const ArchivePropsCropLists* lists, s32 cut) {
    if (!cut) {
        return lists->standing;
    }
    return gRsCropStub == RS_CROP_STUB_SWAY ? lists->stub : gRsCropStub == RS_CROP_STUB_STILL ? lists->still : NULL;
}

void RsCropField_Draw(Actor* thisx, PlayState* play) {
    RsCropField* this = (RsCropField*)thisx;
    const ArchivePropsCropField* field = RsCropField_Get(this, play);
    s32 b;
    s32 i;

    this->lists = 0;
    if (field == NULL) {
        return;
    }
    RsCropField_TakeAttacks(this, play);

    OPEN_DISPS(play->state.gfxCtx);

    // The room's state before its archive lists (z_room.c, func_80095AB4), as Rs_AnimProp sets it.
    func_800342EC(&sHiliteOrigin, play);
    func_80093C80(play);
    gSPMatrix(POLY_OPA_DISP++, &gMtxClear, G_MTX_MODELVIEW | G_MTX_LOAD);
    for (b = 0; b < field->blockCount; b++) {
        const ArchivePropsCropBlock* block = &field->blocks[b];
        s32 cut = 0;
        Gfx* list;

        for (i = block->first; i < block->first + block->count; i++) {
            cut += this->cut[i];
        }
        if (gRsCropBlocks && (cut == 0 || cut == block->count)) {
            list = RsCropField_Pick(&block->lists, cut);
            if (list != NULL) {
                gSPDisplayList(POLY_OPA_DISP++, list);
                this->lists++;
            }
            continue;
        }
        for (i = block->first; i < block->first + block->count; i++) {
            list = RsCropField_Pick(&field->tiles[i].lists, this->cut[i]);
            if (list != NULL) {
                gSPDisplayList(POLY_OPA_DISP++, list);
                this->lists++;
            }
        }
    }

    CLOSE_DISPS(play->state.gfxCtx);
}

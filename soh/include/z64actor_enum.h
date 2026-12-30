#pragma once

#ifndef Z64ACTOR_ENUM_H
#define Z64ACTOR_ENUM_H

#define DEFINE_ACTOR_INTERNAL(_0, enum, _2) enum,
#define DEFINE_ACTOR_UNSET(enum) enum,
#define DEFINE_ACTOR(_0, enum, _2) DEFINE_ACTOR_INTERNAL(_0, enum, _2)

enum ActorID {
#include "tables/actor_table.h"
    /* 0x01D7 */ ACTOR_ID_MAX // originally "ACTOR_DLF_MAX"
};

// Actors added by Ship. They start past ACTOR_ID_MAX so it keeps working as the vanilla bound and as
// the "no actor" sentinel (see location_list.cpp). ActorDB hands out ids from ACTOR_ID_EXTRA_MAX up
// to anything registering dynamically at runtime.
//
// SOH [Fork] The index comments in this enum were 0x45 low (ACTOR_ID_MAX read 0x0192; the table's
// last row is 0x01D6), found when `spawn 405` - the old ACTOR_RS_QUEST_ITEM comment - put down an
// En_Shopnuts (sturdy-bassoon#90 P5 run). Corrected against tables/actor_table.h. Prefer spawning
// the mod's actors by ActorDB name (`spawn Rs_QuestItem <params>`), which no comment can get wrong.
enum ActorIDExtra {
    /* 0x01D8 */ ACTOR_EN_PARTNER = ACTOR_ID_MAX + 1,
    // #region SOH [Fork] The mod's own actors (sturdy-bassoon#58 P3). They need a COMPILE-TIME id
    // because a compiled-in scene names them in a `static ActorEntry[]` row, which rules out
    // ActorDB's dynamic ids. This enum is SoH's own actor band, not the 428-overlay tree in
    // soh/src/overlays/actors - keeping ours out of that tree is what keeps rebases onto develop
    // sane (D6), and adding a name here does not put them in it.
    /* 0x01D9 */ ACTOR_RS_NPC,        // Enhancements/rs/actors/RsNpc.c - a quest-giver; params = NpcId
    /* 0x01DA */ ACTOR_RS_QUEST_ITEM, // Enhancements/rs/actors/RsQuestItem.c - params = (quest, step)
    /* 0x01DB */ ACTOR_RS_STAIRS,     // Enhancements/rs/actors/RsStairs.c - params = (staircase, row)
    /* 0x01DC */ ACTOR_RS_INTERACTION, // Enhancements/rs/actors/RsInteraction.c - params = interaction id
    /* 0x01DD */ ACTOR_RS_FIRE,        // Enhancements/rs/actors/RsFire.c - params = (world flag, unlit, no light)
    /* 0x01DE */ ACTOR_RS_ANIMPROP,    // Enhancements/rs/actors/RsAnimProp.c - a flipbook prop; params = copy index
    /* 0x01DF */ ACTOR_RS_BOAT,        // Enhancements/rs/actors/RsBoat.c - a steerable boat (#256 prototype); params: RsBoatKindId
    /* 0x01E0 */ ACTOR_RS_BALLOON,     // Enhancements/rs/actors/RsBalloon.c - a balloon basket (#274 prototype); params unused
    /* 0x01E1 */ ACTOR_RS_ITEM_PICKUP, // Enhancements/rs/actors/RsItemPickup.c - an inventory item (#286); params = (item, key, float)
    /* 0x01E2 */ ACTOR_RS_TRIAL,       // Enhancements/rs/trials/RsTrial.cpp - a Barracuda Trial's manager (#289 crude cut); params unused
    /* 0x01E3 */ ACTOR_RS_DUNGEON_DOOR, // Enhancements/rs/dungeons/DungeonDoor.c - params = (locked, switch flag)
    /* 0x01E4 */ ACTOR_RS_DUNGEON_KEY,  // Enhancements/rs/dungeons/DungeonKey.c - params = collectible flag
    /* 0x01E5 */ ACTOR_RS_CROPFIELD,   // Enhancements/rs/actors/RsCropField.c - a field of wheat to cut (#320 prototype); params = field
    // #endregion
    ACTOR_ID_EXTRA_MAX
};

#undef DEFINE_ACTOR
#undef DEFINE_ACTOR_INTERNAL
#undef DEFINE_ACTOR_UNSET

#endif
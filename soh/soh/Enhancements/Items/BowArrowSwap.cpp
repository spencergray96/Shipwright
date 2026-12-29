#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "functions.h"

s8 Player_ItemToItemAction(s32 item);
s32 Player_GetItemOnButton(PlayState* play, s32 index);
void Player_UseItem(PlayState* play, Player* thisx, s32 item);
void Player_DetachHeldActor(PlayState* play, Player* thisx);

extern PlayState* gPlayState;
}

// Vanilla bug: changing arrow type in the pause menu while the bow is out makes Link put the bow away, and drops him out
// of first person if he was aiming (sturdy-bassoon#353). Each arrow type is an item action of its own, so the bow in his
// hands is no longer on any button and Player_ProcessItemButtons treats it as unequipped.
// Fix: when a button now holds the bow with another arrow, switch to that one instead. He keeps aiming, an arrow of the
// old type leaves the string, and a button held down nocks one of the new type.
//
// B is left out on both sides. It only holds a bow while the game lends him one (riding, the archery games), and that
// coming or going is not the player changing arrows.

static bool IsVanillaBow(s32 itemAction) {
    // The 0x0C-0x0E actions after these are bows that no vanilla item uses, not arrow types.
    return itemAction >= PLAYER_IA_BOW && itemAction <= PLAYER_IA_BOW_LIGHT;
}

// The C button or D-pad slot (1-7) that holds a bow: the one he drew his from if it still does, else the first. 0: none.
static s32 FindBowButton(PlayState* play, Player* player) {
    if (IsVanillaBow(Player_ItemToItemAction(Player_GetItemOnButton(play, player->heldItemButton)))) {
        return player->heldItemButton;
    }
    for (s32 i = 1; i < 8; i++) {
        if (IsVanillaBow(Player_ItemToItemAction(Player_GetItemOnButton(play, i)))) {
            return i;
        }
    }
    return 0;
}

// True when he keeps the bow out: switched to the arrow type on his buttons, or about to be.
static bool KeepBowOut(PlayState* play, Player* player) {
    if (!IsVanillaBow(player->heldItemAction) || player->heldItemButton <= 0) {
        return false;
    }

    s32 button = FindBowButton(play, player);
    if (button == 0) {
        return false;
    }
    s32 item = Player_GetItemOnButton(play, button);
    s32 itemAction = Player_ItemToItemAction(item);

    // Player_UseItem switches at once only when this already names the item; otherwise it plays the animation that puts
    // one item away and takes the next out, which would end the aim.
    s32 heldItemId = player->heldItemId;
    player->heldItemId = item;

    // A magic arrow cannot be nocked until the last one's magic has settled, and the one on the string settles only once
    // it is gone. Take it off and switch on a later tick, or a held button would get the error sound and no arrow. The
    // Lens of Truth keeps the magic busy for as long as it is on, so it is not waited for.
    if (itemAction != PLAYER_IA_BOW && gSaveContext.magicState != MAGIC_STATE_IDLE &&
        gSaveContext.magicState != MAGIC_STATE_CONSUME_LENS) {
        if (player->heldActor != NULL && player->heldActor->id == ACTOR_EN_ARROW) {
            Player_DetachHeldActor(play, player);
            player->unk_860 = -1; // as Player_InitBowOrSlingshotIA leaves it: nothing to loose, so no shot sound
        }
        return true;
    }

    Player_UseItem(play, player, item);
    if (player->heldItemAction == itemAction) {
        player->heldItemButton = button;
        return true;
    }
    // Refused (in water, say): the bow is put away as before.
    player->heldItemId = heldItemId;
    return false;
}

static void RegisterBowArrowSwap() {
    COND_VB_SHOULD(VB_PUTAWAY_BECAUSE_DISABLED_ITEM_BUTTONS, true, {
        Player* player = GET_PLAYER(gPlayState);
        if (KeepBowOut(gPlayState, player)) {
            *should = false;
            return;
        }

        // What he aims with is off every button, so it is about to be put away: a bow, a hookshot, any of them. Vanilla
        // aims on until his hands are empty, so after the pause menu, which closes the letterbox, the bars came back
        // for that moment. With the aim ended here, Player_Action_8084B1D8 leaves first person on this same tick.
        // Riding has an aim of its own and is left alone.
        if (*should && player->unk_6AD == 2 && (player->stateFlags1 & PLAYER_STATE1_FIRST_PERSON) &&
            !(player->stateFlags1 & PLAYER_STATE1_ON_HORSE)) {
            player->unk_6AD = 0;
        }
    });
}

static RegisterShipInitFunc initFunc(RegisterBowArrowSwap);

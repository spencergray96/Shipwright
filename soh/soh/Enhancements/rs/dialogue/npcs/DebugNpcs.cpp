// The debug-band NPC fixtures (sturdy-bassoon#58 P3 / #64), and the malformed table `npc badcheck`
// runs the registration gate over.
//
// New definitions rather than edits to anything P1 or P2 owns, on the P2 precedent: the earlier
// phases' acceptance regexes keep holding verbatim. The three characters split P3's claims so that
// no single one of them can pass by accident:
//
//   NPC_DEBUG_GIVER (192)  the quest-giver. Five rules covering every state of QUEST_DEBUG_GIVER,
//                          with rule 1 and rule 2 BOTH true at the all-collected state so that
//                          first-match-wins is a visible fact rather than a claim. Placed TWICE in
//                          the test level and once in terrain_f2p_step2: the multi-scene proof and
//                          the double-fire negative are the same character seen three times.
//   NPC_DEBUG_THREE (193)  one rule with THREE options, the third of which SETS A FLAG - so the
//                          non-binary response shape (D11, sturdy-bassoon#59) is proven by an
//                          option that does something, not only by one that renders.
//   NPC_DEBUG_TWIN  (194)  the same actor type and the same model as 192, and a different
//                          character (D21's other axis). Its one-shot is its own world flag, which
//                          nothing 192 does can touch.
//   NPC_DEBUG_FOUR  (195)  added for #59: a QUESTION plus FOUR options, in the five-row box. 193
//                          shows the shape is not binary; this one shows it is not capped at what
//                          vanilla's control codes offer, and that a body too long for the old
//                          24-character cap renders fine when the budget is measured in pixels.
//                          Its fourth option sets a flag, for 193's reason applied to the last row.
//   NPC_DEBUG_FLOOR (196)  added for #94: every string a conversation can show carries a
//                          `{floor:N}` token, and each of them reaches the screen by a different
//                          road - so one `npc dump 196` under each convention proves all four.
//   NPC_DEBUG_TREE  (197)  added for #96: an entry rule whose reply leads into a two-screen tree
//                          that loops back on itself, and an option that only exists once another
//                          has been taken. Navigation, loop-back and the dynamic reveal at once.
//   NPC_DEBUG_PAGE  (198)  added for #96 P3: authored paging - "More..." and "Back" are ordinary
//                          options with a `next`, and the fixture's job is to show that paging
//                          needs no engine feature and to make its two costs to an author visible.
//   NPC_DEBUG_QUEST_MENU (199)  added for the #96 follow-ups: an entry statement that continues,
//                          a node group, and the missing-steps clause on a node - "ask about the
//                          job, hear what is left, back to the menu".
//   NPC_DEBUG_SHOP  (200)  added for #281: the Majora's Mask verbs - a charge behind RupeesAtLeast
//                          and one that is always refused, wares sold with BUY_ITEM, an errand
//                          whose start and completion each queue a journal notice, and GIVE_ITEM
//                          re-opening on a node.
//   NPC_DEBUG_MEMORY (202) added for #281's choice memory: a menu node to come back to, a long child
//                          list and a level below it, so a return restores the pick and a second
//                          visit to a child starts fresh.
//   NPC_DEBUG_SCROLL (201) added for #290: a list longer than the box, which scrolls - ten options on
//                          the entry rule with one gated, and a node holding the cap of sixteen.
//   NPC_DEBUG_TRADER (206) added for #286's inventory: counted items given, bought, taken and sold, every
//                          row shown and a refusal said in words; a gift past the cap, filled to it; a key
//                          item handed over, whose ceremony plays after the conversation.
//   NPC_DEBUG_SPEAKER_A (203) added for #281's speaker per screen: a conversation 203 owns whose lines
//                          alternate between 203 and 204, whose replies come from whichever of them the
//                          pick names, one reply from 205 (registered, never placed), and a gift whose
//                          re-open lands on 204's line. 204 and 205 are its cast and say nothing alone.
//
// Prose here is NOT journal markup. Journal text carries `#tag:text#` (D23); dialogue text goes to
// CustomMessageManager (D17), where '#' is a colour span, '%' starts a control code and '^' is a
// box break - so the registration gate refuses all of them, and '&' means "line break" exactly as
// an author would expect.

#include "soh/Enhancements/rs/actors/RsBoat.h"
#include "soh/Enhancements/rs/boats/RsBoatDock.h"
#include "soh/Enhancements/rs/dialogue/NpcDialogue.h"
#include "soh/Enhancements/rs/dialogue/NpcDialogueDef.h"
#include "soh/Enhancements/rs/dialogue/NpcIds.h"
#include "soh/Enhancements/rs/items/RsItems.h"
#include "soh/Enhancements/rs/quest/QuestIds.h"
#include "soh/Enhancements/rs/quest/QuestPredicate.h"
#include "soh/Enhancements/rs/quest/QuestStore.h"
#include "soh/Enhancements/rs/quest/WorldFlagIds.h"
#include "soh/ShipInit.hpp"

namespace {

// --- NPC_DEBUG_GIVER (192) ----------------------------------------------------------------------

const QuestPredicate sGiverDoneWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_GIVER, QUEST_STATUS_COMPLETE),
};
const QuestPredicate sGiverReadyWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_GIVER, QUEST_STATUS_IN_PROGRESS),
    QP_ALL_STEPS_SET(QUEST_DEBUG_GIVER),
};
const QuestPredicate sGiverCollectingWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_GIVER, QUEST_STATUS_IN_PROGRESS),
};
// D8, the whole point of the phase: the OFFER is gated on the quest's own declarative
// prerequisites, asked for through the vocabulary rather than copied into this table. With the
// gate flag clear this rule is false and the last rule speaks instead - the quest is never
// offered, and there is no second place for its wording to leak from.
const QuestPredicate sGiverOfferWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_GIVER, QUEST_STATUS_NOT_STARTED),
    QP_QUEST_PREREQS_MET(QUEST_DEBUG_GIVER),
};

const RsDialogueOption sGiverHandOverOptions[] = {
    { "Hand them over", RS_DLG_ACTION_COMPLETE_QUEST, QUEST_DEBUG_GIVER, "Wonderful. Take these rupees.",
      RS_DLG_NO_NEXT },
    { "Not just yet", RS_DLG_ACTION_NONE, 0, "I will be right here.", RS_DLG_NO_NEXT },
};
const RsDialogueOption sGiverOfferOptions[] = {
    { "Yes", RS_DLG_ACTION_START_QUEST, QUEST_DEBUG_GIVER, "Splendid. A debug widget and a cog.", RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, "Another time, then.", RS_DLG_NO_NEXT },
};

const RsDialogueRule sGiverRules[] = {
    { sGiverDoneWhen, 1, "Thanks again for the ingredients.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { sGiverReadyWhen, 2, "You have everything I asked for!", sGiverHandOverOptions, 2, RS_DLG_NO_MISSING,
      RS_DLG_NO_NEXT },
    // Rule 2's gate is true at rule 1's state too. That overlap is deliberate: it is what makes
    // first-match-wins an observable fact in `npc dump` (match=1 on both, first=1 on one).
    { sGiverCollectingWhen, 1, "You are still missing something.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { sGiverOfferWhen, 2, "Fetch two things for me?", sGiverOfferOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // The generic fallthrough. Registration REQUIRES the last rule to be unconditional, so an NPC
    // whose gate is unmet can never resolve to nothing (D8).
    { nullptr, 0, "Lovely weather for standing about.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sGiver = {
    NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "debug_giver", "Debug: the giver", sGiverRules, 5,
};

// --- NPC_DEBUG_THREE (193) ----------------------------------------------------------------------

const RsDialogueOption sThreeOptions[] = {
    { "Red", RS_DLG_ACTION_NONE, 0, "Red it is.", RS_DLG_NO_NEXT },
    { "Green", RS_DLG_ACTION_NONE, 0, "Green it is.", RS_DLG_NO_NEXT },
    { "Blue", RS_DLG_ACTION_SET_WORLD_FLAG, WORLD_FLAG_DEBUG_THREE, "Blue it is. I will remember.", RS_DLG_NO_NEXT },
};

// A three-option body is hand-laid-out and MEASURED to one row at registration, because
// CustomMessage::AutoFormatString knows CTRL_TWO_CHOICE and does not know CTRL_THREE_CHOICE.
const RsDialogueRule sThreeRules[] = {
    { nullptr, 0, "Pick a colour.", sThreeOptions, 3, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sThree = {
    NPC_DEBUG_THREE, QUEST_TIER_DEBUG, "debug_three", "Debug: the three-way", sThreeRules, 1,
};

// --- NPC_DEBUG_FOUR (195) -----------------------------------------------------------------------

const RsDialogueOption sFourOptions[] = {
    { "The lost cucco", RS_DLG_ACTION_NONE, 0, "Nobody has seen it.", RS_DLG_NO_NEXT },
    { "The broken bridge", RS_DLG_ACTION_NONE, 0, "It has been broken for years.", RS_DLG_NO_NEXT },
    { "The missing letter", RS_DLG_ACTION_NONE, 0, "Ask at the post house.", RS_DLG_NO_NEXT },
    // The LAST row is the one a layout bug loses, so it is the one that has to DO something - the
    // same argument that put a flag on 193's third option.
    { "Nevermind", RS_DLG_ACTION_SET_WORLD_FLAG, WORLD_FLAG_DEBUG_FOUR, "Suit yourself.", RS_DLG_NO_NEXT },
};

// The shape #59 was actually filed for: a QUESTION, then four answers, in a five-row box. The body
// is 31 characters - over the old 24-character cap, comfortably inside the 216 pixels that cap was
// standing in for, and now measured rather than counted.
const RsDialogueRule sFourRules[] = {
    { nullptr, 0, "What can I help you with, Link?", sFourOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sFour = {
    NPC_DEBUG_FOUR, QUEST_TIER_DEBUG, "debug_four", "Debug: the four-way", sFourRules, 1,
};

// --- NPC_DEBUG_TWIN (194) -----------------------------------------------------------------------

const QuestPredicate sTwinMetWhen[] = {
    QP_WORLD_FLAG_SET(WORLD_FLAG_DEBUG_TWIN),
};
const RsDialogueOption sTwinOptions[] = {
    { "Nice to meet you", RS_DLG_ACTION_SET_WORLD_FLAG, WORLD_FLAG_DEBUG_TWIN, "Likewise. I will remember you.",
      RS_DLG_NO_NEXT },
    { "Say nothing", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sTwinRules[] = {
    { sTwinMetWhen, 1, "We have met before.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { nullptr, 0, "Hello there, stranger.", sTwinOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sTwin = {
    NPC_DEBUG_TWIN, QUEST_TIER_DEBUG, "debug_twin", "Debug: the twin", sTwinRules, 2,
};

// --- NPC_DEBUG_FLOOR (196) ----------------------------------------------------------------------
//
// The floor-convention fixture (sturdy-bassoon#94). Its whole job is that one `npc dump 196` under
// each convention proves the substitution reaches every string a conversation can show, because
// each of them travels a different road to the screen:
//
//   body    RsNpc_ComposeRuleText, printed by `npc dump` and `npc resolve` and fed to the box
//   label   expanded by the renderer while it lays the choice out, and measured for WIDTH under
//           EVERY convention at registration - the trap this NPC is the live check for
//   reply   handed to the box through RsText_SetDirectCopy, which is the ONLY reason that call is
//           SetDirectCopy and not SetDirect
//   label   of a quest STEP, reached only through a missing-steps clause - see rule 0 below
//
// Two options rather than a statement, so the label and reply roads are both walked, and no option
// writes anything - a fixture whose whole job is to be read twice must not change state between
// the two readings.
//
// Rule 0 exists for the FOURTH road, which none of the three above reaches: a step LABEL. A quest's
// stepLabels are expanded by RsNpc_MissingList, so the only way to see one composed is a rule
// carrying a missing-steps clause (D26). Gated on quest 52 being in progress, because registration
// refuses a `missingOf` that no predicate in its own rule gates on - and a statement, because
// registration refuses a clause on a rule with options.

const QuestPredicate sFloorCollectingWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_FLOOR, QUEST_STATUS_IN_PROGRESS),
};

const RsDialogueOption sFloorOptions[] = {
    // A token in a LABEL, deliberately short: an option row's budget is 184 pixels, and the
    // registration check now measures this label under both conventions.
    { "Up to the {floor:1}", RS_DLG_ACTION_NONE, 0, "The stair is past the well.", RS_DLG_NO_NEXT },
    // ...and a token in a REPLY, on the option that does nothing, so reading it twice is free.
    { "Nothing, thank you", RS_DLG_ACTION_NONE, 0, "I will be on the {floor:0} if you need me.", RS_DLG_NO_NEXT },
};

const RsDialogueRule sFloorRules[] = {
    // 0 - the missing-steps clause. Its own text carries no token; the tokens arrive from quest 52's
    // stepLabels, appended after a '&'. That is the whole point: this rule proves a label written in
    // a QUEST definition is expanded on the DIALOGUE surface.
    { sFloorCollectingWhen, 1, "The steward is still short of:", nullptr, 0, QUEST_DEBUG_FLOOR, RS_DLG_NO_NEXT },

    // 1 - the fallthrough, and the unconditional last rule registration requires.
    // `{Floor:0}` opens the sentence - the capitalised spelling, which is the reason there are two.
    // Short on purpose: a TWO-option body gets one row of a four-row box, and the registration
    // check now measures that row under BOTH conventions, where the UK label is a character longer.
    { nullptr, 0, "{Floor:0}. Going up?", sFloorOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sFloor = {
    NPC_DEBUG_FLOOR, QUEST_TIER_DEBUG, "debug_floor", "Debug: the {floor:1} sweeper", sFloorRules, 2,
};

// --- NPC_DEBUG_TREE (197) -----------------------------------------------------------------------
//
// The dialogue-tree fixture (sturdy-bassoon#96). One conversation that exercises every claim the
// phase makes, so no single leg of it can pass by accident:
//
//   entry rule           two options, both ungated - so the reply-then-navigate path and the
//                        plain close path are both walked from the ENTRY box.
//                        #96 sketched the entry as a statement leading into SCREEN A. That shape is
//                        legal now - NPC_DEBUG_QUEST_MENU (199) is exactly it - but this entry stays
//                        a choice, because the reply-then-navigate path is the one 197 exists to
//                        walk.
//   opt 0's reply        deliberately long enough to PAGINATE, which is the whole argument for
//                        not having a separate "intermediate dialogue" node kind
//   node 0 (SCREEN A)    four options, so arriving here GROWS the box on a CONTINUED textbox -
//                        the geometry claim, which only a screenshot can check
//   node 1 (SCREEN B)    three ungated options and a fourth that only exists once one of them has
//                        been taken. Two of its options come straight back to it, so B is where
//                        LOOP-BACK is proven; a third goes back to A, so the loop is a real cycle
//                        through two screens and not a self-edge
//
// The reveal is an ordinary world flag and an ordinary predicate. There is no new machinery for it,
// which is exactly why the unlock is permanent - nothing in the system expires a flag.
//
// Every label sits well inside an option row's 184-pixel budget and every body inside one 216-pixel
// row, because registration measures them under BOTH floor conventions and refuses otherwise. The
// prose is short on purpose; flavour belongs in a reply, which gets a whole box to itself.

const QuestPredicate sTreeMillerKnownWhen[] = {
    QP_WORLD_FLAG_SET(WORLD_FLAG_DEBUG_TREE_MILLER),
};

// SCREEN B (node 1). Declared FOURTH-first in reading order below; the array order is the
// definition order, and the fourth row is the one that is not always there.
const RsDialogueOption sTreeScreenBOptions[] = {
    // Loop-back, unchanged: answer, then straight back to this same screen.
    { "How does it work?", RS_DLG_ACTION_NONE, 0,
      "The river turns the wheel, and the wheel turns the stone. It has done since before anyone here was born.", 1 },
    // Loop-back, CHANGED: the same edge, and on the way it sets the flag the fourth option reads.
    // The player now has the context to ask about the miller, so the topic appears.
    { "Who owns it?", RS_DLG_ACTION_SET_WORLD_FLAG, WORLD_FLAG_DEBUG_TREE_MILLER,
      "The miller does, and has for thirty years. A quiet sort. You could ask me about him, if you like.", 1 },
    // Back to SCREEN A, so the cycle runs through two screens rather than being a self-edge.
    { "Back to the start", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    // THE REVEAL. Gated, so it is the fourth visible option only after the option above has been
    // taken - and permanently after that, because a world flag does not decay.
    { "About the miller", RS_DLG_ACTION_NONE, 0, "He keeps to himself. Do not take it personally.", 1,
      sTreeMillerKnownWhen, 1 },
};

// SCREEN A (node 0). Four options, all ungated, so arriving here always grows the box.
const RsDialogueOption sTreeScreenAOptions[] = {
    { "About the mill", RS_DLG_ACTION_NONE, 0, "Ah, the mill. Ask me anything.", 1 },
    { "Who lives here?", RS_DLG_ACTION_NONE, 0, "Six families, and the miller makes seven.", 0 },
    { "Where is the well?", RS_DLG_ACTION_NONE, 0, "Behind the chapel. Mind the step.", 0 },
    { "That is all", RS_DLG_ACTION_NONE, 0, "Come back any time.", RS_DLG_NO_NEXT },
};

const RsDialogueNode sTreeNodes[] = {
    // 0 - SCREEN A
    { nullptr, 0, "What would you like to know?", sTreeScreenAOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // 1 - SCREEN B
    { nullptr, 0, "What about the mill?", sTreeScreenBOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueOption sTreeEntryOptions[] = {
    // A reply AND a `next`: the action fires, the reply box opens on an id that names the pending
    // node, and dismissing it lands on SCREEN A. The reply is long enough to need two pages, which
    // is the point - multi-page intermediate dialogue is a long string, not a new node kind.
    { "Tell me the tale", RS_DLG_ACTION_NONE, 0,
      "Gladly. The mill was here before the village was, and the village grew up around it the way moss grows on a "
      "stone. Everyone you will meet here measures their year by the harvest and the grinding, and half of them owe "
      "the miller something. Now then - what would you like to know first?",
      0 },
    { "Not just now", RS_DLG_ACTION_NONE, 0, "Another time, then.", RS_DLG_NO_NEXT },
};

const RsDialogueRule sTreeRules[] = {
    { nullptr, 0, "Shall I tell you the tale?", sTreeEntryOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sTree = {
    NPC_DEBUG_TREE, QUEST_TIER_DEBUG, "debug_tree", "Debug: the tree", sTreeRules, 1, sTreeNodes, 2,
};

// --- NPC_DEBUG_PAGE (198) -----------------------------------------------------------------------
//
// AUTHORED PAGING (sturdy-bassoon#96 P3), and the demonstration of what it costs.
//
// Engine-level option paging was considered and rejected: it would fight the four-option cap and
// force auto-generated More/Back labels that no character could phrase in its own voice. Authored
// paging needs NO engine work at all - page 2 is just a node, "More..." is just an option with a
// `next` - and this fixture is the proof, since nothing in it uses a feature the tree fixture above
// does not already use.
//
// The two costs the author eats, both visible here:
//   "More..." SPENDS ONE OF THE FOUR SLOTS, so page 1 carries three real topics.
//   PAGE 1 NEEDS A TOPIC BESIDE "More...", because of the two-ungated rule. Page 2 satisfies that
//   naturally with "Back" plus its own topics.
//
// The entry option into page 1 carries NO reply, so this fixture also walks the third of the three
// navigation paths: straight from a choice to a node with no box in between.

const RsDialogueOption sPagePageTwoOptions[] = {
    { "Back", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "The graveyard", RS_DLG_ACTION_NONE, 0, "North of the chapel, through the lych gate.", 1 },
    { "The old bridge", RS_DLG_ACTION_NONE, 0, "Downriver. It has not been safe in years.", 1 },
    { "That is all", RS_DLG_ACTION_NONE, 0, "Safe travels.", RS_DLG_NO_NEXT },
};

const RsDialogueOption sPagePageOneOptions[] = {
    { "The mill", RS_DLG_ACTION_NONE, 0, "Follow the river until you hear it.", 0 },
    { "The well", RS_DLG_ACTION_NONE, 0, "Behind the chapel. Mind the step.", 0 },
    { "The chapel", RS_DLG_ACTION_NONE, 0, "The tall roof. You cannot miss it.", 0 },
    // The paging option. No reply and no action: it is pure navigation, which is what makes it
    // read as a page turn rather than as an answer.
    { "More...", RS_DLG_ACTION_NONE, 0, nullptr, 1 },
};

const RsDialogueNode sPageNodes[] = {
    // 0 - page one
    { nullptr, 0, "Where are you headed?", sPagePageOneOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // 1 - page two
    { nullptr, 0, "Anywhere else?", sPagePageTwoOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueOption sPageEntryOptions[] = {
    { "Yes please", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "No thank you", RS_DLG_ACTION_NONE, 0, "Mind how you go.", RS_DLG_NO_NEXT },
};

const RsDialogueRule sPageRules[] = {
    { nullptr, 0, "Looking for directions?", sPageEntryOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sPage = {
    NPC_DEBUG_PAGE, QUEST_TIER_DEBUG, "debug_page", "Debug: the page turner", sPageRules, 1, sPageNodes, 2,
};

// --- NPC_DEBUG_QUEST_MENU (199) ------------------------------------------------------------------
//
// The tree follow-ups (#96), on QUEST_DEBUG_SMOKE (48): three any-order steps and no step labels, so
// the missing-steps clause prints the tokens `red`, `green` and `blue` - deterministic, and on a quest
// with no prerequisites. Deliberately NOT quest 50, whose tokens are `egg`, `flour` and `milk`: this
// NPC stands in the same level as the Cook, and a debug list that reads like his shopping list is
// exactly the confusion sturdy-bassoon#88 cleaned out of quest 51. The shape is the one a real quest-giver wants and the first cut of
// #96 could not express: ask about the job, hear what is left, come back to the menu.
//
//   rules 0-1   two entry STATEMENTS that continue - #96 sketched exactly this, and the first cut had
//               to refuse it. Rule 0 speaks only during the job, and continues straight to a list.
//   node 0      the MENU. Three options, two ungated. "What is left?" is GATED on the job being in
//               progress.
//   nodes 1-2   a NODE GROUP behind "About the job": node 1 while the job is in progress, node 2 - the
//               group's ungated end - otherwise. One edge, two things said, no option spent on routing.
//
// And the missing-steps clause on a node, covered each of the THREE ways the arrival analysis can
// cover one - so every term of that analysis is exercised by a definition that REGISTERS, and not
// only by the refusal table:
//
//   node 1      by its OWN gate
//   node 4      by the gated OPTION two hops back ("What is left?" -> node 3 -> node 4), inherited
//               across an ungated statement
//   node 5      by the gated SOURCE screen, rule 0 - the realistic shape: a greeting that only speaks
//               during the job, continuing straight into the list
//
// Every non-menu node continues back to the menu. "Goodbye" is the menu's one ungated way out, and
// registration now checks that one is there: without it every screen here would loop forever.

const QuestPredicate sMenuJobInProgressWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_SMOKE, QUEST_STATUS_IN_PROGRESS),
};

const RsDialogueOption sMenuOptions[] = {
    { "About the job", RS_DLG_ACTION_NONE, 0, nullptr, 1 },
    { "What is left?", RS_DLG_ACTION_NONE, 0, nullptr, 3, sMenuJobInProgressWhen, 1 },
    { "Goodbye", RS_DLG_ACTION_NONE, 0, "Safe travels.", RS_DLG_NO_NEXT },
};

const RsDialogueNode sMenuNodes[] = {
    // 0 - the menu
    { nullptr, 0, "What do you need?", sMenuOptions, 3, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // 1 - the group's first member, only while the job is in progress: clause covered by its OWN gate
    { sMenuJobInProgressWhen, 1, "The job? Still to find:", nullptr, 0, QUEST_DEBUG_SMOKE, 0 },
    // 2 - the group's ungated end: every other status
    { nullptr, 0, "No job for you right now. Ask again later.", nullptr, 0, RS_DLG_NO_MISSING, 0 },
    // 3 - an ungated statement between the gated option and the list
    { nullptr, 0, "Let me think.", nullptr, 0, RS_DLG_NO_MISSING, 4 },
    // 4 - ungated: clause covered by the OPTION two hops back
    { nullptr, 0, "Left to find:", nullptr, 0, QUEST_DEBUG_SMOKE, 0 },
    // 5 - ungated: clause covered by the gated SOURCE screen, rule 0
    { nullptr, 0, "Still on the list:", nullptr, 0, QUEST_DEBUG_SMOKE, 0 },
};

const RsDialogueRule sMenuRules[] = {
    // 0 - during the job: a greeting that continues straight to what is left
    { sMenuJobInProgressWhen, 1, "Back again, then.", nullptr, 0, RS_DLG_NO_MISSING, 5 },
    // 1 - the unconditional fallthrough D8 requires
    { nullptr, 0, "Ah, a visitor.", nullptr, 0, RS_DLG_NO_MISSING, 0 },
};

const RsNpcDef sQuestMenu = {
    NPC_DEBUG_QUEST_MENU, QUEST_TIER_DEBUG, "debug_quest_menu", "Debug: the quest menu", sMenuRules, 2,
    sMenuNodes,           6,
};

// --- NPC_DEBUG_SHOP (200) ------------------------------------------------------------------------
//
// The #281 verbs, on QUEST_DEBUG_ERRAND (53) and QUEST_DEBUG_GROCERIES (54):
//
//   rule 0      the menu. "Buy a token" charges 10 and is GATED on RupeesAtLeast(10), so a player who
//               cannot pay never sees it. "Wares" leads to node 5.
//   node 5      the wares. "A loaf" is a BUY_ITEM of 54's step 0 for 10, gated on affording it and on
//               not having it; its `next` is node 6. "A gold bar" (1000) and "Buy the shop" (a
//               CHARGE_RUPEES of 1000) are ungated and more than any wallet holds, so each is the
//               refusal, cannot_afford, every time, and takes nothing.
//   nodes 0-3   a node GROUP behind "About the errand", by quest state:
//                 0  not started: "Gladly" STARTS it - a journal notice at the close
//                 1  started, parcel not given: "Take it" is GIVE_ITEM with a reply and a `next`
//                 2  parcel held: "Here it is" COMPLETES it - a notice, and the 15-rupee reward
//                 3  the group's ungated end: done
//   node 4      where GIVE_ITEM's `next` re-opens the conversation, with no A press, once the
//               get-item ceremony and the pickup box are over.
//   node 6      the same, after the loaf is bought - and paid for, only then.

const QuestPredicate sShopCanAffordWhen[] = {
    QP_RUPEES_AT_LEAST(10),
};
const QuestPredicate sShopErrandOpenWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_ERRAND, QUEST_STATUS_NOT_STARTED),
};
const QuestPredicate sShopParcelDueWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_ERRAND, QUEST_STATUS_IN_PROGRESS),
    QP_NOT_QUEST_STEP_SET(QUEST_DEBUG_ERRAND, 0),
};
const QuestPredicate sShopParcelHeldWhen[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_ERRAND, QUEST_STATUS_IN_PROGRESS),
    QP_QUEST_STEP_SET(QUEST_DEBUG_ERRAND, 0),
};

const QuestPredicate sShopLoafWhen[] = {
    QP_RUPEES_AT_LEAST(10),
    QP_NOT_QUEST_STEP_SET(QUEST_DEBUG_GROCERIES, 0),
};

const RsDialogueOption sShopMenuOptions[] = {
    { "Buy a token (10)", RS_DLG_ACTION_CHARGE_RUPEES, 10, "Ten rupees. Thank you kindly!", RS_DLG_NO_NEXT,
      sShopCanAffordWhen, 1 },
    { "Wares", RS_DLG_ACTION_NONE, 0, nullptr, 5 },
    { "About the errand", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Goodbye", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueOption sShopWaresOptions[] = {
    { "A loaf (10)", RS_DLG_ACTION_BUY_ITEM, RS_DLG_BUY(QUEST_DEBUG_GROCERIES, 0, 10), "Fresh this morning.", 6,
      sShopLoafWhen, 2, RS_DLG_NOTICE },
    { "A gold bar (1000)", RS_DLG_ACTION_BUY_ITEM, RS_DLG_BUY(QUEST_DEBUG_GROCERIES, 1, 1000),
      "Ha! Not on your wages.", RS_DLG_NO_NEXT },
    { "Buy the shop (1000)", RS_DLG_ACTION_CHARGE_RUPEES, 1000, "Ha! Come back with the money.", RS_DLG_NO_NEXT },
    { "Never mind", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueOption sShopOfferOptions[] = {
    { "Gladly", RS_DLG_ACTION_START_QUEST, QUEST_DEBUG_ERRAND, "Splendid. Ask me for it.", RS_DLG_NO_NEXT, nullptr, 0,
      RS_DLG_NOTICE },
    { "Not today", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueOption sShopGiveOptions[] = {
    { "Take it", RS_DLG_ACTION_GIVE_ITEM, RS_DLG_ITEM(QUEST_DEBUG_ERRAND, 0), "Mind it, it is fragile.", 4, nullptr, 0,
      RS_DLG_NOTICE },
    { "Not yet", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueOption sShopDeliverOptions[] = {
    { "Here it is", RS_DLG_ACTION_COMPLETE_QUEST, QUEST_DEBUG_ERRAND, "Wonderful, thank you!", RS_DLG_NO_NEXT, nullptr, 0,
      RS_DLG_NOTICE },
    { "Not yet", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};

const RsDialogueNode sShopNodes[] = {
    // 0-3 - the errand group
    { sShopErrandOpenWhen, 1, "Fetch a parcel for me?", sShopOfferOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { sShopParcelDueWhen, 2, "Here is the parcel.", sShopGiveOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { sShopParcelHeldWhen, 2, "Have you the parcel?", sShopDeliverOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { nullptr, 0, "No more errands today.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // 4 - where the give re-opens
    { nullptr, 0, "Now bring it straight back.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // 5 - the wares
    { nullptr, 0, "Anything take your fancy?", sShopWaresOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    // 6 - where the sale re-opens
    { nullptr, 0, "Enjoy it.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueRule sShopRules[] = {
    { nullptr, 0, "What can I do for you?", sShopMenuOptions, 4, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sShop = {
    NPC_DEBUG_SHOP, QUEST_TIER_DEBUG, "debug_shop", "Debug: the shopkeeper", sShopRules, 1, sShopNodes, 7,
};

// --- NPC_DEBUG_TRADER (206) ---------------------------------------------------------------------
//
// The #286 actions on the entry rule (seven rows, so it scrolls). Every row shows whatever Link carries or holds,
// and a refusal says why in place of the reply, with vanilla's error sound (RsItems_SayRefusal) - so each reply is
// written for the action having happened.
//
//   "Free planks"    GIVE_ITEMS 5 planks: a gift is never refused, it fills to the cap.
//   "Nails (5)"      BUY_ITEMS 10 steel nails for 5 rupees: refused only with 999 nails ("You can't carry any more
//                    steel nails.") or short of 5 rupees ("You don't have enough rupees."); short of the cap it fills
//                    to it at the full price.
//   "Hand 3 planks"  TAKE_ITEMS 3 planks: refused short of three ("You haven't got 3 planks.").
//   "Sell 2 planks"  SELL_ITEMS 2 planks for 4 rupees: refused short of two.
//   "A trinket"      GIVE_KEY_ITEM the debug key item, gated on not holding it (state, not price: held, the row
//                    would be meaningless); its ceremony plays once the conversation is over.
//   "Every log"      GIVE_ITEMS 999 logs: the cap exactly, so with any log carried it fills to the cap and the rest
//                    is lost, with the float as ever.

const QuestPredicate sTraderTrinketWhen[] = {
    QP_NOT_WORLD_FLAG_SET(WORLD_FLAG_DEBUG_KEY_ITEM),
};

const RsDialogueOption sTraderOptions[] = {
    { "Free planks", RS_DLG_ACTION_GIVE_ITEMS, RS_ITEMS(RS_ITEM_PLANK, 5), "Five planks. Mind the splinters.",
      RS_DLG_NO_NEXT },
    { "Nails (5)", RS_DLG_ACTION_BUY_ITEMS, RS_ITEMS_PRICED(RS_ITEM_STEEL_NAILS, 10, 5), "Ten nails, five rupees.",
      RS_DLG_NO_NEXT },
    { "Hand 3 planks", RS_DLG_ACTION_TAKE_ITEMS, RS_ITEMS(RS_ITEM_PLANK, 3), "Three planks. Thank you.",
      RS_DLG_NO_NEXT },
    { "Sell 2 planks", RS_DLG_ACTION_SELL_ITEMS, RS_ITEMS_PRICED(RS_ITEM_PLANK, 2, 4), "Two planks, four rupees.",
      RS_DLG_NO_NEXT },
    { "A trinket", RS_DLG_ACTION_GIVE_KEY_ITEM, RS_KEY_ITEM_DEBUG, "Keep it safe.", RS_DLG_NO_NEXT,
      sTraderTrinketWhen, 1 },
    { "Every log", RS_DLG_ACTION_GIVE_ITEMS, RS_ITEMS(RS_ITEM_LOGS, 999), "All of them, as many as you can carry.",
      RS_DLG_NO_NEXT },
    { "Goodbye", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};

const RsDialogueRule sTraderRules[] = {
    // One line: a screen of more than four options scrolls, and its body has one row (#290).
    { nullptr, 0, "Planks, nails or trinkets?", sTraderOptions, 7, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sTrader = {
    NPC_DEBUG_TRADER, QUEST_TIER_DEBUG, "debug_trader", "Debug: the trader", sTraderRules, 1, nullptr, 0,
};

// --- NPC_DEBUG_SCROLL (201) ----------------------------------------------------------------------
//
// A list longer than the box (#290). Every topic's reply names it, so a pick made after scrolling
// proves by its reply - and by the marker's `option=` - that the window's offset was added.
//
//   rule 0      ten options. "Topic 6" is GATED on RupeesAtLeast(100), so `rupee 150` and `rupee 50`
//               switch the list between ten and nine visible, and a pick below it shows whether the
//               mapping skipped the hidden row. "The long list" leads to node 0; "Goodbye" closes.
//   node 0      the cap: sixteen options, every one ungated.

const QuestPredicate sScrollRichWhen[] = {
    QP_RUPEES_AT_LEAST(100),
};

const RsDialogueOption sScrollTopicOptions[] = {
    { "Topic 1", RS_DLG_ACTION_NONE, 0, "You picked topic 1.", RS_DLG_NO_NEXT },
    { "Topic 2", RS_DLG_ACTION_NONE, 0, "You picked topic 2.", RS_DLG_NO_NEXT },
    { "Topic 3", RS_DLG_ACTION_NONE, 0, "You picked topic 3.", RS_DLG_NO_NEXT },
    { "Topic 4", RS_DLG_ACTION_NONE, 0, "You picked topic 4.", RS_DLG_NO_NEXT },
    { "Topic 5", RS_DLG_ACTION_NONE, 0, "You picked topic 5.", RS_DLG_NO_NEXT },
    { "Topic 6 (rich only)", RS_DLG_ACTION_NONE, 0, "You picked topic 6.", RS_DLG_NO_NEXT, sScrollRichWhen, 1 },
    { "Topic 7", RS_DLG_ACTION_NONE, 0, "You picked topic 7.", RS_DLG_NO_NEXT },
    { "Topic 8", RS_DLG_ACTION_NONE, 0, "You picked topic 8.", RS_DLG_NO_NEXT },
    { "The long list", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Goodbye", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};

const RsDialogueOption sScrollLongOptions[] = {
    { "Entry 1", RS_DLG_ACTION_NONE, 0, "Entry 1.", RS_DLG_NO_NEXT },
    { "Entry 2", RS_DLG_ACTION_NONE, 0, "Entry 2.", RS_DLG_NO_NEXT },
    { "Entry 3", RS_DLG_ACTION_NONE, 0, "Entry 3.", RS_DLG_NO_NEXT },
    { "Entry 4", RS_DLG_ACTION_NONE, 0, "Entry 4.", RS_DLG_NO_NEXT },
    { "Entry 5", RS_DLG_ACTION_NONE, 0, "Entry 5.", RS_DLG_NO_NEXT },
    { "Entry 6", RS_DLG_ACTION_NONE, 0, "Entry 6.", RS_DLG_NO_NEXT },
    { "Entry 7", RS_DLG_ACTION_NONE, 0, "Entry 7.", RS_DLG_NO_NEXT },
    { "Entry 8", RS_DLG_ACTION_NONE, 0, "Entry 8.", RS_DLG_NO_NEXT },
    { "Entry 9", RS_DLG_ACTION_NONE, 0, "Entry 9.", RS_DLG_NO_NEXT },
    { "Entry 10", RS_DLG_ACTION_NONE, 0, "Entry 10.", RS_DLG_NO_NEXT },
    { "Entry 11", RS_DLG_ACTION_NONE, 0, "Entry 11.", RS_DLG_NO_NEXT },
    { "Entry 12", RS_DLG_ACTION_NONE, 0, "Entry 12.", RS_DLG_NO_NEXT },
    { "Entry 13", RS_DLG_ACTION_NONE, 0, "Entry 13.", RS_DLG_NO_NEXT },
    { "Entry 14", RS_DLG_ACTION_NONE, 0, "Entry 14.", RS_DLG_NO_NEXT },
    { "Entry 15", RS_DLG_ACTION_NONE, 0, "Entry 15.", RS_DLG_NO_NEXT },
    { "Done", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};

const RsDialogueNode sScrollNodes[] = {
    { nullptr, 0, "All sixteen:", sScrollLongOptions, 16, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueRule sScrollRules[] = {
    { nullptr, 0, "Ask me anything.", sScrollTopicOptions, 10, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsNpcDef sScrollNpc = {
    NPC_DEBUG_SCROLL, QUEST_TIER_DEBUG, "debug_scroll", "Debug: the long list", sScrollRules, 1, sScrollNodes, 1,
};

// --- NPC_DEBUG_MEMORY (202) ----------------------------------------------------------------------
//
// Choice memory (#281). The menu is a NODE, since options can only point at nodes and a menu you come
// back to has to be one; the entry rule is a statement that leads into it.
//
//   node 0  A: ten topics, each replying and coming BACK to A - the plainest return, which should put
//           the cursor straight back on the topic. "The long list" goes down to B.
//   node 1  B: sixteen entries, each replying and going back up to A, "Go deeper" down to C, and
//           "Back" up to A.
//   node 2  C: two ways up - to A (popping B and C), or to B (popping C).

const RsDialogueOption sMemoryTopicOptions[] = {
    { "Topic 1", RS_DLG_ACTION_NONE, 0, "You picked topic 1.", 0 },
    { "Topic 2", RS_DLG_ACTION_NONE, 0, "You picked topic 2.", 0 },
    { "Topic 3", RS_DLG_ACTION_NONE, 0, "You picked topic 3.", 0 },
    { "Topic 4", RS_DLG_ACTION_NONE, 0, "You picked topic 4.", 0 },
    { "Topic 5", RS_DLG_ACTION_NONE, 0, "You picked topic 5.", 0 },
    { "Topic 6", RS_DLG_ACTION_NONE, 0, "You picked topic 6.", 0 },
    { "Topic 7", RS_DLG_ACTION_NONE, 0, "You picked topic 7.", 0 },
    { "Topic 8", RS_DLG_ACTION_NONE, 0, "You picked topic 8.", 0 },
    { "The long list", RS_DLG_ACTION_NONE, 0, nullptr, 1 },
    { "Goodbye", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueOption sMemoryEntryOptions[] = {
    { "Entry 1", RS_DLG_ACTION_NONE, 0, "Entry 1.", 0 },
    { "Entry 2", RS_DLG_ACTION_NONE, 0, "Entry 2.", 0 },
    { "Entry 3", RS_DLG_ACTION_NONE, 0, "Entry 3.", 0 },
    { "Entry 4", RS_DLG_ACTION_NONE, 0, "Entry 4.", 0 },
    { "Entry 5", RS_DLG_ACTION_NONE, 0, "Entry 5.", 0 },
    { "Entry 6", RS_DLG_ACTION_NONE, 0, "Entry 6.", 0 },
    { "Entry 7", RS_DLG_ACTION_NONE, 0, "Entry 7.", 0 },
    { "Entry 8", RS_DLG_ACTION_NONE, 0, "Entry 8.", 0 },
    { "Entry 9", RS_DLG_ACTION_NONE, 0, "Entry 9.", 0 },
    { "Entry 10", RS_DLG_ACTION_NONE, 0, "Entry 10.", 0 },
    { "Entry 11", RS_DLG_ACTION_NONE, 0, "Entry 11.", 0 },
    { "Entry 12", RS_DLG_ACTION_NONE, 0, "Entry 12.", 0 },
    { "Entry 13", RS_DLG_ACTION_NONE, 0, "Entry 13.", 0 },
    { "Entry 14", RS_DLG_ACTION_NONE, 0, "Entry 14.", 0 },
    { "Go deeper", RS_DLG_ACTION_NONE, 0, nullptr, 2 },
    { "Back", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
};
const RsDialogueOption sMemoryDeepOptions[] = {
    { "Back to the topics", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Back to the long list", RS_DLG_ACTION_NONE, 0, nullptr, 1 },
};

const RsDialogueNode sMemoryNodes[] = {
    { nullptr, 0, "What shall we discuss?", sMemoryTopicOptions, 10, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { nullptr, 0, "All sixteen:", sMemoryEntryOptions, 16, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { nullptr, 0, "Deeper still.", sMemoryDeepOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueRule sMemoryRules[] = {
    { nullptr, 0, "Let us talk.", nullptr, 0, RS_DLG_NO_MISSING, 0 },
};

const RsNpcDef sMemoryNpc = {
    NPC_DEBUG_MEMORY, QUEST_TIER_DEBUG, "debug_memory", "Debug: the memory", sMemoryRules, 1, sMemoryNodes, 3,
};

// --- NPC_DEBUG_SPEAKER_A (203), _B (204), _ABSENT (205) ----------------------------------------
//
// A speaker per screen (#281). 203 owns the conversation; every line says who speaks it ("A:" or "B:"),
// so a screenshot shows the line matched its speaker and the markers show the camera went to it.
//
//   rule 0  B speaks FIRST, so the camera opens on 204 rather than on 203, whom Link talked to.
//   node 0  A's menu (naming 203 outright). Six options, so it scrolls - a scroll re-lays the same
//           screen and must not move the floor:
//             Ask B         B answers (a reply speaker), back to the menu
//             Ask A         A answers (the screen's speaker, by default), back to the menu
//             Ask C         205 answers - registered, never placed, so A keeps the floor
//             Hear them     B then A, two statements, back to the menu
//             Take a token  GIVE_ITEM; B hands it over in words, the gift re-opens on B's node 3
//             Goodbye       B says goodbye, and the conversation closes on B's line
//   node 1  B: a statement continuing to node 2.
//   node 2  A: (the default speaker), back to the menu.
//   node 3  B: where the gift re-opens, back to the menu.

const QuestPredicate sSpeakerTokenDueWhen[] = {
    QP_NOT_QUEST_STEP_SET(QUEST_DEBUG_SPEAKER, 0),
};

const RsDialogueOption sSpeakerMenuOptions[] = {
    { "Ask B", RS_DLG_ACTION_NONE, 0, "B: I answer what I am asked.", 0, nullptr, 0, 0,
      RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_B) },
    { "Ask A", RS_DLG_ACTION_NONE, 0, "A: And I answer mine.", 0 },
    { "Ask C", RS_DLG_ACTION_NONE, 0, "A: C never came, so I will answer.", 0, nullptr, 0, 0,
      RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_ABSENT) },
    { "Hear them both", RS_DLG_ACTION_NONE, 0, nullptr, 1 },
    { "Take a token", RS_DLG_ACTION_GIVE_ITEM, RS_DLG_ITEM(QUEST_DEBUG_SPEAKER, 0), "B: Here, take this.", 3,
      sSpeakerTokenDueWhen, 1, 0, RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_B) },
    { "Goodbye", RS_DLG_ACTION_NONE, 0, "B: Bye now.", RS_DLG_NO_NEXT, nullptr, 0, 0,
      RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_B) },
};

const RsDialogueNode sSpeakerNodes[] = {
    { nullptr, 0, "A: Two of us. Ask away.", sSpeakerMenuOptions, 6, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT,
      RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_A) },
    { nullptr, 0, "B: I go first.", nullptr, 0, RS_DLG_NO_MISSING, 2, RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_B) },
    { nullptr, 0, "A: And I go second.", nullptr, 0, RS_DLG_NO_MISSING, 0 },
    { nullptr, 0, "B: Keep it safe, now.", nullptr, 0, RS_DLG_NO_MISSING, 0, RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_B) },
};

const RsDialogueRule sSpeakerRules[] = {
    { nullptr, 0, "B: Hold on, let me speak first.", nullptr, 0, RS_DLG_NO_MISSING, 0,
      RS_DLG_SPEAKER(NPC_DEBUG_SPEAKER_B) },
};

const RsNpcDef sSpeakerA = {
    NPC_DEBUG_SPEAKER_A, QUEST_TIER_DEBUG, "debug_speaker_a", "Debug: speaker A", sSpeakerRules, 1, sSpeakerNodes, 4,
};

// The cast. Each needs a conversation of its own to register - talking to one directly is harmless.
const RsDialogueRule sSpeakerBRules[] = {
    { nullptr, 0, "B: Talk to A; I only chime in.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsNpcDef sSpeakerB = {
    NPC_DEBUG_SPEAKER_B, QUEST_TIER_DEBUG, "debug_speaker_b", "Debug: speaker B", sSpeakerBRules, 1,
};
const RsDialogueRule sSpeakerAbsentRules[] = {
    { nullptr, 0, "C: You should not be able to find me.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsNpcDef sSpeakerAbsent = {
    NPC_DEBUG_SPEAKER_ABSENT, QUEST_TIER_DEBUG, "debug_speaker_absent", "Debug: the absent speaker",
    sSpeakerAbsentRules, 1,
};

// --- the malformed table --------------------------------------------------------------------
//
// One entry per refusal message in NpcDialogue.cpp's validator. `npc badcheck` runs
// RsNpc_DefProblem - the SAME validator with no log and no assert - over all of them, and the run
// is a pass only when every single one is refused. Nothing here is ever registered.
//
// The point is not the count. It is that only this proves REGISTRATION is wired to the validator,
// which a table of good definitions cannot show - the distinction P2 drew for markup.

const RsDialogueOption sOkOptions[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, "Fine.", RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sOkRules[] = {
    { nullptr, 0, "A clean rule.", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
// The one table that does NOT state missingOf per row, because it cannot: it is zero-initialised
// on purpose to be too long. Its rows never reach rule validation - ruleCount is refused first.
const RsDialogueRule sManyRules[RS_DIALOGUE_MAX_RULES + 1] = {};

// Every one of these is a NAMED file-scope object. A table of pointers to temporaries would dangle
// the moment its initialiser finished, and `badcheck` would be reading freed memory in order to
// report that a definition is bad - a failure that would look exactly like success.
const RsDialogueRule sBadWhenNull[] = { { nullptr, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const QuestPredicate sPredUnknownKind[] = { { (QuestPredicateKind)99, 0, 0, 0 } };
const RsDialogueRule sBadPredKind[] = {
    { sPredUnknownKind, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const QuestPredicate sPredStatusRange[] = { QP_QUEST_STATUS_IS(999, QUEST_STATUS_COMPLETE) };
const RsDialogueRule sBadPredStatus[] = {
    { sPredStatusRange, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const QuestPredicate sPredPrereqRange[] = { QP_QUEST_PREREQS_MET(999) };
const RsDialogueRule sBadPredPrereq[] = {
    { sPredPrereqRange, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const QuestPredicate sPredFlagRange[] = { QP_WORLD_FLAG_SET(999999) };
const RsDialogueRule sBadPredFlag[] = { { sPredFlagRange, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };

const RsDialogueRule sBadTextNull[] = { { nullptr, 0, nullptr, nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const RsDialogueRule sBadTextHash[] = {
    { nullptr, 0, "a #item:hash# span", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTextPercent[] = {
    { nullptr, 0, "one hundred percent: 100%", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTextCaret[] = { { nullptr, 0, "a box^break", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const RsDialogueRule sBadTextQuote[] = {
    { nullptr, 0, "a \"quoted\" word", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTextEmpty[] = { { nullptr, 0, "", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const RsDialogueRule sBadOptionsNull[] = { { nullptr, 0, "text", nullptr, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const RsDialogueRule sBadOneOption[] = { { nullptr, 0, "text", sOkOptions, 1, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
// One option past what the renderer draws. This entry USED to be `sOkOptions, 4` back when the cap
// was three - an option COUNT of 4 over a 2-element array, safe only because the count check
// refused it before anything indexed it. Raising the cap to 4 would have turned that into a real
// out-of-bounds read inside the validator whose entire job is to refuse bad definitions, so the
// array is now genuinely as long as the count claims. Replaced IN PLACE, never reordered: the
// acceptance drivers pin these by index.
// One past the cap. It was five options when the cap was four; #290 raised the cap to sixteen, so the
// array is sized from the cap now and the row keeps its index (the label says what it tests).
const RsDialogueOption sOverCapOpts[RS_DIALOGUE_MAX_OPTIONS + 1] = {
    { "A", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "B", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "C", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "D", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "E", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "F", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "G", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "H", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "I", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "J", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "K", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "L", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "M", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "N", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "O", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT }, { "P", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "Q", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadOverCapOptions[] = {
    { nullptr, 0, "text", sOverCapOpts, RS_DIALOGUE_MAX_OPTIONS + 1, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueOption sThreeOk[] = {
    { "A", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "B", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "C", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadThreeLong[] = {
    { nullptr, 0, "This body is far too long to fit one line beside a three-way choice.", sThreeOk, 3,
      RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadThreeMultiline[] = {
    { nullptr, 0, "Two&lines", sThreeOk, 3, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const RsDialogueOption sOptLabelNull[] = {
    { nullptr, RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadLabelNull[] = { { nullptr, 0, "text", sOptLabelNull, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const RsDialogueOption sOptLabelEmpty[] = {
    { "", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadLabelEmpty[] = {
    { nullptr, 0, "text", sOptLabelEmpty, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptLabelLines[] = {
    { "Two&lines", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadLabelLines[] = {
    { nullptr, 0, "text", sOptLabelLines, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptReplyPercent[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, "a reply with 50% too much", RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadReply[] = { { nullptr, 0, "text", sOptReplyPercent, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const RsDialogueOption sOptActionKind[] = {
    { "Yes", (RsDialogueActionKind)99, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadActionKind[] = {
    { nullptr, 0, "text", sOptActionKind, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptActionQuest[] = {
    { "Yes", RS_DLG_ACTION_START_QUEST, 999, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadActionQuest[] = {
    { nullptr, 0, "text", sOptActionQuest, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptActionFlagRange[] = {
    { "Yes", RS_DLG_ACTION_SET_WORLD_FLAG, 999999, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadActionFlagRange[] = {
    { nullptr, 0, "text", sOptActionFlagRange, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
// A DEBUG-band NPC setting a PRODUCTION-band flag: `quest debugwipe` clears only the debug band, so
// this would leave state a wipe cannot undo. Same rule Quest_Register applies to a world-flag reward.
const RsDialogueOption sOptActionFlagBand[] = {
    { "Yes", RS_DLG_ACTION_SET_WORLD_FLAG, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadActionFlagBand[] = {
    { nullptr, 0, "text", sOptActionFlagBand, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// The three ways a missing-steps clause can be wrong (D26, P4). The third one is the interesting
// one: a rule whose `missingOf` names a quest it does not gate on is usually not a typo'd quest id
// at all - it is a row that stopped one field early, value-initialising the field to 0, which is a
// real QuestId. This is the check that turns that silent copy-paste into a refused definition.
const RsDialogueRule sBadMissingRange[] = { { nullptr, 0, "text", nullptr, 0, 999, RS_DLG_NO_NEXT } };
const RsDialogueRule sBadMissingUngated[] = { { nullptr, 0, "text", nullptr, 0, QUEST_DEBUG_GIVER, RS_DLG_NO_NEXT } };
const QuestPredicate sMissingGate[] = { QP_QUEST_STATUS_IS(QUEST_DEBUG_GIVER, QUEST_STATUS_IN_PROGRESS) };
const RsDialogueRule sBadMissingThree[] = {
    { sMissingGate, 1, "Pick one.", sThreeOk, 3, QUEST_DEBUG_GIVER, RS_DLG_NO_NEXT },
};

// A two-option body long enough that AutoFormatString pushes the choice onto a second page. The
// cost of getting this wrong is not cosmetic: the first A press turns the page instead of
// picking, so the conversation does something other than what the table says. It shipped once,
// in P4, and only a screenshot found it - which is why the check now asks the renderer.
const RsDialogueRule sBadTwoOptionLong[] = {
    { nullptr, 0, "Will you fetch what my cake needs, and be quick about it before the Duke arrives?",
      sOkOptions, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// The gate here is Always() - it EVALUATES true. The check is structural (whenCount == 0), not
// semantic, because "this rule happens to be true right now" is not the same guarantee as "this
// rule is true in every state", and only the second one makes the fallthrough safe.
// A label wider than an option row (#59). Single line, clean prose, well under any character count
// anyone would have guessed at - and 24 W's is 288 pixels against a 184-pixel budget. The whole
// argument for measuring instead of counting, in one fixture.
const RsDialogueOption sOptLabelWide[] = {
    { "WWWWWWWWWWWWWWWWWWWWWWWW", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadLabelWide[] = { { nullptr, 0, "text", sOptLabelWide, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };

// The five ways a `{floor:N}` token can be wrong (sturdy-bassoon#94), one per RsFloorTokenError
// that a definition can actually carry. Spread across the three strings that take tokens rather
// than piled onto `text`, so the table also proves the gate is wired at each site and not only at
// the first one it reaches.
const RsDialogueRule sBadTokenUnclosed[] = {
    { nullptr, 0, "Up on the {floor:1", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTokenStray[] = {
    { nullptr, 0, "Up on the floor:1}", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTokenNoColon[] = {
    { nullptr, 0, "Up on the {floor}", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
// `{storey:1}` - a near miss. It has to be refused for the reason the journal's tag table gives:
// a near miss that quietly rendered as literal prose is the failure this grammar exists to stop.
const RsDialogueOption sOptTokenUnknown[] = {
    { "Up to the {storey:1}", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTokenUnknown[] = {
    { nullptr, 0, "text", sOptTokenUnknown, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
// Two digits. The cap is one, and `{floor:12}` is the shape a would-be twelfth storey takes.
const RsDialogueOption sOptTokenBadIndex[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, "See you on the {floor:12}.", RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTokenBadIndex[] = {
    { nullptr, 0, "text", sOptTokenBadIndex, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// A `{text:key}` no text file answers (sturdy-bassoon#170), at each string that takes one.
const RsDialogueRule sBadTextKeyBody[] = {
    { nullptr, 0, "{text:debug.no_such_line}", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptTextKeyLabel[] = {
    { "{text:debug.no_such_line}", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTextKeyLabel[] = {
    { nullptr, 0, "text", sOptTextKeyLabel, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptTextKeyReply[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, "{text:debug.no_such_line}", RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadTextKeyReply[] = {
    { nullptr, 0, "text", sOptTextKeyReply, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

const QuestPredicate sAlwaysGate[] = { QP_ALWAYS() };
const RsDialogueRule sBadLastConditional[] = {
    { sAlwaysGate, 1, "a conditional last rule", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// --- the dialogue-tree refusals (sturdy-bassoon#96) ----------------------------------------------
//
// One entry per refusal the tree work added. They are grouped here, and APPENDED to the table at
// the bottom, for the reason every earlier group was: `bad[N]` indices already pinned by the P3 and
// #59 and #94 acceptance drivers stay verbatim.

// `next` naming a node that does not exist. Written as node 0 on a definition with NO nodes,
// because that is also what a row that stopped one field early looks like - the value-initialised
// 0 the struct comment warns about.
const RsDialogueOption sOptNextNoNode[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadNextRange[] = { { nullptr, 0, "text", sOptNextNoNode, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };

// A node nothing names. The rules reach node 0; node 1 is written, populated and stranded - which
// has no in-game symptom at all, because the symptom is a screen that never appears.
const RsDialogueOption sOptToNodeZero[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sUnreachableRules[] = {
    { nullptr, 0, "text", sOptToNodeZero, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueNode sUnreachableNodes[] = {
    { nullptr, 0, "the reachable one", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { nullptr, 0, "nobody can get here", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// A node reachable ONLY from another unreachable node. The pair would pass a walk seeded from every
// node, and is exactly why the real walk starts at rules only.
const RsDialogueNode sOrphanPairNodes[] = {
    { nullptr, 0, "the reachable one", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
    { nullptr, 0, "orphan", sOptToNodeZero, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT }, // -> node 0, but nothing -> here
};

// THE TWO-UNGATED RULE. Two declared options, one of them gated: gating can take this screen down
// to a single visible option, which is CTRL_TWO_CHOICE with one label - a cursor on a row that is
// not there. Unreachable to prove at runtime and trivial to refuse here.
const QuestPredicate sSomeGate[] = { QP_WORLD_FLAG_SET(WORLD_FLAG_DEBUG_SMOKE) };
const RsDialogueOption sOptOneUngated[] = {
    { "Always", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "Sometimes", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, sSomeGate, 1 },
};
const RsDialogueRule sBadOneUngated[] = {
    { nullptr, 0, "text", sOptOneUngated, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// An option's own gate, validated exactly as a rule's is: a NULL list with a nonzero count, and an
// operand out of range. Two entries because they are two different messages at a NEW call site.
const RsDialogueOption sOptWhenNull[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, nullptr, 1 },
};
const RsDialogueRule sBadOptWhenNull[] = { { nullptr, 0, "text", sOptWhenNull, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT } };
const QuestPredicate sOptPredFlagRange[] = { QP_WORLD_FLAG_SET(999999) };
const RsDialogueOption sOptWhenRange[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "Maybe", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, sOptPredFlagRange, 1 },
};
const RsDialogueRule sBadOptWhenRange[] = {
    { nullptr, 0, "Pick one.", sOptWhenRange, 3, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// bad[50] and bad[51]. These two rows first pinned "a node carries no gate" and "a node carries no
// clause". Node groups and path-checked clauses made both legal, so the DEFINITIONS are unchanged
// and what each row exercises changed - so its label and the message it pins changed with it. The
// INDEX is kept, so no later row moves:
//   sGatedNodes      one gated node with nothing after it - a group with nowhere to fall through to
//   sMissingOfNodes  a clause on a node whose only way in (sUnreachableRules) is ungated
const RsDialogueNode sGatedNodes[] = {
    { sAlwaysGate, 1, "a gated node", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueNode sMissingOfNodes[] = {
    { nullptr, 0, "a node with a clause", nullptr, 0, QUEST_DEBUG_GIVER, RS_DLG_NO_NEXT },
};

// The WIDTH SWEEP (#96 P2). Four declared options, THREE of them ungated, so the screen presents 3
// or 4 - never 2. The body is far too wide for one row either way, so what this fixture pins is not
// that it is refused but WHICH COUNT the refusal names: the sweep starts at the smallest count the
// screen can reach, so the message says "a 3-option choice" on a screen that declares four. A check
// reading `optionCount` would have said 4, and would have measured a layout the player can also
// never see.
const RsDialogueOption sOptSweep[] = {
    { "A", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "B", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "C", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "D", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, sSomeGate, 1 },
};
const RsDialogueRule sBadSweepWidth[] = {
    { nullptr, 0, "This body is far too long to fit one line beside a three-way choice.", sOptSweep, 4,
      RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

// nodeCount out of range, and a nonzero count over a NULL array. The long node array is
// zero-initialised on purpose; its rows never reach screen validation, because the count is
// refused first.
const RsDialogueNode sManyNodes[RS_DIALOGUE_MAX_NODES + 1] = {};

// --- the tree follow-up refusals (#96) ------------------------------------------------------------

// A continue on a CHOICE: two options AND a `next` on the screen itself. The screen would have two
// kinds of exit, and the second would be dead data that looks live.
const RsDialogueRule sBadNextWithOptions[] = { { nullptr, 0, "text", sOkOptions, 2, RS_DLG_NO_MISSING, 0 } };
// A statement continuing to a node that does not exist - the row-that-stopped-early shape once more.
const RsDialogueRule sBadStatementNextRange[] = { { nullptr, 0, "text", nullptr, 0, RS_DLG_NO_MISSING, 0 } };

// A clause on a node with TWO ways in, one gated on the quest and one not. The arrival analysis keeps
// only what EVERY path guarantees, so the ungated way wins and the clause is refused: a player who
// came in through rule 1 would be told what they still need for a quest they may never have started.
const QuestPredicate sBadGateGiverInProgress[] = {
    QP_QUEST_STATUS_IS(QUEST_DEBUG_GIVER, QUEST_STATUS_IN_PROGRESS),
};
const RsDialogueRule sTwoWaysInRules[] = {
    { sBadGateGiverInProgress, 1, "the gated way in", nullptr, 0, RS_DLG_NO_MISSING, 0 },
    { nullptr, 0, "the ungated way in", nullptr, 0, RS_DLG_NO_MISSING, 0 },
};
const RsDialogueNode sTwoWaysInNodes[] = {
    { nullptr, 0, "Still needed:", nullptr, 0, QUEST_DEBUG_GIVER, RS_DLG_NO_NEXT },
};

// THE SOFT-LOCK, in its three shapes. A choice box cannot be dismissed without picking and Link cannot
// walk away from an open textbox, so a screen with no always-offered way out is a conversation the
// player can leave only by resetting the game. The first shipped cut of #96 would have registered
// the first of these.
const RsDialogueRule sLoopEntryRules[] = { { nullptr, 0, "text", nullptr, 0, RS_DLG_NO_MISSING, 0 } };
// 1. A menu whose every answer comes straight back to the menu - behind an entry that CAN be left, so
//    the trap is the menu itself and the refusal names the NODE. The more realistic shape: a player
//    walks into it happily and cannot walk out.
const RsDialogueOption sOptEnterOrLeave[] = {
    { "Enter", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Leave", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sLoopEntryWithExitRules[] = {
    { nullptr, 0, "text", sOptEnterOrLeave, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptLoopHere[] = {
    { "Again", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Once more", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
};
const RsDialogueNode sMenuLoopNodes[] = {
    { nullptr, 0, "Round we go.", sOptLoopHere, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
// 2. Two statements continuing into each other - no choice anywhere, and still no way out.
const RsDialogueNode sStatementLoopNodes[] = {
    { nullptr, 0, "Tick.", nullptr, 0, RS_DLG_NO_MISSING, 1 },
    { nullptr, 0, "Tock.", nullptr, 0, RS_DLG_NO_MISSING, 0 },
};
// 3. A menu whose only exit is GATED. It ends fine on a save where the flag is set, and traps
//    everyone else - which is why a gated exit does not count as a way out.
const RsDialogueOption sOptGatedExit[] = {
    { "Again", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Once more", RS_DLG_ACTION_NONE, 0, nullptr, 0 },
    { "Leave", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, sSomeGate, 1 },
};
const RsDialogueNode sGatedExitNodes[] = {
    { nullptr, 0, "Round we go.", sOptGatedExit, 3, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};

#define BAD_NPC_DEF(sym, rules, count)                                                                                 \
    const RsNpcDef sym = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "Bad", (rules), (count) }
// The same, for a definition that carries a node array.
#define BAD_TREE_DEF(sym, rules, ruleCount, nodes, nodeCount)                                                       \
    const RsNpcDef sym = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "Bad", (rules), (ruleCount), (nodes), (nodeCount) }

const RsNpcDef sBadIdRange = { NPC_MAX, QUEST_TIER_DEBUG, "bad", "Bad", sOkRules, 1 };
const RsNpcDef sBadTier = { NPC_DEBUG_GIVER, QUEST_TIER_PROD, "bad", "Bad", sOkRules, 1 };
const RsNpcDef sBadNameNull = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, nullptr, "Bad", sOkRules, 1 };
const RsNpcDef sBadNameSpace = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad name", "Bad", sOkRules, 1 };
const RsNpcDef sBadNamePercent = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad%name", "Bad", sOkRules, 1 };
const RsNpcDef sBadNameHash = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad#name", "Bad", sOkRules, 1 };
const RsNpcDef sBadDisplayNull = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", nullptr, sOkRules, 1 };
const RsNpcDef sBadDisplayQuote = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "a \"bad\" name", sOkRules, 1 };
const RsNpcDef sBadRuleCountZero = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "Bad", sOkRules, 0 };
const RsNpcDef sBadRuleCountHigh = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG,          "bad", "Bad",
                                     sManyRules,      RS_DIALOGUE_MAX_RULES + 1 };
const RsNpcDef sBadRulesNull = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "Bad", nullptr, 1 };

BAD_NPC_DEF(sDefWhenNull, sBadWhenNull, 1);
BAD_NPC_DEF(sDefPredKind, sBadPredKind, 1);
BAD_NPC_DEF(sDefPredStatus, sBadPredStatus, 1);
BAD_NPC_DEF(sDefPredPrereq, sBadPredPrereq, 1);
BAD_NPC_DEF(sDefPredFlag, sBadPredFlag, 1);
BAD_NPC_DEF(sDefTextNull, sBadTextNull, 1);
BAD_NPC_DEF(sDefTextHash, sBadTextHash, 1);
BAD_NPC_DEF(sDefTextPercent, sBadTextPercent, 1);
BAD_NPC_DEF(sDefTextCaret, sBadTextCaret, 1);
BAD_NPC_DEF(sDefTextQuote, sBadTextQuote, 1);
BAD_NPC_DEF(sDefTextEmpty, sBadTextEmpty, 1);
BAD_NPC_DEF(sDefOptionsNull, sBadOptionsNull, 1);
BAD_NPC_DEF(sDefOneOption, sBadOneOption, 1);
BAD_NPC_DEF(sDefOverCapOptions, sBadOverCapOptions, 1);
BAD_NPC_DEF(sDefThreeLong, sBadThreeLong, 1);
BAD_NPC_DEF(sDefThreeMultiline, sBadThreeMultiline, 1);
BAD_NPC_DEF(sDefLabelNull, sBadLabelNull, 1);
BAD_NPC_DEF(sDefLabelEmpty, sBadLabelEmpty, 1);
BAD_NPC_DEF(sDefLabelLines, sBadLabelLines, 1);
BAD_NPC_DEF(sDefReply, sBadReply, 1);
BAD_NPC_DEF(sDefActionKind, sBadActionKind, 1);
BAD_NPC_DEF(sDefActionQuest, sBadActionQuest, 1);
BAD_NPC_DEF(sDefActionFlagRange, sBadActionFlagRange, 1);
BAD_NPC_DEF(sDefActionFlagBand, sBadActionFlagBand, 1);
BAD_NPC_DEF(sDefLastConditional, sBadLastConditional, 1);
BAD_NPC_DEF(sDefLabelTooWide, sBadLabelWide, 1);
BAD_NPC_DEF(sDefMissingRange, sBadMissingRange, 1);
BAD_NPC_DEF(sDefMissingUngated, sBadMissingUngated, 1);
BAD_NPC_DEF(sDefMissingThree, sBadMissingThree, 1);
BAD_NPC_DEF(sDefTwoOptionLong, sBadTwoOptionLong, 1);
BAD_NPC_DEF(sDefTokenUnclosed, sBadTokenUnclosed, 1);
BAD_NPC_DEF(sDefTokenStray, sBadTokenStray, 1);
BAD_NPC_DEF(sDefTokenNoColon, sBadTokenNoColon, 1);
BAD_NPC_DEF(sDefTokenUnknown, sBadTokenUnknown, 1);
BAD_NPC_DEF(sDefTokenBadIndex, sBadTokenBadIndex, 1);
// A token in the DISPLAY NAME, which is prose no rule owns.
const RsNpcDef sBadDisplayToken = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "Debug: the {floor:} sweeper",
                                    sOkRules, 1 };
BAD_NPC_DEF(sDefTextKeyBody, sBadTextKeyBody, 1);
BAD_NPC_DEF(sDefTextKeyLabel, sBadTextKeyLabel, 1);
BAD_NPC_DEF(sDefTextKeyReply, sBadTextKeyReply, 1);
const RsNpcDef sDefTextKeyName = { NPC_DEBUG_GIVER, QUEST_TIER_DEBUG, "bad", "{text:debug.no_such_line}", sOkRules, 1 };

// The #96 definitions. The ones carrying nodes cannot go through BAD_NPC_DEF, which stops at
// `ruleCount` and leaves the node array value-initialised - so they are written out.
BAD_NPC_DEF(sDefNextRange, sBadNextRange, 1);
BAD_NPC_DEF(sDefOneUngated, sBadOneUngated, 1);
BAD_NPC_DEF(sDefOptWhenNull, sBadOptWhenNull, 1);
BAD_NPC_DEF(sDefOptWhenRange, sBadOptWhenRange, 1);
BAD_NPC_DEF(sDefSweepWidth, sBadSweepWidth, 1);
BAD_TREE_DEF(sDefNodeUnreachable, sUnreachableRules, 1, sUnreachableNodes, 2);
BAD_TREE_DEF(sDefNodeOrphanPair, sUnreachableRules, 1, sOrphanPairNodes, 2);
BAD_TREE_DEF(sDefNodeGroupRunsOffEnd, sUnreachableRules, 1, sGatedNodes, 1);
BAD_TREE_DEF(sDefNodeMissingOf, sUnreachableRules, 1, sMissingOfNodes, 1);
BAD_TREE_DEF(sDefNodeCountHigh, sOkRules, 1, sManyNodes, RS_DIALOGUE_MAX_NODES + 1);
BAD_TREE_DEF(sDefNodesNull, sOkRules, 1, nullptr, 1);
BAD_NPC_DEF(sDefNextWithOptions, sBadNextWithOptions, 1);
BAD_NPC_DEF(sDefStatementNextRange, sBadStatementNextRange, 1);
BAD_TREE_DEF(sDefTwoWaysIn, sTwoWaysInRules, 2, sTwoWaysInNodes, 1);
BAD_TREE_DEF(sDefMenuLoop, sLoopEntryWithExitRules, 1, sMenuLoopNodes, 1);
BAD_TREE_DEF(sDefStatementLoop, sLoopEntryRules, 1, sStatementLoopNodes, 2);
BAD_TREE_DEF(sDefGatedExit, sLoopEntryRules, 1, sGatedExitNodes, 1);

// #281: the rupee predicate's range, and the two new actions' operands.
const QuestPredicate sPredRupeesRange[] = { QP_RUPEES_AT_LEAST(-1) };
const RsDialogueRule sBadPredRupees[] = {
    { sPredRupeesRange, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptGiveQuestRange[] = {
    { "Yes", RS_DLG_ACTION_GIVE_ITEM, RS_DLG_ITEM(QUEST_MAX, 0), nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadGiveQuestRange[] = {
    { nullptr, 0, "text", sOptGiveQuestRange, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
// A DEBUG NPC handing over a PRODUCTION quest's item: the world-flag band rule, for a step.
const RsDialogueOption sOptGiveQuestBand[] = {
    { "Yes", RS_DLG_ACTION_GIVE_ITEM, RS_DLG_ITEM(QUEST_COOKS_ASSISTANT, 0), nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadGiveQuestBand[] = {
    { nullptr, 0, "text", sOptGiveQuestBand, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptChargeZero[] = {
    { "Yes", RS_DLG_ACTION_CHARGE_RUPEES, 0, nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadChargeZero[] = {
    { nullptr, 0, "text", sOptChargeZero, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
BAD_NPC_DEF(sDefPredRupees, sBadPredRupees, 1);
BAD_NPC_DEF(sDefGiveQuestRange, sBadGiveQuestRange, 1);
BAD_NPC_DEF(sDefGiveQuestBand, sBadGiveQuestBand, 1);
BAD_NPC_DEF(sDefChargeZero, sBadChargeZero, 1);
const RsDialogueOption sOptBuyPriceZero[] = {
    { "Yes", RS_DLG_ACTION_BUY_ITEM, RS_DLG_BUY(QUEST_DEBUG_GROCERIES, 0, 0), nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadBuyPriceZero[] = {
    { nullptr, 0, "text", sOptBuyPriceZero, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptBuyQuestBand[] = {
    { "Yes", RS_DLG_ACTION_BUY_ITEM, RS_DLG_BUY(QUEST_COOKS_ASSISTANT, 0, 5), nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadBuyQuestBand[] = {
    { nullptr, 0, "text", sOptBuyQuestBand, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
BAD_NPC_DEF(sDefBuyPriceZero, sBadBuyPriceZero, 1);
BAD_NPC_DEF(sDefBuyQuestBand, sBadBuyQuestBand, 1);
// #290: a label that fits a plain option row (184px) but not a SCROLLING one, which stops 10px short
// for the arrow's column. Fifteen W's are 180px in CustomMessage's table - over the 174 a scrolling
// row leaves a label, under 184.
const RsDialogueOption sOptScrollLabelWide[] = {
    { "WWWWWWWWWWWWWWW", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "B", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "C", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "D", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
    { "E", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadScrollLabelWide[] = {
    { nullptr, 0, "text", sOptScrollLabelWide, 5, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
BAD_NPC_DEF(sDefScrollLabelWide, sBadScrollLabelWide, 1);
// The opt-in journal notice (#281): on an action that can never earn one, and a value that is not the flag.
const RsDialogueOption sOptNoticeOnNone[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, nullptr, 0, RS_DLG_NOTICE },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadNoticeOnNone[] = {
    { nullptr, 0, "text", sOptNoticeOnNone, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptNoticeValue[] = {
    { "Yes", RS_DLG_ACTION_START_QUEST, QUEST_DEBUG_GIVER, nullptr, RS_DLG_NO_NEXT, nullptr, 0, 2 },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadNoticeValue[] = {
    { nullptr, 0, "text", sOptNoticeValue, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
BAD_NPC_DEF(sDefNoticeOnNone, sBadNoticeOnNone, 1);
BAD_NPC_DEF(sDefNoticeValue, sBadNoticeValue, 1);
// A speaker per screen (#281): out of range, and in range but never registered - the second is only
// asked once the registry is whole, which `npc badcheck` always is - on a screen and on a reply; and a
// reply speaker on an option with no reply. NPC_MAX - 1 is in the debug band and nothing registers it.
const RsDialogueRule sBadSpeakerRange[] = {
    { nullptr, 0, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT, RS_DLG_SPEAKER(NPC_MAX) },
};
const RsDialogueRule sBadSpeakerUnregistered[] = {
    { nullptr, 0, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT, RS_DLG_SPEAKER(NPC_MAX - 1) },
};
const RsDialogueOption sOptReplySpeakerUnregistered[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, "Fine.", RS_DLG_NO_NEXT, nullptr, 0, 0, RS_DLG_SPEAKER(NPC_MAX - 1) },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadReplySpeakerUnregistered[] = {
    { nullptr, 0, "text", sOptReplySpeakerUnregistered, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptReplySpeakerNoReply[] = {
    { "Yes", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT, nullptr, 0, 0, RS_DLG_SPEAKER(NPC_DEBUG_TWIN) },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadReplySpeakerNoReply[] = {
    { nullptr, 0, "text", sOptReplySpeakerNoReply, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
BAD_NPC_DEF(sDefSpeakerRange, sBadSpeakerRange, 1);
BAD_NPC_DEF(sDefSpeakerUnregistered, sBadSpeakerUnregistered, 1);
BAD_NPC_DEF(sDefReplySpeakerUnregistered, sBadReplySpeakerUnregistered, 1);
BAD_NPC_DEF(sDefReplySpeakerNoReply, sBadReplySpeakerNoReply, 1);
// #282: the dock predicate's state and the dock action's operation, each one past the end.
const QuestPredicate sPredBoatStateRange[] = { QP_BOAT_STATE_IS(RS_BOAT_KIND_SKIFF, RS_BOAT_DOCK_STATE_COUNT) };
const RsDialogueRule sBadPredBoatState[] = {
    { sPredBoatStateRange, 1, "text", nullptr, 0, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
const RsDialogueOption sOptBoatDockOp[] = {
    { "Yes", RS_DLG_ACTION_BOAT_DOCK, RS_DLG_DOCK(RS_BOAT_DOCK_OP_COUNT, RS_BOAT_KIND_SKIFF), nullptr, RS_DLG_NO_NEXT },
    { "No", RS_DLG_ACTION_NONE, 0, nullptr, RS_DLG_NO_NEXT },
};
const RsDialogueRule sBadBoatDockOp[] = {
    { nullptr, 0, "text", sOptBoatDockOp, 2, RS_DLG_NO_MISSING, RS_DLG_NO_NEXT },
};
BAD_NPC_DEF(sDefPredBoatState, sBadPredBoatState, 1);
BAD_NPC_DEF(sDefBoatDockOp, sBadBoatDockOp, 1);

struct BadEntry {
    const char* label;
    const RsNpcDef* def;
};

const BadEntry sBadDefs[] = {
    { "null_def", nullptr },
    { "id_out_of_range", &sBadIdRange },
    { "tier_mismatch", &sBadTier },
    { "name_null", &sBadNameNull },
    { "name_space", &sBadNameSpace },
    { "name_percent", &sBadNamePercent },
    { "name_hash", &sBadNameHash },
    { "display_null", &sBadDisplayNull },
    { "display_quote", &sBadDisplayQuote },
    { "rule_count_zero", &sBadRuleCountZero },
    { "rule_count_too_high", &sBadRuleCountHigh },
    { "rules_null", &sBadRulesNull },
    { "when_null_nonzero_count", &sDefWhenNull },
    { "predicate_unknown_kind", &sDefPredKind },
    { "predicate_status_id_range", &sDefPredStatus },
    { "predicate_prereqs_id_range", &sDefPredPrereq },
    { "predicate_flag_range", &sDefPredFlag },
    { "text_null", &sDefTextNull },
    { "text_hash", &sDefTextHash },
    { "text_percent", &sDefTextPercent },
    { "text_caret", &sDefTextCaret },
    { "text_quote", &sDefTextQuote },
    { "text_empty", &sDefTextEmpty },
    { "options_null_nonzero_count", &sDefOptionsNull },
    { "one_option", &sDefOneOption },
    { "over_option_cap", &sDefOverCapOptions },
    { "three_option_body_too_long", &sDefThreeLong },
    { "three_option_body_multiline", &sDefThreeMultiline },
    { "label_null", &sDefLabelNull },
    { "label_empty", &sDefLabelEmpty },
    { "label_multiline", &sDefLabelLines },
    { "reply_percent", &sDefReply },
    { "action_unknown_kind", &sDefActionKind },
    { "action_quest_id_range", &sDefActionQuest },
    { "action_flag_range", &sDefActionFlagRange },
    { "action_flag_other_band", &sDefActionFlagBand },
    { "last_rule_conditional", &sDefLastConditional },
    // APPENDED, never inserted: an acceptance run pins several of these by index.
    { "missing_of_range", &sDefMissingRange },
    { "missing_of_ungated", &sDefMissingUngated },
    { "missing_of_with_options", &sDefMissingThree },
    { "two_option_body_paginates", &sDefTwoOptionLong },
    // #59. Only ONE new entry: the body-too-long case already has a fixture
    // (`three_option_body_too_long`), which now exercises the renderer measurement that replaced the
    // character cap rather than the cap itself - a better test of the same slot, not a new one.
    { "label_too_wide", &sDefLabelTooWide },
    // #94, appended for the same reason every earlier group was: `bad[N]` indices above stay
    // verbatim. One row per way a `{floor:N}` token can be malformed, plus the displayName site.
    { "token_unclosed", &sDefTokenUnclosed },
    { "token_stray_close", &sDefTokenStray },
    { "token_missing_colon", &sDefTokenNoColon },
    { "token_unknown", &sDefTokenUnknown },
    { "token_bad_index", &sDefTokenBadIndex },
    { "token_in_display_name", &sBadDisplayToken },
    // #96, appended for the reason every earlier group was: `bad[N]` indices above stay verbatim.
    // Grouped by what they exercise, not in validator order - the checks moved as the tree grew.
    { "node_count_too_high", &sDefNodeCountHigh },
    { "nodes_null_nonzero_count", &sDefNodesNull },
    { "node_gated_group_runs_off_end", &sDefNodeGroupRunsOffEnd },
    { "node_missing_of_ungated_path", &sDefNodeMissingOf },
    { "option_next_no_node", &sDefNextRange },
    { "option_when_null_nonzero_count", &sDefOptWhenNull },
    { "option_when_operand_range", &sDefOptWhenRange },
    { "one_ungated_option", &sDefOneUngated },
    { "width_sweep_degraded_count", &sDefSweepWidth },
    { "node_unreachable", &sDefNodeUnreachable },
    { "node_reachable_only_from_orphan", &sDefNodeOrphanPair },
    // The #96 follow-ups, appended: statement continues, clauses on nodes, and the soft-lock.
    { "screen_next_with_options", &sDefNextWithOptions },
    { "statement_next_no_node", &sDefStatementNextRange },
    { "node_missing_of_one_ungated_way_in", &sDefTwoWaysIn },
    { "cannot_end_menu_loop", &sDefMenuLoop },
    { "cannot_end_statement_loop", &sDefStatementLoop },
    { "cannot_end_only_exit_gated", &sDefGatedExit },
    // #281, appended: the rupee predicate and the two new actions.
    { "predicate_rupees_range", &sDefPredRupees },
    { "action_give_item_quest_range", &sDefGiveQuestRange },
    { "action_give_item_other_band", &sDefGiveQuestBand },
    { "action_charge_rupees_zero", &sDefChargeZero },
    { "action_buy_item_price_zero", &sDefBuyPriceZero },
    { "action_buy_item_other_band", &sDefBuyQuestBand },
    // The opt-in journal notice, appended.
    { "notice_on_action_without_one", &sDefNoticeOnNone },
    { "notice_value_not_flag", &sDefNoticeValue },
    // #290, appended.
    { "scroll_label_too_wide_for_arrow", &sDefScrollLabelWide },
    // A speaker per screen (#281), appended.
    { "speaker_out_of_range", &sDefSpeakerRange },
    { "speaker_unregistered", &sDefSpeakerUnregistered },
    { "reply_speaker_unregistered", &sDefReplySpeakerUnregistered },
    { "reply_speaker_without_reply", &sDefReplySpeakerNoReply },
    // Boat docks (#282), appended.
    { "predicate_boat_state_range", &sDefPredBoatState },
    { "action_boat_dock_op_range", &sDefBoatDockOp },
    { "text_key_body", &sDefTextKeyBody },
    { "text_key_label", &sDefTextKeyLabel },
    { "text_key_reply", &sDefTextKeyReply },
    { "text_key_name", &sDefTextKeyName },
};

// RsNpc_Register is idempotent for the same pointer, which is what makes a ShipInit "*" re-run safe.
void RegisterDebugNpcs() {
    RsNpc_Register(&sGiver);
    RsNpc_Register(&sThree);
    RsNpc_Register(&sFour);
    RsNpc_Register(&sTwin);
    RsNpc_Register(&sFloor);
    RsNpc_Register(&sTree);
    RsNpc_Register(&sPage);
    RsNpc_Register(&sQuestMenu);
    RsNpc_Register(&sShop);
    RsNpc_Register(&sScrollNpc);
    RsNpc_Register(&sMemoryNpc);
    RsNpc_Register(&sSpeakerA);
    RsNpc_Register(&sSpeakerB);
    RsNpc_Register(&sSpeakerAbsent);
    RsNpc_Register(&sTrader);
}

RegisterShipInitFunc debugNpcsInitFunc(RegisterDebugNpcs);

} // namespace

// Read by NpcConsole.cpp's `badcheck`, which lives next to the rest of the console surface rather
// than here.
int32_t RsNpcDebug_BadDefCount() {
    return (int32_t)(sizeof(sBadDefs) / sizeof(sBadDefs[0]));
}

const char* RsNpcDebug_BadDefLabel(int32_t index) {
    if (index < 0 || index >= RsNpcDebug_BadDefCount()) {
        return "?";
    }
    return sBadDefs[index].label;
}

const RsNpcDef* RsNpcDebug_BadDef(int32_t index) {
    if (index < 0 || index >= RsNpcDebug_BadDefCount()) {
        return nullptr;
    }
    return sBadDefs[index].def;
}

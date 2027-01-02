#include "Quest.h"

#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <spdlog/spdlog.h>

#include "QuestJournal.h"
#include "WorldFlagIds.h"
#include "soh/Enhancements/rs/boats/RsBoatFit.h"
#include "soh/Enhancements/rs/items/RsItems.h"
#include "soh/Enhancements/rs/prefs/FloorText.h"
#include "soh/Enhancements/rs/text/TextFile.h"
#include "soh/Enhancements/worldstate/WorldFlags.h"

// Rupees_ChangeBy is C; the same include shape debugconsole.cpp and AgentTest.cpp use.
extern "C" {
#include <z64.h>
#include "functions.h"
#include "variables.h"
#include "macros.h"
}

// --- registry ---------------------------------------------------------------------------------
//
// Pointers to file-scope definitions, indexed by QuestId. A zero-initialised POD array, so there
// is no static-initialisation-order hazard with the RegisterShipInitFunc objects that call
// Quest_Register - and registration itself never touches the store, so it does not matter whether
// it runs before or after SaveManager::InitFile zeroes the entries.
static std::array<const QuestDef*, QUEST_MAX> sDefs = {};

static void Shout(const char* op, int32_t questId, const char* what) {
    SPDLOG_ERROR("Quest: {} quest {}: {}", op, questId, what);
}

// Tokens (name, stepNames) - console/marker words, not prose. '#' is refused here as well as '%'
// so ONE rule holds across a whole definition: '#' appears only inside well-formed markup.
static bool TokenIsClean(const char* s) {
    if (s == nullptr) {
        return false;
    }
    for (const char* p = s; *p != '\0'; p++) {
        // '%' is refused because the ImGui console hands a handler's output to vsnprintf as the
        // FORMAT string (ConsoleWindow::Append); a stray '%' would read off the stack. '"' is
        // refused because every line both sinks print is key="value".
        if (*p == '%' || *p == '#' || *p == '"' || *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            return false;
        }
    }
    return true;
}

// A step LABEL is player-facing prose, and it is the one string in a QuestDef that can land on
// EITHER surface: a dialogue rule's missing-steps clause renders it through CustomMessageManager,
// and a journal line may yet. So it takes the union of both rulebooks - the journal's markup
// characters ('#', '%', '"'), the textbox's control characters ('^' box break, '&' line break, and
// '%' again as the colour escape) and anything unprintable. Spaces are the whole point of a label,
// so unlike TokenIsClean they are allowed.
static bool LabelIsClean(const char* s) {
    if (s == nullptr) {
        return false;
    }
    for (const char* p = s; *p != '\0'; p++) {
        if (*p == '%' || *p == '#' || *p == '"' || *p == '^' || *p == '&' || *p == '\n' || *p == '\r' || *p == '\t') {
            return false;
        }
    }
    return true;
}

// A step's PICKUP TEXT is a whole textbox (sturdy-bassoon#99), so it takes dialogue's rulebook rather
// than a label's: '&' is the author's line break and is allowed, while '#', '%', '"', '^' and the
// control characters are refused for the reasons NpcDialogue.cpp gives for replies. Unlike a label it
// may not be EMPTY - a NULL entry is how a step asks for the template, and "" would be a blank box.
static bool PickupTextIsClean(const char* s) {
    if (s == nullptr || *s == '\0') {
        return false;
    }
    for (const char* p = s; *p != '\0'; p++) {
        if (*p == '%' || *p == '#' || *p == '"' || *p == '^' || *p == '\n' || *p == '\r' || *p == '\t') {
            return false;
        }
    }
    return true;
}

// Writes the reason into the CALLER'S buffer and returns false, so validation composes as
// `if (!Problem(...)) return false;`. Caller-supplied, matching Quest_Describe and
// QuestPredicate_Describe: a file-static buffer would be clobbered by a second call in the same
// expression - exactly what a probe printing several definitions' problems on one line does - and
// it would print plausible-looking wrong text rather than failing visibly.
//
// The message NEVER echoes the offending string. It reports kind and byte offset, so a '%' or a
// '"' inside a bad definition cannot reach a console sink by way of its own error message.
static bool Problem(char* buf, size_t len, const char* fmt, ...) {
    if (buf != nullptr && len > 0) {
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(buf, len, fmt, args);
        va_end(args);
    }
    return false;
}

// Points `*text` at what its `{text:key}` tokens say (#170), so every check after this one reads the words a
// player will. Refuses a key no text file has, by name.
static bool ResolveKeys(char* buf, size_t len, const char* what, int32_t index, const char** text, std::string* hold) {
    std::string problem;
    if (RsTextFile_ResolveInPlace(text, hold, &problem)) {
        return true;
    }
    if (index >= 0) {
        return Problem(buf, len, "%s[%d]: %s", what, index, problem.c_str());
    }
    return Problem(buf, len, "%s: %s", what, problem.c_str());
}

static bool CheckMarkup(char* buf, size_t len, const char* what, int32_t index, const char* text) {
    std::string hold;
    if (!ResolveKeys(buf, len, what, index, &text, &hold)) {
        return false;
    }
    const QuestMarkupResult result = QuestMarkup_Validate(text);
    if (result.error == QUEST_MARKUP_OK) {
        return true;
    }
    if (index >= 0) {
        return Problem(buf, len, "%s[%d]: markup %s at offset %d", what, index,
                       QuestMarkup_ErrorName(result.error), result.pos);
    }
    return Problem(buf, len, "%s: markup %s at offset %d", what, QuestMarkup_ErrorName(result.error), result.pos);
}

// Operand range checks for one predicate. Registered-ness is DELIBERATELY not checked: nothing
// defines the order in which two quests register, so "is quest 50 registered yet" is not a
// question this gate can answer. Only ranges, which are order-independent. AllStepsSet handles an
// unregistered id quietly at evaluation time (QuestPredicate.h).
static bool CheckPredicate(char* buf, size_t len, const char* what, int32_t index, const QuestPredicate& p,
                           bool inRequirements = false) {
    switch (p.kind) {
        case QUEST_PRED_ALWAYS:
            break;
        case QUEST_PRED_QUEST_STATUS_IS:
            if (!QUEST_ID_IS_VALID(p.a)) {
                return Problem(buf, len, "%s[%d]: QuestStatusIs quest id %d out of range", what, index, p.a);
            }
            if (p.b < 0 || p.b >= QUEST_STATUS_COUNT) {
                return Problem(buf, len, "%s[%d]: QuestStatusIs status %d out of range", what, index, p.b);
            }
            break;
        case QUEST_PRED_QUEST_STEP_SET:
            if (!QUEST_ID_IS_VALID(p.a)) {
                return Problem(buf, len, "%s[%d]: QuestStepSet quest id %d out of range", what, index, p.a);
            }
            if (p.b < 0 || p.b >= QUEST_STEP_MAX) {
                return Problem(buf, len, "%s[%d]: QuestStepSet step %d out of range", what, index, p.b);
            }
            break;
        case QUEST_PRED_WORLD_FLAG_SET:
            if (p.a < 0 || p.a >= WORLD_FLAG_MAX) {
                return Problem(buf, len, "%s[%d]: WorldFlagSet flag %d out of range", what, index, p.a);
            }
            break;
        case QUEST_PRED_ALL_STEPS_SET:
            if (!QUEST_ID_IS_VALID(p.a)) {
                return Problem(buf, len, "%s[%d]: AllStepsSet quest id %d out of range", what, index, p.a);
            }
            break;
        case QUEST_PRED_QUEST_PREREQS_MET:
            if (!QUEST_ID_IS_VALID(p.a)) {
                return Problem(buf, len, "%s[%d]: QuestPrereqsMet quest id %d out of range", what, index, p.a);
            }
            // A requirement that asks about a quest's requirements is unbounded recursion - directly
            // for a self-reference, through a cycle for two quests. Evaluation happens on the
            // console's behalf (Quest_Describe, the journal builder, `npc dump`), so it would be a
            // stack overflow on a typed command rather than an assert. Banning it on THIS side is
            // enough to make a cycle impossible, which is why journal `when` lists and NPC dialogue
            // rules may use the word freely.
            if (inRequirements) {
                return Problem(buf, len, "%s[%d]: QuestPrereqsMet may not appear in a quest's own requirements", what,
                               index);
            }
            break;
        case QUEST_PRED_BOAT_OWNED:
        case QUEST_PRED_BOAT_TIER_AT_LEAST:
        case QUEST_PRED_BOAT_STATE_IS:
            if (!RsBoatFit_PredicateOperandsValid(p.kind, p.a, p.b)) {
                return Problem(buf, len, "%s[%d]: boat predicate operands %d, %d out of range", what, index, p.a, p.b);
            }
            break;
        case QUEST_PRED_RUPEES_AT_LEAST:
            if (p.a < 0 || p.a > QUEST_RUPEE_AMOUNT_MAX) {
                return Problem(buf, len, "%s[%d]: RupeesAtLeast amount %d out of range", what, index, p.a);
            }
            break;
        case QUEST_PRED_ITEM_COUNT_AT_LEAST:
            if (!RsItems_PredicateOperandsValid(p.a, p.b)) {
                return Problem(buf, len, "%s[%d]: ItemCountAtLeast item %d count %d out of range", what, index, p.a,
                               p.b);
            }
            break;
        default:
            return Problem(buf, len, "%s[%d]: unknown predicate kind %d", what, index, static_cast<int>(p.kind));
    }
    return true;
}

static bool ValidateBlock(char* buf, size_t len, const QuestDef* def, int32_t b) {
    const QuestJournalBlock& block = def->journal[b];
    char what[40];
    if (block.whenCount < 0 || (block.whenCount > 0 && block.when == nullptr)) {
        return Problem(buf, len, "journal[%d]: `when` is NULL with a nonzero count", b);
    }
    std::snprintf(what, sizeof(what), "journal[%d].when", b);
    for (int32_t i = 0; i < block.whenCount; i++) {
        if (!CheckPredicate(buf, len, what, i, block.when[i])) {
            return false;
        }
    }
    if (block.itemCount < 0 || (block.itemCount > 0 && block.items == nullptr)) {
        return Problem(buf, len, "journal[%d]: `items` is NULL with a nonzero count", b);
    }
    switch (block.kind) {
        case QUEST_BLOCK_PARAGRAPH:
            if (block.text == nullptr) {
                return Problem(buf, len, "journal[%d]: a paragraph needs text", b);
            }
            if (block.itemCount != 0) {
                return Problem(buf, len, "journal[%d]: a paragraph must not carry checklist items", b);
            }
            break;
        case QUEST_BLOCK_CHECKLIST:
            if (block.itemCount < 1) {
                return Problem(buf, len, "journal[%d]: a checklist needs at least one item", b);
            }
            break;
        default:
            return Problem(buf, len, "journal[%d]: unknown block kind %d", b, static_cast<int>(block.kind));
    }
    // A checklist lead-in may legitimately be NULL (QuestJournalDef.h), so only a present string
    // is swept. A paragraph's text was proven non-NULL just above.
    if (block.text != nullptr) {
        std::snprintf(what, sizeof(what), "journal[%d].text", b);
        if (!CheckMarkup(buf, len, what, -1, block.text)) {
            return false;
        }
    }
    std::snprintf(what, sizeof(what), "journal[%d].item", b);
    for (int32_t i = 0; i < block.itemCount; i++) {
        const QuestJournalItem& item = block.items[i];
        if (item.text == nullptr) {
            return Problem(buf, len, "%s[%d]: text is NULL", what, i);
        }
        if (!CheckMarkup(buf, len, what, i, item.text)) {
            return false;
        }
        // -1 means "never struck through". Anything else must name a real step of THIS quest, or
        // the row would silently never strike - the failure a checklist exists to make visible.
        if (item.step < -1 || item.step >= def->stepCount) {
            return Problem(buf, len, "%s[%d]: step %d outside [-1, %d)", what, i, item.step, def->stepCount);
        }
    }
    return true;
}

// True when the definition is clean; otherwise writes the reason into `buf` and returns false.
static bool ValidateDef(const QuestDef* def, char* buf, size_t len) {
    if (def == nullptr) {
        return Problem(buf, len, "NULL definition");
    }
    if (!QUEST_ID_IS_VALID(def->id)) {
        return Problem(buf, len, "id %d out of range", def->id);
    }
    if (def->tier != QUEST_ID_TIER(def->id)) {
        return Problem(buf, len, "tier does not match the id's band");
    }
    if (!TokenIsClean(def->name)) {
        return Problem(buf, len, "name is NULL, or carries whitespace, percent, hash or quote");
    }
    if (def->title == nullptr) {
        return Problem(buf, len, "title is NULL");
    }
    if (!CheckMarkup(buf, len, "title", -1, def->title)) {
        return false;
    }
    if (def->stepCount < 1 || def->stepCount > QUEST_STEP_MAX) {
        return Problem(buf, len, "stepCount %d outside [1, %d]", def->stepCount, QUEST_STEP_MAX);
    }
    if (def->stepNames != nullptr) {
        for (int32_t i = 0; i < def->stepCount; i++) {
            if (!TokenIsClean(def->stepNames[i])) {
                return Problem(buf, len, "stepNames[%d] is NULL, or carries whitespace, percent, hash or quote", i);
            }
        }
    }
    if (def->stepLabels != nullptr) {
        for (int32_t i = 0; i < def->stepCount; i++) {
            const char* label = def->stepLabels[i];
            std::string hold;
            if (!ResolveKeys(buf, len, "stepLabels", i, &label, &hold)) {
                return false;
            }
            if (!LabelIsClean(label)) {
                return Problem(buf, len, "stepLabels[%d] is NULL, or carries percent, hash, quote, caret, ampersand "
                                         "or a control character",
                               i);
            }
            // A label is player-facing prose, so it may name a storey - and if it does, it does it
            // with a token (#94). Checked here rather than in LabelIsClean because a token has an
            // OFFSET and a kind to report, which a bool cannot carry.
            const RsFloorTokenResult token = RsFloorText_Validate(label);
            if (token.error != RS_FLOOR_TOKEN_OK) {
                return Problem(buf, len, "stepLabels[%d]: floor token %s at offset %d", i,
                               RsFloorText_ErrorName(token.error), token.pos);
            }
        }
    }
    if (def->stepPickupTexts != nullptr) {
        for (int32_t i = 0; i < def->stepCount; i++) {
            const char* text = def->stepPickupTexts[i];
            if (text == nullptr) {
                continue; // this step says the template - the per-entry fallback is the feature (#99)
            }
            std::string hold;
            if (!ResolveKeys(buf, len, "stepPickupTexts", i, &text, &hold)) {
                return false;
            }
            if (!PickupTextIsClean(text)) {
                return Problem(buf, len,
                               "stepPickupTexts[%d] is empty, or carries percent, hash, quote, caret or a control "
                               "character",
                               i);
            }
            const RsFloorTokenResult token = RsFloorText_Validate(text);
            if (token.error != RS_FLOOR_TOKEN_OK) {
                return Problem(buf, len, "stepPickupTexts[%d]: floor token %s at offset %d", i,
                               RsFloorText_ErrorName(token.error), token.pos);
            }
        }
    }
    if (def->requirementCount < 0 || (def->requirementCount > 0 && def->requirements == nullptr)) {
        return Problem(buf, len, "requirements list is NULL with a nonzero count");
    }
    for (int32_t i = 0; i < def->requirementCount; i++) {
        if (!CheckPredicate(buf, len, "req", i, def->requirements[i], /*inRequirements=*/true)) {
            return false;
        }
    }
    if (def->hintCount < 0 || (def->hintCount > 0 && def->hints == nullptr)) {
        return Problem(buf, len, "hints list is NULL with a nonzero count");
    }
    for (int32_t i = 0; i < def->hintCount; i++) {
        if (def->hints[i] == nullptr) {
            return Problem(buf, len, "hint[%d] is NULL", i);
        }
        if (!CheckMarkup(buf, len, "hint", i, def->hints[i])) {
            return false;
        }
    }
    if (def->rewardCount < 0 || (def->rewardCount > 0 && def->rewards == nullptr)) {
        return Problem(buf, len, "rewards list is NULL with a nonzero count");
    }
    for (int32_t i = 0; i < def->rewardCount; i++) {
        const QuestReward& r = def->rewards[i];
        switch (r.kind) {
            case QUEST_REWARD_WORLD_FLAG:
                if (r.a < 0 || r.a >= WORLD_FLAG_MAX) {
                    return Problem(buf, len, "reward[%d]: world flag %d is outside the store", i, r.a);
                }
                if ((WORLD_FLAG_IS_DEBUG(r.a) != 0) != (def->tier == QUEST_TIER_DEBUG)) {
                    return Problem(buf, len, "reward[%d]: world flag %d is in the other tier's band", i, r.a);
                }
                // A placement band's flags are handed out by the grid tool's export, one per placement
                // (#232): a quest setting one would light or open someone else's prop.
                if (WORLD_FLAG_IS_PLACEMENT(r.a)) {
                    return Problem(buf, len, "reward[%d]: world flag %d is in a placement band", i, r.a);
                }
                break;
            case QUEST_REWARD_RUPEES:
                if (r.a < -32768 || r.a > 32767 || r.a == 0) {
                    return Problem(buf, len, "reward[%d]: rupee amount %d is zero or outside s16", i, r.a);
                }
                break;
            case QUEST_REWARD_BOAT_UPGRADE:
                if (RsBoatFit_Upgrade(r.a) == nullptr) {
                    return Problem(buf, len, "reward[%d]: boat upgrade %d does not exist", i, r.a);
                }
                break;
            case QUEST_REWARD_ITEMS:
                if (!RsItems_PackedValid(r.a)) {
                    return Problem(buf, len, "reward[%d]: items %d name no item, or a count outside 1..its cap", i,
                                   r.a);
                }
                break;
            case QUEST_REWARD_KEY_ITEM:
                if (RsKeyItems_Def(r.a) == nullptr) {
                    return Problem(buf, len, "reward[%d]: key item %d does not exist", i, r.a);
                }
                // The world-flag reward's rule, for its reason: `quest debugwipe` clears only the debug band.
                if ((RsKeyItems_IsDebug(r.a) != 0) != (def->tier == QUEST_TIER_DEBUG)) {
                    return Problem(buf, len, "reward[%d]: key item %d is in the other tier's band", i, r.a);
                }
                break;
            default:
                return Problem(buf, len, "reward[%d]: unknown kind %d", i, static_cast<int>(r.kind));
        }
    }
    if (def->journalCount < 0 || (def->journalCount > 0 && def->journal == nullptr)) {
        return Problem(buf, len, "journal list is NULL with a nonzero count");
    }
    for (int32_t b = 0; b < def->journalCount; b++) {
        if (!ValidateBlock(buf, len, def, b)) {
            return false;
        }
    }
    return true;
}

// The same gate, with no assert and no log, so a console probe can prove a definition WOULD be
// refused without tripping the Debug assert that Quest_Register deliberately keeps (the same
// check-then-write rule the Quest_Check* family follows). Returns 0 when clean.
extern "C" int32_t Quest_DefProblem(const QuestDef* def, char* buf, size_t len) {
    if (buf != nullptr && len > 0) {
        buf[0] = '\0';
    }
    return ValidateDef(def, buf, len) ? 0 : 1;
}

extern "C" int32_t Quest_Register(const QuestDef* def) {
    char problem[192];
    if (!ValidateDef(def, problem, sizeof(problem))) {
        SPDLOG_ERROR("Quest: register quest {} ({}): {}", def != nullptr ? def->id : -1,
                     (def != nullptr && def->name != nullptr) ? def->name : "<null>", problem);
        assert(false && "quest definition failed validation");
        return QUEST_ERR_BAD_DEF;
    }
    const QuestDef* existing = sDefs[def->id];
    if (existing == def) {
        return QUEST_OK; // ShipInit re-run; already ours
    }
    if (existing != nullptr) {
        SPDLOG_ERROR("Quest: register quest {} ({}): id already owned by '{}'", def->id, def->name, existing->name);
        assert(false && "duplicate quest id");
        return QUEST_ERR_DUPLICATE;
    }
    sDefs[def->id] = def;
    SPDLOG_INFO("Quest: registered {} '{}' tier={} steps={} ordered={} requirements={} rewards={}", def->id,
                def->name, Quest_TierName(def->tier), def->stepCount, def->ordered ? 1 : 0, def->requirementCount,
                def->rewardCount);
    return QUEST_OK;
}

extern "C" const QuestDef* Quest_GetDef(int32_t questId) {
    if (!QUEST_ID_IS_VALID(questId)) {
        return nullptr;
    }
    return sDefs[questId];
}

extern "C" int32_t Quest_IsRegistered(int32_t questId) {
    return Quest_GetDef(questId) != nullptr;
}

extern "C" int32_t Quest_RegisteredCount(void) {
    int32_t count = 0;
    for (const QuestDef* def : sDefs) {
        if (def != nullptr) {
            count++;
        }
    }
    return count;
}

// Resolves an id to its definition, shouting (bug class) if it has none. Returns the QuestResult
// through `result` so callers can hand it straight back.
static const QuestDef* Resolve(const char* op, int32_t questId, int32_t* result) {
    if (!QUEST_ID_IS_VALID(questId)) {
        *result = QUEST_ERR_INVALID_ID;
        Shout(op, questId, "id out of range");
        assert(false && "quest id out of range");
        return nullptr;
    }
    const QuestDef* def = sDefs[questId];
    if (def == nullptr) {
        *result = QUEST_ERR_NOT_REGISTERED;
        Shout(op, questId, "no definition registered");
        assert(false && "quest not registered");
        return nullptr;
    }
    *result = QUEST_OK;
    return def;
}

// --- read half ----------------------------------------------------------------------------------

extern "C" int32_t Quest_GetStatus(int32_t questId) {
    int32_t rc;
    return Resolve("get status", questId, &rc) ? QuestStore_GetStatus(questId) : QUEST_STATUS_NOT_STARTED;
}

extern "C" uint32_t Quest_GetStepMask(int32_t questId) {
    int32_t rc;
    return Resolve("get steps", questId, &rc) ? QuestStore_GetStepMask(questId) : 0u;
}

extern "C" int32_t Quest_IsStepSet(int32_t questId, int32_t step) {
    int32_t rc;
    const QuestDef* def = Resolve("is step set", questId, &rc);
    if (def == nullptr) {
        return 0;
    }
    if (step < 0 || step >= def->stepCount) {
        Shout("is step set", questId, "step outside the definition's stepCount");
        assert(false && "quest step outside stepCount");
        return 0;
    }
    return QuestStore_IsStepSet(questId, step);
}

static bool AllStepsSet(const QuestDef* def) {
    const uint32_t all = Quest_AllStepsMask(def->stepCount);
    return (QuestStore_GetStepMask(def->id) & all) == all;
}

extern "C" int32_t Quest_AllStepsSet(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("all steps set", questId, &rc);
    return def != nullptr && AllStepsSet(def);
}

static bool PrereqsMet(const QuestDef* def) {
    for (int32_t i = 0; i < def->requirementCount; i++) {
        if (!QuestPredicate_Eval(&def->requirements[i])) {
            return false;
        }
    }
    return def->prereqFn == nullptr || def->prereqFn() != 0;
}

extern "C" int32_t Quest_PrereqsMet(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("prereqs met", questId, &rc);
    return def != nullptr && PrereqsMet(def);
}

extern "C" int32_t Quest_PrereqsMetQuiet(int32_t questId) {
    if (!QUEST_ID_IS_VALID(questId)) {
        return 0;
    }
    const QuestDef* def = sDefs[questId];
    return def != nullptr && PrereqsMet(def);
}

extern "C" int32_t Quest_IsAvailable(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("is available", questId, &rc);
    return def != nullptr && QuestStore_GetStatus(questId) == QUEST_STATUS_NOT_STARTED && PrereqsMet(def);
}

// The Check* family: the same lookups, but a bad id / unregistered id / bad step is answered with
// its code and NO assert, so a console can pre-validate on a Debug build.
static const QuestDef* Peek(int32_t questId, int32_t* result) {
    if (!QUEST_ID_IS_VALID(questId)) {
        *result = QUEST_ERR_INVALID_ID;
        return nullptr;
    }
    const QuestDef* def = sDefs[questId];
    *result = def ? QUEST_OK : QUEST_ERR_NOT_REGISTERED;
    return def;
}

static int32_t CheckStart(const QuestDef* def) {
    if (QuestStore_GetStatus(def->id) != QUEST_STATUS_NOT_STARTED) {
        return QUEST_ERR_WRONG_STATUS;
    }
    return PrereqsMet(def) ? QUEST_OK : QUEST_ERR_PREREQ_UNMET;
}

// D2, set: step N on an ordered quest needs bits [0, N) all set. Clear: no bit above N may be set.
// Both are expressed through Quest_AllStepsMask so no shift-by-32 exists for step 31.
static int32_t CheckSetStep(const QuestDef* def, int32_t step) {
    if (step < 0 || step >= def->stepCount) {
        return QUEST_ERR_INVALID_STEP;
    }
    if (QuestStore_GetStatus(def->id) == QUEST_STATUS_COMPLETE) {
        return QUEST_ERR_WRONG_STATUS;
    }
    if (def->ordered) {
        const uint32_t below = Quest_AllStepsMask(step);
        if ((QuestStore_GetStepMask(def->id) & below) != below) {
            return QUEST_ERR_ORDER_VIOLATION;
        }
    }
    return QUEST_OK;
}

static int32_t CheckClearStep(const QuestDef* def, int32_t step) {
    if (step < 0 || step >= def->stepCount) {
        return QUEST_ERR_INVALID_STEP;
    }
    if (QuestStore_GetStatus(def->id) == QUEST_STATUS_COMPLETE) {
        return QUEST_ERR_WRONG_STATUS;
    }
    if (def->ordered) {
        const uint32_t upToAndIncluding = Quest_AllStepsMask(step + 1);
        if ((QuestStore_GetStepMask(def->id) & ~upToAndIncluding) != 0) {
            return QUEST_ERR_ORDER_VIOLATION;
        }
    }
    return QUEST_OK;
}

static int32_t CheckComplete(const QuestDef* def) {
    const int32_t status = QuestStore_GetStatus(def->id);
    if (status == QUEST_STATUS_COMPLETE) {
        return QUEST_ALREADY_COMPLETE;
    }
    if (status != QUEST_STATUS_IN_PROGRESS) {
        return QUEST_ERR_WRONG_STATUS;
    }
    return AllStepsSet(def) ? QUEST_OK : QUEST_ERR_STEPS_INCOMPLETE;
}

extern "C" int32_t Quest_CheckStart(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Peek(questId, &rc);
    return def ? CheckStart(def) : rc;
}

extern "C" int32_t Quest_CheckSetStep(int32_t questId, int32_t step) {
    int32_t rc;
    const QuestDef* def = Peek(questId, &rc);
    return def ? CheckSetStep(def, step) : rc;
}

extern "C" int32_t Quest_CheckClearStep(int32_t questId, int32_t step) {
    int32_t rc;
    const QuestDef* def = Peek(questId, &rc);
    return def ? CheckClearStep(def, step) : rc;
}

extern "C" int32_t Quest_CheckComplete(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Peek(questId, &rc);
    return def ? CheckComplete(def) : rc;
}

// --- write half ---------------------------------------------------------------------------------

static bool IsBugClass(int32_t result) {
    switch (result) {
        case QUEST_ERR_ORDER_VIOLATION:
        case QUEST_ERR_INVALID_ID:
        case QUEST_ERR_NOT_REGISTERED:
        case QUEST_ERR_INVALID_STEP:
        case QUEST_ERR_BAD_DEF:
        case QUEST_ERR_DUPLICATE:
            return true;
        default:
            return false;
    }
}

// Every refused write passes through here: bug class shouts and asserts, outcome class is quiet.
static int32_t Refuse(const char* op, const QuestDef* def, int32_t step, int32_t result) {
    if (IsBugClass(result)) {
        SPDLOG_ERROR("Quest: {} refused on quest {} ({}) step {}: {} (steps=0x{:08X} status={})", op, def->id,
                     def->name, step, Quest_ResultName(result), QuestStore_GetStepMask(def->id),
                     Quest_StatusName(QuestStore_GetStatus(def->id)));
        assert(false && "quest write refused (bug class - see log)");
    } else {
        SPDLOG_DEBUG("Quest: {} on quest {} ({}) -> {}", op, def->id, def->name, Quest_ResultName(result));
    }
    return result;
}

extern "C" int32_t Quest_Start(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("start", questId, &rc);
    if (def == nullptr) {
        return rc;
    }
    rc = CheckStart(def);
    if (rc != QUEST_OK) {
        return Refuse("start", def, -1, rc);
    }
    QuestStore_SetStatus(questId, QUEST_STATUS_IN_PROGRESS);
    SPDLOG_INFO("Quest: started {} ({})", questId, def->name);
    return QUEST_OK;
}

extern "C" int32_t Quest_SetStep(int32_t questId, int32_t step) {
    int32_t rc;
    const QuestDef* def = Resolve("set step", questId, &rc);
    if (def == nullptr) {
        return rc;
    }
    rc = CheckSetStep(def, step);
    if (rc != QUEST_OK) {
        return Refuse("set step", def, step, rc);
    }
    QuestStore_SetStep(questId, step);
    SPDLOG_INFO("Quest: {} ({}) step {} set -> 0x{:08X}", questId, def->name, step, QuestStore_GetStepMask(questId));
    return QUEST_OK;
}

extern "C" int32_t Quest_ClearStep(int32_t questId, int32_t step) {
    int32_t rc;
    const QuestDef* def = Resolve("clear step", questId, &rc);
    if (def == nullptr) {
        return rc;
    }
    rc = CheckClearStep(def, step);
    if (rc != QUEST_OK) {
        return Refuse("clear step", def, step, rc);
    }
    QuestStore_ClearStep(questId, step);
    SPDLOG_INFO("Quest: {} ({}) step {} cleared -> 0x{:08X}", questId, def->name, step,
                QuestStore_GetStepMask(questId));
    return QUEST_OK;
}

static void DispatchReward(const QuestDef* def, const QuestReward& reward, int32_t index) {
    switch (reward.kind) {
        case QUEST_REWARD_WORLD_FLAG:
            Flags_SetWorldFlag(reward.a);
            SPDLOG_INFO("Quest: {} ({}) reward[{}] world flag {} set", def->id, def->name, index, reward.a);
            break;
        case QUEST_REWARD_RUPEES:
            // s16 range was checked at registration. In play this feeds gSaveContext.rupeeAccumulator,
            // which Interface_Update drains one per frame into rupees (wallet-capped); with no
            // PlayState it adds directly.
            Rupees_ChangeBy(static_cast<s16>(reward.a));
            SPDLOG_INFO("Quest: {} ({}) reward[{}] rupees {:+d}", def->id, def->name, index, reward.a);
            break;
        case QUEST_REWARD_BOAT_UPGRADE: {
            // Free, whatever its unlock, requirements and costs say. A refusal (a fit onto a boat the player does
            // not own yet: list the boat's own upgrade first) is logged and marked, never fatal.
            const int32_t result = RsBoatFit_Grant(reward.a);
            if (result == RS_BOAT_FIT_OK || result == RS_BOAT_FIT_ALREADY) {
                SPDLOG_INFO("Quest: {} ({}) reward[{}] boat upgrade {} -> {}", def->id, def->name, index,
                            RsBoatFit_Upgrade(reward.a)->name, RsBoatFit_ResultName(result));
            } else {
                SPDLOG_ERROR("Quest: {} ({}) reward[{}] boat upgrade {} refused: {}", def->id, def->name, index,
                             RsBoatFit_Upgrade(reward.a)->name, RsBoatFit_ResultName(result));
            }
            break;
        }
        case QUEST_REWARD_ITEMS: {
            const int32_t item = RS_ITEMS_GET_ITEM(reward.a);
            const int32_t added = RsItems_GainClamped(item, RS_ITEMS_GET_COUNT(reward.a), 1, RS_ITEMS_SRC_REWARD);
            SPDLOG_INFO("Quest: {} ({}) reward[{}] {} x{} ({} added)", def->id, def->name, index,
                        RsItems_Def(item)->token, RS_ITEMS_GET_COUNT(reward.a), added);
            break;
        }
        case QUEST_REWARD_KEY_ITEM: {
            // Already held is not a failure: a key item is never lost, and the reward's point is that Link has it.
            const int32_t result = RsKeyItems_Grant(reward.a, 1, RS_ITEMS_SRC_REWARD);
            SPDLOG_INFO("Quest: {} ({}) reward[{}] key item {} -> {}", def->id, def->name, index,
                        RsKeyItems_Def(reward.a)->token, RsItems_ResultName(result));
            break;
        }
        default:
            // Unreachable after ValidateDef; kept loud rather than silently skipped.
            SPDLOG_ERROR("Quest: {} ({}) reward[{}] has unknown kind {}", def->id, def->name, index,
                         static_cast<int>(reward.kind));
            assert(false && "unknown quest reward kind");
            break;
    }
}

// D12. The ONLY path to COMPLETE. Status is written first, so a re-entrant call - the same frame,
// or after a save/load that restored COMPLETE - returns QUEST_ALREADY_COMPLETE before any reward
// is looked at. Rewards then dispatch in list order, then the optional callback.
static int32_t CompleteInternal(const QuestDef* def, const char* op) {
    if (QuestStore_GetStatus(def->id) == QUEST_STATUS_COMPLETE) {
        return Refuse(op, def, -1, QUEST_ALREADY_COMPLETE);
    }
    QuestStore_SetStatus(def->id, QUEST_STATUS_COMPLETE);
    SPDLOG_INFO("Quest: {} ({}) COMPLETE via {}; dispatching {} reward(s)", def->id, def->name, op,
                def->rewardCount);
    for (int32_t i = 0; i < def->rewardCount; i++) {
        DispatchReward(def, def->rewards[i], i);
    }
    if (def->onComplete != nullptr) {
        def->onComplete(def->id);
    }
    return QUEST_OK;
}

extern "C" int32_t Quest_Complete(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("complete", questId, &rc);
    if (def == nullptr) {
        return rc;
    }
    rc = CheckComplete(def);
    if (rc != QUEST_OK) {
        return Refuse("complete", def, -1, rc);
    }
    return CompleteInternal(def, "complete");
}

extern "C" int32_t Quest_ForceComplete(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("force complete", questId, &rc);
    if (def == nullptr) {
        return rc;
    }
    if (QuestStore_GetStatus(questId) == QUEST_STATUS_COMPLETE) {
        return Refuse("force complete", def, -1, QUEST_ALREADY_COMPLETE);
    }
    QuestStore_SetStepMask(questId, Quest_AllStepsMask(def->stepCount));
    return CompleteInternal(def, "force");
}

extern "C" int32_t Quest_Reset(int32_t questId) {
    int32_t rc;
    const QuestDef* def = Resolve("reset", questId, &rc);
    if (def == nullptr) {
        return rc;
    }
    QuestStore_Reset(questId);
    SPDLOG_INFO("Quest: {} ({}) reset", questId, def->name);
    return QUEST_OK;
}

extern "C" void Quest_DebugWipe(int32_t* questsWiped, int32_t* flagsCleared) {
    int32_t quests = 0;
    for (int32_t id = QUEST_ID_DEBUG_FIRST; id < QUEST_MAX; id++) {
        if (QuestStore_GetStatus(id) != QUEST_STATUS_NOT_STARTED || QuestStore_GetStepMask(id) != 0) {
            quests++;
        }
        QuestStore_Reset(id);
    }
    int32_t flags = 0;
    for (int32_t flag = WORLD_FLAG_DEBUG_FIRST; flag < WORLD_FLAG_MAX; flag++) {
        if (Flags_GetWorldFlag(flag)) {
            flags++;
            Flags_UnsetWorldFlag(flag);
        }
    }
    SPDLOG_INFO("Quest: debugwipe cleared {} quest entries in [{}, {}) and {} world flags in [{}, {})", quests,
                QUEST_ID_DEBUG_FIRST, QUEST_MAX, flags, WORLD_FLAG_DEBUG_FIRST, WORLD_FLAG_MAX);
    if (questsWiped) {
        *questsWiped = quests;
    }
    if (flagsCleared) {
        *flagsCleared = flags;
    }
}

// --- rendering ----------------------------------------------------------------------------------

// The one place the label fallback chain lives (D26). QUIET on every bad input - it is called by a
// dialogue renderer while a textbox is opening and by an item actor at pickup, neither of which may
// assert, and a step whose label is missing must READ as something rather than vanish.
extern "C" const char* Quest_StepLabel(int32_t questId, int32_t step) {
    const QuestDef* def = Quest_GetDef(questId); // NULL for invalid OR unregistered; never asserts
    if (def == nullptr || step < 0 || step >= def->stepCount) {
        return "something";
    }
    if (def->stepLabels != nullptr && def->stepLabels[step] != nullptr) {
        return def->stepLabels[step];
    }
    if (def->stepNames != nullptr && def->stepNames[step] != nullptr) {
        return def->stepNames[step]; // a token, and it will look like one - see QuestDef.h
    }
    return "something";
}

extern "C" const char* Quest_StepPickupText(int32_t questId, int32_t step) {
    const QuestDef* def = Quest_GetDef(questId); // NULL for invalid OR unregistered; never asserts
    if (def == nullptr || step < 0 || step >= def->stepCount || def->stepPickupTexts == nullptr) {
        return nullptr;
    }
    return def->stepPickupTexts[step];
}

extern "C" const char* Quest_PickupSourceName(int32_t questId, int32_t step) {
    return Quest_StepPickupText(questId, step) != nullptr ? "authored" : "template";
}

// The sentence every item said before #99, kept as the fallback. Written around the step LABEL, so
// the three items of one quest still say three different things with nothing authored.
static const char* const kPickupTemplateHead = "You found ";
static const char* const kPickupTemplateTail = ".&The quest journal will&remember it.";

std::string Quest_ComposePickupText(int32_t questId, int32_t step) {
    const QuestDef* def = Quest_GetDef(questId);
    if (def == nullptr || step < 0 || step >= def->stepCount) {
        return "<no quest " + std::to_string(questId) + " step " + std::to_string(step) + ">";
    }
    const char* authored = Quest_StepPickupText(questId, step);
    if (authored != nullptr) {
        return RsFloorText_Compose(authored);
    }
    // Expanded as a whole, not label-first: a label may carry a token too (#94), and composing the
    // finished sentence is what RsText_SetDirectCopy did for this line before it moved here.
    return RsFloorText_Compose(std::string(kPickupTemplateHead) + Quest_StepLabel(questId, step) +
                               kPickupTemplateTail);
}

extern "C" const char* Quest_ResultName(int32_t result) {
    switch (result) {
        case QUEST_OK:
            return "ok";
        case QUEST_ALREADY_COMPLETE:
            return "already_complete";
        case QUEST_ERR_PREREQ_UNMET:
            return "prereq_unmet";
        case QUEST_ERR_WRONG_STATUS:
            return "wrong_status";
        case QUEST_ERR_STEPS_INCOMPLETE:
            return "steps_incomplete";
        case QUEST_ERR_ORDER_VIOLATION:
            return "order_violation";
        case QUEST_ERR_INVALID_ID:
            return "invalid_id";
        case QUEST_ERR_NOT_REGISTERED:
            return "not_registered";
        case QUEST_ERR_INVALID_STEP:
            return "invalid_step";
        case QUEST_ERR_BAD_DEF:
            return "bad_def";
        case QUEST_ERR_DUPLICATE:
            return "duplicate";
        case QUEST_ERR_CANNOT_AFFORD:
            return "cannot_afford";
        case QUEST_ERR_CANNOT_CARRY:
            return "cannot_carry";
        case QUEST_ERR_NOT_ENOUGH_ITEMS:
            return "not_enough_items";
        case QUEST_ERR_ALREADY_HELD:
            return "already_held";
        default:
            return "<bad result>";
    }
}

extern "C" const char* Quest_StatusName(int32_t status) {
    switch (status) {
        case QUEST_STATUS_NOT_STARTED:
            return "not_started";
        case QUEST_STATUS_IN_PROGRESS:
            return "in_progress";
        case QUEST_STATUS_COMPLETE:
            return "complete";
        default:
            return "<bad status>";
    }
}

extern "C" const char* Quest_TierName(int32_t tier) {
    switch (tier) {
        case QUEST_TIER_PROD:
            return "prod";
        case QUEST_TIER_DEBUG:
            return "debug";
        default:
            return "<bad tier>";
    }
}

extern "C" const char* Quest_NoticeKindName(int32_t kind) {
    switch (kind) {
        case QUEST_NOTICE_UPDATED:
            return "updated";
        case QUEST_NOTICE_STARTED:
            return "started";
        case QUEST_NOTICE_COMPLETE:
            return "complete";
        default:
            return "?";
    }
}

extern "C" int32_t Quest_RupeesAfterPending(void) {
    return gSaveContext.rupees + gSaveContext.rupeeAccumulator;
}

extern "C" int32_t Quest_CheckChargeRupees(int32_t amount) {
    if (amount <= 0 || amount > QUEST_RUPEE_AMOUNT_MAX) {
        return QUEST_ERR_BAD_DEF;
    }
    // Checked against what Link will hold once the HUD has counted, so a second purchase a frame after
    // the first cannot spend the same rupees.
    return Quest_RupeesAfterPending() < amount ? QUEST_ERR_CANNOT_AFFORD : QUEST_OK;
}

extern "C" int32_t Quest_ChargeRupees(int32_t amount) {
    const int32_t check = Quest_CheckChargeRupees(amount);
    if (check != QUEST_OK) {
        return check;
    }
    Rupees_ChangeBy(static_cast<s16>(-amount));
    return QUEST_OK;
}

extern "C" int32_t Quest_PayRupees(int32_t amount) {
    if (amount <= 0 || amount > QUEST_RUPEE_AMOUNT_MAX) {
        return QUEST_ERR_BAD_DEF;
    }
    Rupees_ChangeBy(static_cast<s16>(amount));
    return QUEST_OK;
}

// The title as a player reads it in a textbox. Its markup spans are dropped rather than coloured: a
// notice is a system line, and the journal is where emphasis lives. '&' and '^' are line and box
// breaks in a textbox and plain text in the journal, so a title carrying one is read as a space here
// rather than breaking the box in half.
static std::string PlainTitle(const QuestDef* def) {
    std::vector<QuestRun> runs;
    QuestMarkup_Parse(def->title, &runs); // registration proved it parses; the runs come back expanded
    std::string out;
    for (const QuestRun& run : runs) {
        out += run.text;
    }
    for (char& c : out) {
        if (c == '&' || c == '^') {
            c = ' ';
        }
    }
    return out;
}

std::string Quest_ComposeJournalNotice(int32_t questId, int32_t kind) {
    const QuestDef* def = Quest_GetDef(questId);
    if (def == nullptr || kind < 0 || kind >= QUEST_NOTICE_KIND_COUNT) {
        return "<no quest " + std::to_string(questId) + " notice " + std::to_string(kind) + ">";
    }
    const char* head = kind == QUEST_NOTICE_COMPLETE  ? "Quest complete: "
                       : kind == QUEST_NOTICE_STARTED ? "New quest: "
                                                      : "Quest updated: ";
    return std::string(head) + PlainTitle(def) + "&Your quest journal has been updated.";
}

extern "C" const char* Quest_RewardKindName(int32_t kind) {
    switch (kind) {
        case QUEST_REWARD_WORLD_FLAG:
            return "world_flag";
        case QUEST_REWARD_RUPEES:
            return "rupees";
        case QUEST_REWARD_BOAT_UPGRADE:
            return "boat_upgrade";
        case QUEST_REWARD_ITEMS:
            return "items";
        case QUEST_REWARD_KEY_ITEM:
            return "key_item";
        default:
            return "<bad kind>";
    }
}

extern "C" void Quest_Describe(int32_t questId, char* buf, size_t len) {
    if (buf == nullptr || len == 0) {
        return;
    }
    if (!QUEST_ID_IS_VALID(questId)) {
        std::snprintf(buf, len, "id=%d invalid=1", questId);
        return;
    }
    const QuestDef* def = sDefs[questId];
    const int32_t status = QuestStore_GetStatus(questId);
    const uint32_t mask = QuestStore_GetStepMask(questId);
    if (def == nullptr) {
        std::snprintf(buf, len, "id=%d name=- registered=0 tier=%s status=%s steps=0x%08X", questId,
                      Quest_TierName(QUEST_ID_TIER(questId)), Quest_StatusName(status), mask);
        return;
    }
    const bool met = PrereqsMet(def);
    std::snprintf(buf, len, "id=%d name=%s tier=%s status=%s steps=0x%08X/%d ordered=%d available=%d prereqs=%s",
                  questId, def->name, Quest_TierName(def->tier), Quest_StatusName(status), mask, def->stepCount,
                  def->ordered ? 1 : 0, (status == QUEST_STATUS_NOT_STARTED && met) ? 1 : 0, met ? "met" : "unmet");
}

// Text files (sturdy-bassoon#170). See TextFile.h.
#include "TextFile.h"

#include "TextNames.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/resource/archive/ArchiveManager.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/rs/dialogue/NpcDialogue.h"
#include "soh/Enhancements/rs/dialogue/NpcIds.h"
#include "soh/Enhancements/rs/interactions/Interaction.h"
#include "soh/Enhancements/rs/prefs/FloorText.h"
#include "soh/Enhancements/rs/quest/Quest.h"
#include "soh/Enhancements/rs/quest/QuestDef.h"
#include "soh/Notification/Notification.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include <z64.h>
#include "variables.h"
extern PlayState* gPlayState;
}

namespace fs = std::filesystem;

namespace {

const char kShippedGlob[] = "rs/text/*.json";
const char kSwapFolder[] = "text-swap";
const char kBuiltIn[] = "built-in";
const char kOpen[] = "{text:";
constexpr size_t kOpenLen = sizeof(kOpen) - 1;
// How deep a value may name another: a line, a phrase in it, a name in that. A key that names itself is
// what runs past it.
constexpr int32_t kMaxDepth = 4;

struct Entry {
    std::string value;
    std::string file;
    bool swapped = false;
    bool builtIn = false; // from a table in the code (TextNames.h); no file has this key
};
using Table = std::map<std::string, Entry>;

// What is in force, and the shipped half of it, which a reload starts from.
Table sTable;
Table sShipped;
Table sBuiltIn; // every built-in name as its table has it
bool sShippedRead = false;
int32_t sShippedFiles = 0;
std::string sShippedProblem;

int32_t sSwapFiles = 0;
RsTextSwapState sSwapState = RS_TEXT_SWAP_NONE;
std::string sSwapProblem;

// A reason as it is printed: inside `problem="..."` on one line of a log, and through a console that reads
// its output as a format string. nlohmann quotes the file's own bytes at the reader, so nothing is assumed.
std::string Printable(std::string s) {
    for (char& c : s) {
        if (c == '"') {
            c = '\'';
        } else if (c == '%' || (c >= 0 && c < ' ')) {
            c = ' ';
        }
    }
    return s;
}

bool WordIsClean(const std::string& word) {
    return !word.empty() && std::all_of(word.begin(), word.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

bool KeyIsClean(const std::string& key) {
    size_t at = 0;
    while (true) {
        const size_t dot = key.find('.', at);
        if (!WordIsClean(key.substr(at, dot == std::string::npos ? dot : dot - at))) {
            return false;
        }
        if (dot == std::string::npos) {
            return true;
        }
        at = dot + 1;
    }
}

// --- reading a file -----------------------------------------------------------------------------

bool Flatten(const nlohmann::json& node, const std::string& path, const std::string& file, Table* out,
             std::string* problem) {
    for (const auto& [word, value] : node.items()) {
        if (!word.empty() && word[0] == '_') {
            continue; // a note
        }
        const std::string key = path.empty() ? word : path + "." + word;
        if (!WordIsClean(word)) {
            *problem = Printable(file + ": key '" + key + "' has a word outside a-z, 0-9 and _");
            return false;
        }
        if (value.is_object()) {
            if (!Flatten(value, key, file, out, problem)) {
                return false;
            }
            continue;
        }
        if (!value.is_string()) {
            *problem = file + ": '" + key + "' is neither text nor a group";
            return false;
        }
        const auto [found, fresh] = out->emplace(key, Entry{ value.get<std::string>(), file });
        if (!fresh) {
            *problem = file + ": '" + key + "' is already in " + found->second.file;
            return false;
        }
    }
    return true;
}

// Adds one file's keys to `*out`, or says what is wrong with it and adds none.
bool ReadFile(const std::string& body, const std::string& file, Table* out, std::string* problem) {
    // nlohmann keeps the last of two equal keys in one object without a word, so the repeat is caught here.
    std::vector<std::set<std::string>> open;
    std::string repeated;
    const auto watch = [&](int, nlohmann::json::parse_event_t event, nlohmann::json& parsed) {
        if (event == nlohmann::json::parse_event_t::object_start) {
            open.emplace_back();
        } else if (event == nlohmann::json::parse_event_t::object_end) {
            open.pop_back();
        } else if (event == nlohmann::json::parse_event_t::key) {
            const std::string word = parsed.get<std::string>();
            if (!open.back().insert(word).second && repeated.empty()) {
                repeated = word;
            }
        }
        return true;
    };
    nlohmann::json root;
    try {
        root = nlohmann::json::parse(body, watch);
    } catch (const nlohmann::json::exception& e) {
        *problem = Printable(file + ": " + e.what());
        return false;
    }
    if (!repeated.empty()) {
        *problem = Printable(file + ": '" + repeated + "' is written twice in one group");
        return false;
    }
    if (!root.is_object()) {
        *problem = file + ": the file is not one { } group";
        return false;
    }
    Table read = *out;
    if (!Flatten(root, "", file, &read, problem)) {
        return false;
    }
    out->swap(read);
    return true;
}

// The shipped layer, once. A file that will not read is left out and reported, and the definitions naming
// its keys are then refused at registration, which is where a missing line has to be loud.
void EnsureShipped() {
    if (sShippedRead) {
        return;
    }
    sShippedRead = true;
    auto archives = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager();
    auto listing = archives->ListFiles(kShippedGlob); // held: it is a shared_ptr to the vector
    std::vector<std::string> paths(listing->begin(), listing->end());
    std::sort(paths.begin(), paths.end());
    for (const std::string& path : paths) {
        auto file = archives->LoadFile(path);
        std::string problem;
        if (file == nullptr || file->Buffer == nullptr) {
            problem = path + ": could not be read";
        } else {
            ReadFile(std::string(file->Buffer->begin() + file->BufferOffset, file->Buffer->end()), path, &sShipped,
                     &problem);
        }
        if (!problem.empty()) {
            SPDLOG_ERROR("RsTextFile: {}", problem);
            if (sShippedProblem.empty()) {
                sShippedProblem = problem;
            }
            continue;
        }
        sShippedFiles++;
    }
    const size_t written = sShipped.size();
    for (const RsTextName& name : RsTextNames_All()) {
        if (!KeyIsClean(name.key)) {
            SPDLOG_ERROR("RsTextFile: '{}' cannot be a text key, so that name cannot be swapped", name.key);
            continue;
        }
        sBuiltIn.emplace(name.key, Entry{ name.value, kBuiltIn, false, true });
    }
    sShipped.insert(sBuiltIn.begin(), sBuiltIn.end()); // a shipped file's own wins
    sTable = sShipped;
    SPDLOG_INFO("RsTextFile: {} keys from {} shipped files, {} built-in names", written, sShippedFiles,
                sShipped.size() - written);
}

// Every *.json directly in the swap folder, in name order. True with nothing read when there is no folder.
bool ReadSwap(Table* out, int32_t* files, std::string* problem) {
    std::error_code ec;
    const fs::path folder = Ship::Context::GetPathRelativeToAppDirectory(kSwapFolder);
    if (!fs::is_directory(folder, ec)) {
        return true;
    }
    std::vector<fs::path> paths;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code ignored;
        if (it->path().extension() == ".json" && it->is_regular_file(ignored)) {
            paths.push_back(it->path());
        }
    }
    if (ec) {
        *problem = std::string(kSwapFolder) + ": the folder could not be listed";
        return false;
    }
    std::sort(paths.begin(), paths.end());
    for (const fs::path& path : paths) {
        const std::u8string name = path.filename().u8string(); // .string() throws on a name the code page lacks
        const std::string shown = Printable(std::string(kSwapFolder) + "/" + std::string(name.begin(), name.end()));
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            *problem = shown + ": could not be read";
            return false;
        }
        const std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!ReadFile(body, shown, out, problem)) {
            return false;
        }
        (*files)++;
    }
    return true;
}

// --- resolving ----------------------------------------------------------------------------------

// Appends `text` to `*out` with its keys replaced. `*pos` is where the failing token opens in THIS string,
// so at the outermost call it is an offset into what the author wrote.
bool ResolveInto(const std::string& text, int32_t depth, std::string* out, std::string* problem, int32_t* pos) {
    size_t at = 0;
    while (true) {
        const size_t open = text.find(kOpen, at);
        if (open == std::string::npos) {
            out->append(text, at, std::string::npos);
            return true;
        }
        *pos = static_cast<int32_t>(open);
        out->append(text, at, open - at);
        const size_t close = text.find('}', open);
        const std::string key =
            close == std::string::npos ? "" : text.substr(open + kOpenLen, close - open - kOpenLen);
        if (!KeyIsClean(key)) {
            *problem = "a {text:key} token is unclosed, or its key has a word outside a-z, 0-9 and _";
            return false;
        }
        const auto found = sTable.find(key);
        if (found == sTable.end()) {
            *problem = "text key '" + key + "' is not in any text file";
            return false;
        }
        if (depth >= kMaxDepth) {
            *problem = "text key '" + key + "' is more than " + std::to_string(kMaxDepth) +
                       " keys deep; does it name itself?";
            return false;
        }
        int32_t inner = 0; // an offset inside the file's text, which the key already locates
        if (!ResolveInto(found->second.value, depth + 1, out, problem, &inner)) {
            return false;
        }
        at = close + 1;
    }
}

// --- the swap -----------------------------------------------------------------------------------

// Every registered definition against the text in force, by the gates registration asks, and every built-in name.
bool EveryDefinitionHolds(std::string* problem) {
    char why[192];
    for (int32_t id = 0; id < QUEST_MAX; id++) {
        const QuestDef* def = Quest_GetDef(id);
        if (def != nullptr && Quest_DefProblem(def, why, sizeof(why)) != 0) {
            *problem = std::string("quest ") + def->name + ": " + why;
            return false;
        }
    }
    for (int32_t id = 0; id < NPC_MAX; id++) {
        const RsNpcDef* def = RsNpc_GetDef(id);
        if (def != nullptr && RsNpc_DefProblem(def, why, sizeof(why)) != 0) {
            *problem = std::string("npc ") + def->name + ": " + why;
            return false;
        }
    }
    for (int32_t n = 0; n < RsInteraction_RegisteredCount(); n++) {
        const RsInteractionDef* def = RsInteraction_DefAt(n);
        if (def != nullptr && RsInteraction_DefProblem(def, why, sizeof(why)) != 0) {
            *problem = std::string("interaction ") + def->name + ": " + why;
            return false;
        }
    }
    return RsTextNames_Hold(problem);
}

// Whether every definition holds with `candidate` in force, which it then is; otherwise the table is as it was.
// Tried in place, because the gates read the table through the same lookup a textbox does. Nothing draws in
// between: this runs on the game thread, outside any frame's text.
bool TryTable(Table candidate, std::string* problem) {
    sTable.swap(candidate);
    if (EveryDefinitionHolds(problem)) {
        return true;
    }
    sTable.swap(candidate);
    return false;
}

// A gate names the slot in the code it refused (`npc cook: rule[4]: ...`), which says nothing to someone who has
// only the JSON. This finds the swap's own line: of the swap's keys in order, the one that turns a passing table
// into a refused one. Halving, so a full translation costs about ten checks. Leaves sTable as it was.
std::string BlameKey(const Table& swap) {
    // A key only the swap has changes nothing by itself, but another line may name it: always in.
    Table base = sShipped;
    std::vector<const Table::value_type*> replaced;
    for (const auto& item : swap) {
        if (sShipped.count(item.first) == 0) {
            base.insert(item);
        } else {
            replaced.push_back(&item);
        }
    }
    const Table inForce = sTable;
    size_t holds = 0; // this many of `replaced` pass
    size_t fails = replaced.size(); // and this many do not
    while (fails - holds > 1) {
        const size_t middle = holds + (fails - holds) / 2;
        Table candidate = base;
        for (size_t i = 0; i < middle; i++) {
            candidate[replaced[i]->first] = replaced[i]->second;
        }
        std::string ignored;
        (TryTable(std::move(candidate), &ignored) ? holds : fails) = middle;
    }
    sTable = inForce;
    return fails == 0 ? "" : replaced[fails - 1]->second.file + ": '" + replaced[fails - 1]->first + "': ";
}

bool ApplySwap(std::string* problem) {
    Table swap;
    int32_t files = 0;
    if (!ReadSwap(&swap, &files, problem)) {
        return false;
    }
    if (swap.empty()) { // what registration has already passed
        sTable = sShipped;
        sSwapFiles = files;
        return true;
    }
    Table candidate = sShipped;
    for (auto& [key, entry] : swap) {
        entry.swapped = true;
        candidate[key] = entry;
    }
    if (!TryTable(std::move(candidate), problem)) {
        *problem = BlameKey(swap) + *problem;
        return false;
    }
    sSwapFiles = files;
    return true;
}

// Nothing registers a built-in name, so a shipped file's replacement for one is checked here. A bad one is taken out
// and the table's own name stands: left in, it would be drawn, and would fail every swap after it.
void DropBadShippedNames() {
    EnsureShipped();
    std::string problem;
    std::string key;
    while (!RsTextNames_Hold(&problem, &key)) {
        SPDLOG_ERROR("RsTextFile: {}; the built-in name is used", problem);
        if (sShippedProblem.empty()) {
            sShippedProblem = problem;
        }
        const auto own = sBuiltIn.find(key);
        if (own == sBuiltIn.end() || sShipped[key].builtIn) {
            return; // the table's own name is what is wrong: there is nothing to go back to
        }
        sShipped[key] = own->second;
        sTable = sShipped;
    }
}

// A refusal at launch, held until the player can read it.
std::string sLaunchNotice;

void OnFrameTextFile() {
    // Once, on the first frame: every definition has registered by then, and no order is defined among
    // their ShipInit functions before it.
    static bool applied = false;
    if (!applied) {
        applied = true;
        DropBadShippedNames();
        RsTextFile_Reload(&sLaunchNotice);
    }
    // A player's own file, so they are told where they will see it: in the game and two seconds into a scene.
    // Sent from the first frame it is gone before anything draws, because a notice ages by real time and the
    // first load takes longer than it lasts.
    if (!sLaunchNotice.empty() && GameInteractor::IsSaveLoaded(true) && gPlayState->state.frames > 40) {
        Notification::Emit({ .prefix = kSwapFolder,
                             .message = "not used: " + sLaunchNotice,
                             .messageColor = ImVec4(1.0f, 0.45f, 0.4f, 1.0f),
                             .remainingTime = 12.0f });
        sLaunchNotice.clear();
    }
}

void RegisterTextFile() {
    COND_HOOK(OnGameFrameUpdate, true, OnFrameTextFile);
}

RegisterShipInitFunc textFileInitFunc(RegisterTextFile);

} // namespace

bool RsTextFile_Resolve(const char* text, std::string* out, std::string* problem, int32_t* pos) {
    std::string built;
    std::string why;
    int32_t at = 0;
    bool ok = true;
    if (text != nullptr && std::strstr(text, kOpen) == nullptr) {
        built = text; // the usual case, and it never touches an archive
    } else if (text != nullptr) {
        EnsureShipped();
        ok = ResolveInto(text, 0, &built, &why, &at);
    }
    if (!ok) {
        built.clear();
    }
    if (out != nullptr) {
        *out = std::move(built);
    }
    if (problem != nullptr) {
        *problem = std::move(why);
    }
    if (pos != nullptr) {
        *pos = ok ? 0 : at;
    }
    return ok;
}

bool RsTextFile_ResolveInPlace(const char** text, std::string* hold, std::string* problem) {
    if (*text == nullptr || std::strstr(*text, kOpen) == nullptr) {
        return true;
    }
    if (!RsTextFile_Resolve(*text, hold, problem)) {
        return false;
    }
    *text = hold->c_str();
    return true;
}

std::string RsTextFile_RawName(const std::string& key, const std::string& builtIn) {
    EnsureShipped();
    const auto found = sTable.find(key);
    // The caller's own over the table's copy of it: a dungeon's layout can be replaced by a live file.
    return found == sTable.end() || found->second.builtIn ? builtIn : found->second.value;
}

bool RsTextFile_Changes(const std::string& key, const std::string& builtIn) {
    EnsureShipped();
    const auto found = sTable.find(key);
    return (found != sTable.end() && !found->second.builtIn) || builtIn.find(kOpen) != std::string::npos;
}

std::string RsTextFile_Name(const std::string& key, const std::string& builtIn) {
    return RsFloorText_Compose(RsTextFile_RawName(key, builtIn));
}

bool RsTextFile_Reload(std::string* problem) {
    EnsureShipped();
    std::string why;
    if (!ApplySwap(&why)) {
        SPDLOG_ERROR("RsTextFile: swap refused: {}", why);
        sSwapState = RS_TEXT_SWAP_REFUSED;
        sSwapProblem = why;
        if (problem != nullptr) {
            *problem = why;
        }
        return false;
    }
    sSwapState = sSwapFiles > 0 ? RS_TEXT_SWAP_ON : RS_TEXT_SWAP_NONE;
    sSwapProblem.clear();
    const RsTextFileStatus status = RsTextFile_Status();
    SPDLOG_INFO("RsTextFile: swap files={} swapped={} added={}", status.swapFiles, status.swapped, status.added);
    return true;
}

RsTextFileStatus RsTextFile_Status() {
    EnsureShipped();
    RsTextFileStatus status = {};
    status.keys = static_cast<int32_t>(sTable.size());
    status.files = sShippedFiles;
    status.swapFiles = sSwapFiles;
    status.swap = sSwapState;
    status.problem = !sSwapProblem.empty() ? sSwapProblem : sShippedProblem;
    for (const auto& [key, entry] : sTable) {
        status.builtIn += entry.builtIn ? 1 : 0;
        if (entry.swapped) {
            (sShipped.count(key) != 0 ? status.swapped : status.added)++;
        }
    }
    return status;
}

std::vector<RsTextFileEntry> RsTextFile_List(const std::string& prefix) {
    EnsureShipped();
    std::vector<RsTextFileEntry> entries;
    for (auto it = sTable.lower_bound(prefix); it != sTable.end() && it->first.compare(0, prefix.size(), prefix) == 0;
         ++it) {
        entries.push_back({ it->first, it->second.value, it->second.file, it->second.swapped });
    }
    return entries;
}

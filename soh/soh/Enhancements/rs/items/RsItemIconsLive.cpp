// RsItemIconsLive.cpp - RS item icons changed while the game runs (sturdy-bassoon#366). RsItemIconsLive.h says how.

#include "RsItemIconsLive.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

#include <fast/resource/type/Texture.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>

#include "RsItems.h"
#include "soh/Enhancements/agenttest/AgentTest.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" void Gfx_TextureCacheDelete(const uint8_t* addr);

namespace fs = std::filesystem;

namespace {

constexpr size_t kBytes = RS_ITEM_ICON_W * RS_ITEM_ICON_H * 2;
constexpr auto kWatchEvery = std::chrono::seconds(1);

struct LiveFile {
    std::string token;
    bool ground;
    fs::path path;
    fs::file_time_type written;
};

bool sWatching = false;
int32_t sWatchReloads = 0;
std::chrono::steady_clock::time_point sNextLook;
std::map<std::string, fs::file_time_type> sSeen; // by path, while watching

std::vector<LiveFile> LiveFiles() {
    std::vector<LiveFile> files;
    const fs::path folder = Ship::Context::GetPathRelativeToAppDirectory("rs-items-live");
    for (const bool ground : { false, true }) {
        std::error_code ec;
        for (fs::directory_iterator it(ground ? folder / "ground" : folder, ec), end; !ec && it != end;
             it.increment(ec)) {
            // Anything else here is the packer's file on its way in, or not ours.
            if (it->path().extension() != ".rgba16") {
                continue;
            }
            std::error_code gone;
            const fs::file_time_type written = fs::last_write_time(it->path(), gone);
            if (!gone) {
                files.push_back({ it->path().stem().string(), ground, it->path(), written });
            }
        }
    }
    return files;
}

// Over the loaded texture's own pixels, never into new memory: a display list already built this tick points at them.
const char* Load(const LiveFile& file) {
    std::vector<char> pixels(kBytes + 1);
    std::ifstream in(file.path, std::ios::binary);
    if (!in) {
        return "unreadable";
    }
    in.read(pixels.data(), (std::streamsize)pixels.size());
    if (in.gcount() != (std::streamsize)kBytes) {
        return "bad_size";
    }
    const std::string path = std::string("__OTR__rs/items/") + (file.ground ? "ground/" : "") + file.token;
    auto resource = Ship::Context::GetRawInstance()->GetResourceManager()->LoadResourceProcess(path);
    if (resource == nullptr) {
        return "not_packed";
    }
    auto texture = std::dynamic_pointer_cast<Fast::Texture>(resource);
    if (texture == nullptr || texture->Type != Fast::TextureType::RGBA16bpp || texture->Width != RS_ITEM_ICON_W ||
        texture->Height != RS_ITEM_ICON_H || texture->ImageDataSize != kBytes) {
        return "bad_texture";
    }
    std::memcpy(texture->ImageData, pixels.data(), kBytes);
    Gfx_TextureCacheDelete(texture->ImageData); // the renderer keeps what it decoded, by this address
    return nullptr;
}

void OnFrame() {
    if (!sWatching || std::chrono::steady_clock::now() < sNextLook) {
        return;
    }
    sNextLook = std::chrono::steady_clock::now() + kWatchEvery;
    for (const LiveFile& file : LiveFiles()) {
        auto [seen, isNew] = sSeen.try_emplace(file.path.string(), file.written);
        if (!isNew && seen->second == file.written) {
            continue;
        }
        seen->second = file.written;
        const char* error = Load(file);
        sWatchReloads += error == nullptr ? 1 : 0;
        char line[192];
        std::snprintf(line, sizeof(line), "rs_gear event=icon_reload token=%s variant=%s result=%s%s%s",
                      file.token.c_str(), file.ground ? "ground" : "inventory", error == nullptr ? "ok" : "error",
                      error == nullptr ? "" : " error=", error == nullptr ? "" : error);
        AgentTest_WriteMarker(line);
    }
}

void RegisterIconsLive() {
    // ShipInit "*" functions re-run on preset apply and config drop.
    static bool sRegistered = false;
    if (sRegistered) {
        return;
    }
    sRegistered = true;
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameFrameUpdate>(OnFrame);
}
RegisterShipInitFunc iconsLiveInit(RegisterIconsLive);

} // namespace

std::vector<RsItemIconReload> RsItemIconsLive_Reload(const std::string& token) {
    std::vector<RsItemIconReload> done;
    for (const LiveFile& file : LiveFiles()) {
        if (token.empty() || file.token == token) {
            done.push_back({ file.token, file.ground, Load(file) });
        }
    }
    return done;
}

void RsItemIconsLive_Watch(bool on) {
    sWatching = on;
    sSeen.clear();
    if (on) {
        for (const LiveFile& file : LiveFiles()) {
            sSeen[file.path.string()] = file.written;
        }
        sNextLook = std::chrono::steady_clock::now();
    }
}

bool RsItemIconsLive_Watching() {
    return sWatching;
}

int32_t RsItemIconsLive_Files() {
    return (int32_t)LiveFiles().size();
}

int32_t RsItemIconsLive_WatchReloads() {
    return sWatchReloads;
}

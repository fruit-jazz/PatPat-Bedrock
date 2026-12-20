#pragma once

#include "fmt/format.h"

#include "ll/api/event/ListenerBase.h"
#include "ll/api/mod/NativeMod.h"

#include "patpat/Config.h"

class ClientInstance;

namespace patpat {

class PatPat {
public:
    static PatPat& getInstance();

    PatPat() : mSelf(*ll::mod::NativeMod::current()) {}

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    [[nodiscard]] Config&       getConfig() { return mConfig; }
    [[nodiscard]] Config const& getConfig() const { return mConfig; }

    bool loadConfig();
    bool saveConfig();

    bool load();
    bool enable();
    bool disable();

private:
    ll::mod::NativeMod&              mSelf;
    Config                           mConfig;
    std::vector<ll::event::ListenerPtr> mListeners;
};

// Logs only when "debugLogEnabled" is set in the config.
template <class... Args>
void debugLog(fmt::format_string<Args...> fmt, Args&&... args) {
    auto& mod = PatPat::getInstance();
    if (mod.getConfig().debugLogEnabled) {
        mod.getSelf().getLogger().info(fmt, std::forward<Args>(args)...);
    }
}

// Hooks.cpp
void installHooks();
void removeHooks();

// ResourcePackInstaller.cpp
void installResourcePack();

// SettingsScreen.cpp
void registerSettingsKey();
void requestSettingsScreen(); // opens the screen on the next client tick
void processSettingsRequest(ClientInstance& client);

} // namespace patpat

#include "patpat/PatPat.h"

#include <atomic>

#include "ll/api/Config.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/client/ClientExitLevelEvent.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/TargetedBedrock.h"

#include "mc/client/game/ClientInstance.h"

#include "patpat/Network.h"
#include "patpat/Animations.h"
#include "patpat/PatManager.h"
#include "patpat/Stats.h"
#include "patpat/ui/Menu.h"

namespace patpat {

namespace {
// Animations are read at startup and again in every next world, so packs changed in between are picked up.
std::atomic_bool gAnimationsFresh{true};

// MouseDevice action ids / button states.
constexpr char  kMouseRightButton = 2;
constexpr schar kButtonDown       = 1;
} // namespace

PatPat& PatPat::getInstance() {
    static PatPat instance;
    return instance;
}

bool PatPat::loadConfig() {
    auto path = getSelf().getConfigDir() / "config.json";
    try {
        // false means the file is missing, empty or from an older config version: the values it had
        // are already merged into mConfig, so write it back with the new fields added.
        if (!ll::config::loadConfig(mConfig, path)) {
            getSelf().getLogger().info("Config updated to version {}", mConfig.version);
            return ll::config::saveConfig(mConfig, path);
        }
    } catch (...) {
        getSelf().getLogger().error("Config {} is broken, using defaults", path);
        mConfig = Config{};
        return false;
    }
    return true;
}

bool PatPat::saveConfig() { return ll::config::saveConfig(mConfig, getSelf().getConfigDir() / "config.json"); }

bool PatPat::load() {
    loadConfig();
    Stats::getInstance().load();
    installResourcePack();
    registerSettingsKey();
    return true;
}

bool PatPat::enable() {
    auto& bus = ll::event::EventBus::getInstance();

    mListeners.push_back(bus.emplaceListener<ll::event::ClientLevelTickEvent>([](ll::event::ClientLevelTickEvent&) {
        if (auto client = ll::service::getClientInstance()) {
            if (!gAnimationsFresh.exchange(true)) {
                AnimationRegistry::getInstance().reload();
            }
            processSettingsRequest(*client);
            network::tick(*client);
            PatManager::getInstance().tick(*client);
        }
    }));

    mListeners.push_back(bus.emplaceListener<ll::event::MouseInputEvent>([](ll::event::MouseInputEvent& event) {
        if (event.actionButtonId() != 0) { // 0 is plain mouse movement
            debugLog(
                "mouse event: button {} data {}",
                static_cast<int>(event.actionButtonId()),
                static_cast<int>(event.buttonData())
            );
        }
        if (event.actionButtonId() != kMouseRightButton) {
            return;
        }
        if (PatManager::getInstance().onUseButton(event.buttonData() == kButtonDown)) {
            event.cancel();
        }
    }));

    mListeners.push_back(bus.emplaceListener<ll::event::ClientExitLevelEvent>([](ll::event::ClientExitLevelEvent&) {
        PatManager::getInstance().clear();
        network::reset();
        Stats::getInstance().save();
        gAnimationsFresh = false;
    }));

    installHooks();
    ui::installMenu();
    network::install();
    getSelf().getLogger().info("PatPat enabled. Shift + Right Click a mob with an empty hand to pat it!");
    return true;
}

bool PatPat::disable() {
    auto& bus = ll::event::EventBus::getInstance();
    for (auto& listener : mListeners) {
        bus.removeListener(listener);
    }
    mListeners.clear();
    network::remove();
    ui::removeMenu();
    removeHooks();
    PatManager::getInstance().clear();
    Stats::getInstance().save();
    return true;
}

} // namespace patpat

LL_REGISTER_MOD(patpat::PatPat, patpat::PatPat::getInstance());

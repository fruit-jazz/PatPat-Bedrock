#include <atomic>

#include "ll/api/input/KeyRegistry.h"

#include "mc/client/game/ClientInstance.h"

#include "patpat/PatPat.h"
#include "patpat/ui/Menu.h"

// The P key that opens the settings menu (ui/Menu.cpp).

namespace patpat {

namespace {

// Windows virtual key code of the default key that opens the menu.
constexpr int kKeyP = 0x50;

// The menu opens on the next client tick, never from inside an input or screen callback.
std::atomic_bool gRequested{false};

} // namespace

void requestSettingsScreen() { gRequested = true; }

void processSettingsRequest(ClientInstance& client) {
    if (!gRequested.exchange(false)) {
        return;
    }
    if (!ui::openMenu(client)) {
        PatPat::getInstance().getSelf().getLogger().warn("Failed to open the settings menu");
    }
}

void registerSettingsKey() {
    auto& key = ll::input::KeyRegistry::getInstance().getOrCreateKey("settings", {kKeyP});
    key.registerButtonDownHandler([](FocusImpact, IClientInstance& client) {
        // Only while playing: not while typing in the chat or with another screen open.
        if (!client.isShowingMenu()) {
            requestSettingsScreen();
        }
    });
}

} // namespace patpat

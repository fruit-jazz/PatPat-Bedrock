#include "patpat/ui/Menu.h"

#include <array>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

#include "ll/api/event/EventBus.h"
#include "ll/api/event/input/KeyInputEvent.h"
#include "ll/api/event/input/MouseInputEvent.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "ll/api/memory/Hook.h"

#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/GuiData.h"
#include "mc/client/gui/screens/AbstractScene.h"
#include "mc/client/gui/screens/SceneFactory.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/gui/screens/UIScene.h"
#include "mc/client/gui/screens/interfaces/ISceneStack.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/client/sound/SoundEngine.h"
#include "mc/deps/input/MouseAction.h"

#include "patpat/Animations.h"
#include "patpat/Faces.h"
#include "patpat/PatManager.h"
#include "patpat/PatPat.h"
#include "patpat/ui/MenuView.h"

// How it works (the same technique as Lamium's settings screen): a blank native dialog is pushed to own
// the cursor and keyboard focus, its own drawing is replaced by PatPat's in BeforeUIRenderEvent, and mouse
// and key events are taken while that dialog is on top of the scene stack. What is drawn is in MenuView.cpp.

namespace patpat::ui {

namespace {

// ---------------------------------------------------------------------------------------------------------
// State (guarded by gMutex)

std::recursive_mutex           gMutex;
IClientInstance*               gClient = nullptr;
std::shared_ptr<AbstractScene> gScene;
std::shared_ptr<AbstractScene> gRetired; // popped scene, released on the next frame
bool                           gSeen = false;
std::chrono::steady_clock::time_point gOpenedAt;
bool                           gClosing = false;

float gInvScale = 0; // GUI units per pixel, from the last drawn frame

// Input since the last drawn frame.
std::optional<Point> gPendingClick;
int                  gPendingWheel = 0;
int                  gPendingTab   = 0;
bool                 gLeftHeld     = false;
bool                 gShiftHeld    = false;
bool                 gDirty        = false; // config changed and not saved yet

thread_local ScreenView* gRenderingView = nullptr;

std::array<ll::event::ListenerPtr, 4> gListeners;

bool ownsTop() {
    return gClient && gScene && gClient->getClientSceneStack()->getTopScene() == gScene.get();
}

void clickSound() {
    if (gClient) {
        gClient->getSoundEngine()->playUI("random.click", 1.0F, 1.0F);
    }
}

void save() {
    if (gDirty) {
        PatPat::getInstance().saveConfig();
        gDirty = false;
    }
}

void clearState() {
    save();
    gClient = nullptr;
    gScene.reset();
    gSeen    = false;
    gClosing = false;
    gPendingClick.reset();
    gPendingWheel = 0;
    gPendingTab   = 0;
    gLeftHeld     = false;
    gShiftHeld    = false;
}

void close() {
    if (ownsTop()) {
        if (!gClosing) {
            gClient->getClientSceneStack()->schedulePopScreen(1);
        }
        gClosing = true;
    } else {
        clearState();
    }
}

// The sound of an animation, as loud as the settings say.
void playPat(Animation const& animation, float pitch) {
    auto const& config = PatPat::getInstance().getConfig();
    float       volume = config.soundsVolume * animation.volume;
    if (gClient && config.soundsEnabled && volume > 0 && !animation.sound.empty()) {
        gClient->getSoundEngine()->playUI(animation.sound, volume, pitch * (animation.minPitch + animation.maxPitch) / 2);
    }
}

void render(ll::event::UIRenderEvent& event) {
    auto& context = event.uiRenderContext();
    auto& view    = event.screenView();
    auto& mod     = PatPat::getInstance();

    IClientInstance& client = context.mClient;
    gInvScale               = client.getGuiData()->mInvGuiScale;

    glm::vec2   size    = view.mSize;
    glm::vec2   pointer = view.mPointerLocationPrevious;
    auto const& version = mod.getSelf().getManifest().version;

    MenuFrame frame{
        .context = context,
        .config  = mod.getConfig(),
        .version = version ? version->to_string() : "",
        .width   = size.x,
        .height  = size.y,
        .pointer = {pointer.x, pointer.y},
        .click   = std::exchange(gPendingClick, std::nullopt),
        .held    = gLeftHeld,
        .wheel   = std::exchange(gPendingWheel, 0),
        .tab     = std::exchange(gPendingTab, 0),
        .now     = std::chrono::duration<double>(std::chrono::steady_clock::now() - gOpenedAt).count(),

        .changed    = [] { gDirty = true; },
        .turnedOff  = [] { PatManager::getInstance().clear(); },
        .close      = [] { close(); },
        .clickSound = [] { clickSound(); },
        .playPat    = [](Animation const& animation, float pitch) { playPat(animation, pitch); },
        .playerFace = [&context](std::string const& name) { return faces::texture(context.mClient, name); },
    };
    drawMenuView(frame);
    if (!gLeftHeld) { // a dragged slider is saved once it is let go
        save();
    }

    // Text is batched; the dialog whose drawing we replaced would normally flush it.
    context.flushText(0, std::nullopt);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// Scene hooks

LL_TYPE_INSTANCE_HOOK(
    MenuSceneRenderHook,
    ll::memory::HookPriority::Normal,
    UIScene,
    &UIScene::$render,
    void,
    ScreenContext&           screenContext,
    FrameRenderObject const& renderObject
) {
    // Remember which view belongs to our dialog for the duration of its render call.
    auto previous = gRenderingView;
    {
        std::scoped_lock lock(gMutex);
        std::unique_ptr<ScreenView>& screenView = mScreenView;
        gRenderingView                          = gScene.get() == this ? screenView.get() : nullptr;
    }
    origin(screenContext, renderObject);
    gRenderingView = previous;
}

// Keep the world drawn behind the menu.
LL_TYPE_INSTANCE_HOOK(MenuSceneBackgroundHook, ll::memory::HookPriority::Normal, UIScene, &UIScene::$renderGameBehind, bool) {
    {
        std::scoped_lock lock(gMutex);
        if (gScene.get() == this) {
            return true;
        }
    }
    return origin();
}

LL_TYPE_INSTANCE_HOOK(
    MenuSceneExitHook,
    ll::memory::HookPriority::Normal,
    UIScene,
    &UIScene::$onScreenExit,
    void,
    bool                           isPopping,
    bool                           transitions,
    std::shared_ptr<AbstractScene> next
) {
    bool owned;
    {
        std::scoped_lock lock(gMutex);
        owned = gScene.get() == this;
    }
    origin(isPopping, owned ? false : transitions, std::move(next));
    if (owned && isPopping) {
        std::scoped_lock lock(gMutex);
        if (gScene.get() == this) {
            gRetired = gScene; // the stack may still use it until the next frame
            clearState();
        }
    }
}

LL_TYPE_INSTANCE_HOOK(
    MenuSceneEntranceHook,
    ll::memory::HookPriority::Normal,
    UIScene,
    &UIScene::$onScreenEntrance,
    void,
    bool revisiting,
    bool transitions
) {
    bool owned;
    {
        std::scoped_lock lock(gMutex);
        owned = gScene.get() == this;
    }
    origin(revisiting, owned ? false : transitions);
}

// ---------------------------------------------------------------------------------------------------------

bool openMenu(IClientInstance& client) {
    std::scoped_lock lock(gMutex);
    if (gScene) {
        return true;
    }
    if (client.getLocalPlayer() == nullptr) {
        return false;
    }
    // A native information dialog owns the cursor and focus; PatPat draws over it.
    auto scene = client.getSceneFactory().createCommonDialogInfoScreen("PatPat", "");
    if (!scene) {
        return false;
    }
    clearState();
    gScene    = std::move(scene);
    gClient   = &client;
    gOpenedAt = std::chrono::steady_clock::now();
    resetMenuView();
    client.getClientSceneStack()->pushScreen(gScene, false);
    return true;
}

bool isMenuOpen() {
    std::scoped_lock lock(gMutex);
    return gScene != nullptr;
}

void installMenu() {
    MenuSceneRenderHook::hook();
    MenuSceneBackgroundHook::hook();
    MenuSceneExitHook::hook();
    MenuSceneEntranceHook::hook();

    auto& bus = ll::event::EventBus::getInstance();

    gListeners[0] = bus.emplaceListener<ll::event::BeforeUIRenderEvent>([](ll::event::BeforeUIRenderEvent& event) {
        std::scoped_lock lock(gMutex);
        if (!gScene || gRenderingView != &event.screenView()) {
            return;
        }
        event.cancel(); // replace the dialog's own drawing
        gSeen = true;
        render(event);
    });

    gListeners[1] = bus.emplaceListener<ll::event::AfterUIRenderEvent>([](ll::event::AfterUIRenderEvent&) {
        std::scoped_lock lock(gMutex);
        gRetired.reset();
        // A push can be dropped by a screen transition without an exit callback.
        if (gScene && !ownsTop()
            && (gSeen || std::chrono::steady_clock::now() - gOpenedAt > std::chrono::seconds(3))) {
            clearState();
        }
    });

    gListeners[2] = bus.emplaceListener<ll::event::MouseInputEvent>([](ll::event::MouseInputEvent& event) {
        std::scoped_lock lock(gMutex);
        if (!ownsTop()) {
            return;
        }
        auto button = event.actionButtonId();
        if (button == MouseAction::ActionMove || button == MouseAction::ActionMoveRelative) {
            return;
        }
        if (button == MouseAction::ActionWheel) {
            if (event.buttonData() != 0) {
                gPendingWheel += event.buttonData() > 0 ? 1 : -1;
            }
            event.cancel();
            return;
        }
        bool down = event.buttonData() == MouseAction::DataDown;
        if (button == MouseAction::ActionLeft) {
            gLeftHeld = down;
        }
        if (!down) {
            return; // let releases through so no button stays held in the game
        }
        event.cancel();
        if (button == MouseAction::ActionLeft && gInvScale > 0) {
            gPendingClick = Point{event.x() * gInvScale, event.y() * gInvScale};
        }
    });

    gListeners[3] = bus.emplaceListener<ll::event::KeyInputEvent>([](ll::event::KeyInputEvent& event) {
        std::scoped_lock lock(gMutex);
        if (!ownsTop()) {
            return;
        }
        constexpr int kTab = 0x09, kEscape = 0x1B, kShift = 0x10, kP = 0x50, kF11 = 0x7A;
        int           key  = event.keyCode();
        if (key == kShift) {
            gShiftHeld = event.isDown();
        }
        if (!event.isDown() || key == kF11) {
            return;
        }
        event.cancel();
        if (key == kEscape && menuViewBack()) {
            clickSound();
        } else if (key == kEscape || key == kP) {
            close();
        } else if (key == kTab) {
            gPendingTab += gShiftHeld ? -1 : 1;
        }
    });
}

void removeMenu() {
    auto& bus = ll::event::EventBus::getInstance();
    for (auto& listener : gListeners) {
        if (listener) {
            bus.removeListener(listener);
            listener.reset();
        }
    }
    {
        std::scoped_lock lock(gMutex);
        close();
    }
    MenuSceneRenderHook::unhook();
    MenuSceneBackgroundHook::unhook();
    MenuSceneExitHook::unhook();
    MenuSceneEntranceHook::unhook();
}

} // namespace patpat::ui

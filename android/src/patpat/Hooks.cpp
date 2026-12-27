#include "Hooks.h"

#include "Crash.h"
#include "Network.h"
#include "Pats.h"
#include "Series.h"
#include "Settings.h"
#include "Sound.h"
#include "Stats.h"
#include "Status.h"
#include "game/Draw.h"
#include "game/Game.h"
#include "game/Packets.h"
#include "game/Signatures.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>

#include <fmt/format.h>
#include <pl/Logger.hpp>
#include <pl/memory/Hook.hpp>

namespace patpat {
namespace {

using game::Sig;

pl::log::Logger& logger() { return pl::log::Logger::getOrCreate("PatPat"); }

std::atomic<void*> gLocalPlayer{nullptr};

bool (*gAttack)(void*, void*, bool, void const*)                       = nullptr;
bool (*gInteract)(void*, void*, void const*, std::uint32_t)            = nullptr;
bool (*gSurvivalInteract)(void*, void*, void const*, std::uint32_t)    = nullptr;
void (*gTick)(void*)                                                   = nullptr;
bool (*gUpdateClient)(void*, bool, bool)                               = nullptr;
void (*gReceive)(void*, void const*, void*, std::shared_ptr<void>&)     = nullptr;
void (*gRenderLevel)(void*, void*, void*)                              = nullptr;
void (*gRenderActor)(void*, void*, void*, game::Vec3 const*, game::Vec3 const*, game::Vec2 const*, bool) = nullptr;

// ------------------------------------------------------------------------------------------------------ taps

enum class Tap { Attack, Interact };

// True if the tap was a pat, so the game must not see it.
bool tryPat(Tap tap, void* gameMode, void* target) {
    auto const& config = settings();
    if (!config.enabled || target == nullptr) {
        return false;
    }
    void* player = game::playerOf(gameMode);
    // The world on the phone has its own copy of the player and goes through the same functions.
    if (player == nullptr || player != gLocalPlayer || target == player) {
        return false;
    }
    crash::watch();
    crash::tapped();
    bool const mob   = game::isMob(target) && (config.patPlayers || !game::isPlayer(target));
    auto const kind  = mob ? game::kindOf(target) : std::string();
    bool const never = menu::isNeverPatted(kind);
    auto const sneak = game::getSneak(player);
    bool const empty = game::isHandEmpty(player);

    game::AABB bounds{};
    bool const bounded = game::getBounds(target, bounds);
    // Without sneaking only an interaction pats: otherwise there would be no way to hit a mob.
    bool const allowed = sneak.down || (!config.requireSneak && tap == Tap::Interact);
    bool const pat     = mob && !never && allowed && (empty || !config.requireEmptyHand) && bounded;

    status::set(
        status::Tap,
        fmt::format(
            "tap: {} {} mob={} sneak={} ({:x}/{:x}{}) empty hand={} size={} -> {}",
            tap == Tap::Attack ? "attack" : "interact", kind, mob, sneak.down, sneak.input, sneak.flags, sneak.known ? "" : " no input", empty, bounded,
            pat ? "PAT" : never ? "never patted, see the menu" : "no pat"
        )
    );
    if (!pat) {
        return false;
    }
    auto const& look = animations::look(menu::animationFor(kind), kind);
    if (int const count = pats::start(target, bounds, look); count > 0) {
        stats::count(kind, count);
        menu::patted(kind);
        network::pat(target);
        status::set(
            status::Mob,
            crash::isAllowed(crash::Squash) ? "mob: not drawn through the hook" : "mob: squash is off after a crash"
        );
        if (!crash::isAllowed(crash::Hand)) {
            status::set(status::Hand, "hand: off after a crash");
        }
        sound::play(look.sound, series::pitch(series::speed(count)));
        if (config.swing && crash::isAllowed(crash::Swing)) {
            crash::Scope step(crash::Swing);
            game::swing(player);
        }
    }
    return true;
}

bool onAttack(void* gameMode, void* target, bool predictSound, void const* position) {
    if (tryPat(Tap::Attack, gameMode, target)) {
        return false;
    }
    return gAttack(gameMode, target, predictSound, position);
}

bool onInteract(void* gameMode, void* target, void const* position, std::uint32_t mode) {
    if (tryPat(Tap::Interact, gameMode, target)) {
        return true;
    }
    return gInteract(gameMode, target, position, mode);
}

bool onSurvivalInteract(void* gameMode, void* target, void const* position, std::uint32_t mode) {
    if (tryPat(Tap::Interact, gameMode, target)) {
        return true;
    }
    return gSurvivalInteract(gameMode, target, position, mode);
}

bool onUpdateClient(void* client, bool first, bool second) {
    network::setClient(client);
    return gUpdateClient(client, first, second);
}

void onReceive(void* dispatcher, void const* source, void* handler, std::shared_ptr<void>& packet) {
    if (packet != nullptr && crash::isAllowed(crash::Network)) {
        game::ScriptMessage message;
        {
            crash::Scope step(crash::Network);
            message = game::readScriptMessage(packet.get());
        }
        if (network::receive(message.id, message.value)) {
            return;
        }
    }
    gReceive(dispatcher, source, handler, packet);
}

// In a world, when the game is ready to make packets. Without it pats of others can't come, nor the server's answer.
void startReceiving() {
    static bool done = false;
    if (done || !settings().sync || !crash::isAllowed(crash::Network)) {
        return;
    }
    done = true;
    crash::watch();
    crash::Scope step(crash::Network);
    auto const   target = game::findScriptMessageHandler();
    if (target == 0
        || pl::memory::hook(
               reinterpret_cast<void*>(target),
               reinterpret_cast<void*>(onReceive),
               reinterpret_cast<void**>(&gReceive)
           ) != 0) {
        status::set(status::Receiving, target == 0 ? "server: can't receive: no handler" : "server: can't receive: not hooked");
    }
}

void onTick(void* player) {
    if (gLocalPlayer.exchange(player) != player) {
        pats::clear();
    }
    startReceiving();
    network::tick(player);
    status::tick();
    pats::tick();
    gTick(player);
}

// ------------------------------------------------------------------------------------------------- rendering

void onRenderActor(
    void*             self,
    void*             context,
    void*             actor,
    game::Vec3 const* camera,
    game::Vec3 const* position,
    game::Vec2 const* rotation,
    bool              ignoreLighting
) {
    game::Motion motion;
    if (actor == nullptr || camera == nullptr || !pats::isPatted(actor) || !crash::isAllowed(crash::Squash)
        || !game::readMotion(actor, motion)) {
        return gRenderActor(self, context, actor, camera, position, rotation, ignoreLighting);
    }
    crash::Scope step(crash::Squash);
    float const part   = position != nullptr ? game::partOf(motion, *camera, *position) : pats::tickPart();
    auto const  bounds = game::boundsAt(motion, part);
    float const scale  = pats::drawn(actor, part, bounds.max.y - bounds.min.y);
    if (!settings().squash) {
        status::set(status::Mob, "mob: drawn, squash is off");
        return gRenderActor(self, context, actor, camera, position, rotation, ignoreLighting);
    }
    float* matrix = game::currentMatrix(context);
    status::set(status::Mob, matrix != nullptr ? "mob: drawn, squashed" : "mob: drawn, but no matrix");
    if (matrix == nullptr) {
        return gRenderActor(self, context, actor, camera, position, rotation, ignoreLighting);
    }
    // Squash along Y around the mob's feet. The matrix is relative to the camera.
    float saved[16];
    std::memcpy(saved, matrix, sizeof(saved));
    float const lift = (bounds.min.y - camera->y) * (1 - scale);
    for (int row = 0; row < 4; ++row) {
        matrix[12 + row] += matrix[4 + row] * lift;
        matrix[4 + row]  *= scale;
    }
    gRenderActor(self, context, actor, camera, position, rotation, ignoreLighting);
    std::memcpy(matrix, saved, sizeof(saved));
}

void onRenderLevel(void* levelRenderer, void* screenContext, void* view) {
    pats::beginFrame();
    gRenderLevel(levelRenderer, screenContext, view);
    if (!pats::any() || !crash::isAllowed(crash::Hand)) {
        return;
    }
    crash::Scope step(crash::Hand);
    void* renderer = game::levelRendererPlayer(levelRenderer);
    if (renderer == nullptr) {
        return status::set(status::Hand, "hand: no camera");
    }
    static std::vector<game::Quad> quads; // only this thread draws
    quads.clear();
    bool const exact = pats::collectQuads(game::at<game::Vec3>(renderer, game::kCameraPosition), quads);
    if (quads.empty()) {
        return;
    }
    switch (game::drawQuads(screenContext, renderer, quads, settings().hideBehindWalls)) {
    case game::DrawResult::Drawn:
        return status::set(
            status::Hand, exact ? "hand: drawn, walls hide it, exact place" : "hand: drawn, walls hide it, place by the clock"
        );
    case game::DrawResult::DrawnThroughWalls:
        return status::set(
            status::Hand,
            settings().hideBehindWalls ? "hand: drawn, no material that walls hide" : "hand: drawn through walls"
        );
    case game::DrawResult::NoFunctions:
        return status::set(status::Hand, "hand: no drawing functions");
    case game::DrawResult::NoMaterial:
        return status::set(status::Hand, "hand: no material");
    case game::DrawResult::NoContext:
        return status::set(status::Hand, "hand: no drawing context");
    }
}

// ---------------------------------------------------------------------------------------------------- setup

template <class Fn>
bool hook(char const* name, std::uintptr_t target, Fn detour, Fn* original, std::string& failed) {
    if (target != 0
        && pl::memory::hook(
               reinterpret_cast<void*>(target),
               reinterpret_cast<void*>(detour),
               reinterpret_cast<void**>(original)
           ) == 0) {
        return true;
    }
    logger().error("Not hooked: {}", name);
    failed += failed.empty() ? "" : ", ";
    failed += name;
    return false;
}

} // namespace

bool installHooks() {
    static std::mutex mutex;
    static bool       done = false;
    std::scoped_lock  lock(mutex);
    if (done) {
        return true;
    }
    if (!game::findSignatures()) {
        status::set(status::Found, "PatPat " PATPAT_VERSION ": waiting for the game");
        return false;
    }
    done = true;

    std::string failed;
    // Taps are only taken away from the game when the local player is known.
    if (hook("tick", game::address(Sig::NormalTick), onTick, &gTick, failed)) {
        // GameMode::_attack, not attack: that one has no predictSound, and is too short to hook.
        hook("attack", game::address(Sig::GameModeAttackInternal), onAttack, &gAttack, failed);
        hook("interact", game::address(Sig::GameModeInteract), onInteract, &gInteract, failed);
        hook("interact(survival)", game::address(Sig::SurvivalModeInteract), onSurvivalInteract, &gSurvivalInteract, failed);
    }
    hook("client", game::address(Sig::ClientInstanceUpdate), onUpdateClient, &gUpdateClient, failed);
    hook("mob", game::findActorRender(), onRenderActor, &gRenderActor, failed);
    hook("world", game::address(Sig::RenderLevel), onRenderLevel, &gRenderLevel, failed);

    auto const missing = game::missingNames();
    auto const text    = fmt::format(
        "PatPat " PATPAT_VERSION ": {}/{} found{}{}{}{}",
        game::foundCount(), static_cast<int>(Sig::Count),
        missing.empty() ? "" : ", missing: ", missing, failed.empty() ? "" : ", not hooked: ", failed
    );
    logger().info("{}", text);
    status::set(status::Found, text);
    status::setIncomplete(!missing.empty() || !failed.empty());
    return true;
}

} // namespace patpat

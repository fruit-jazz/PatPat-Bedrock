#include "Network.h"

#include "Crash.h"
#include "Pats.h"
#include "Settings.h"
#include "Sound.h"
#include "Status.h"
#include "game/Game.h"
#include "game/Packets.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

namespace patpat::network {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::string_view kHello = "patpat:hello", kPat = "patpat:pat", kPatted = "patpat:patted";
// The end tells it from the plugin's answer: a world on the phone gets the message in the same game.
constexpr std::string_view kOwnHello = "1|" PATPAT_VERSION "-android";

// Hello is repeated a few times: right after joining, the server may not have spawned the player yet.
constexpr int   kHelloAttempts      = 5;
constexpr int   kHelloIntervalTicks = 60;
constexpr auto  kLeftWorld          = std::chrono::seconds(2); // without a tick
constexpr float kHeardFrom          = 16;                      // blocks

std::atomic<void*> gClient{nullptr};
std::atomic<bool>  gShared{false}; // the server has the plugin

std::mutex               gMutex;
std::vector<std::string> gPatted; // came since the last tick

// Only used in the game's own thread.
void*             gPlayer = nullptr;
void*             gLevel  = nullptr;
Clock::time_point gLastTick{};
int               gAttempts = 0, gTicksToHello = 0;

bool isOn() { return settings().enabled && settings().sync && crash::isAllowed(crash::Network); }

bool send(std::string_view id, std::string_view value) {
    crash::Scope step(crash::Network);
    char const*  problem = game::sendScriptMessage(gClient, id, value);
    if (problem != nullptr) {
        status::set(status::Server, fmt::format("server: can't send: {}", problem));
    }
    return problem == nullptr;
}

std::optional<std::uint64_t> toId(std::string_view text) {
    std::uint64_t id     = 0;
    auto const    result = std::from_chars(text.data(), text.data() + text.size(), id);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() ? std::optional(id) : std::nullopt;
}

void show(void* player, std::string_view value) {
    auto const id = toId(value.substr(0, value.find('|')));
    if (!id) {
        return;
    }
    crash::Scope step(crash::Network);
    void*        mob = game::findActor(player, *id);
    game::AABB   bounds{}, own{};
    if (mob == nullptr || !game::isMob(mob) || !game::getBounds(mob, bounds)) {
        return status::set(status::Server, fmt::format("server: pat of {}, who isn't here", *id));
    }
    auto const  kind = game::kindOf(mob);
    auto const& look = animations::look(menu::animationFor(kind), kind);
    pats::startOther(mob, bounds, look, mob == player);
    status::set(status::Server, fmt::format("server: pat of {} ({}) shown", *id, mob == player ? "you" : kind));

    float volume = 1;
    if (mob != player && game::getBounds(player, own)) {
        float const x = (bounds.min.x + bounds.max.x - own.min.x - own.max.x) / 2;
        float const y = (bounds.min.y + bounds.max.y - own.min.y - own.max.y) / 2;
        float const z = (bounds.min.z + bounds.max.z - own.min.z - own.max.z) / 2;
        volume        = 1 - std::sqrt(x * x + y * y + z * z) / kHeardFrom;
    }
    if (volume > 0) {
        sound::play(look.sound, 1, volume);
    }
}

} // namespace

void setClient(void* clientInstance) { gClient = clientInstance; }

void tick(void* player) {
    auto const now   = Clock::now();
    void*      level = game::levelOf(player);
    std::vector<std::string> patted;
    {
        std::scoped_lock lock(gMutex);
        patted.swap(gPatted);
    }
    if (player != gPlayer || level != gLevel || now - gLastTick > kLeftWorld) {
        gPlayer       = player;
        gLevel        = level;
        gAttempts     = 0;
        gTicksToHello = kHelloIntervalTicks;
        gShared       = false;
        patted.clear();
        status::set(status::Server, "server: not asked yet");
    }
    gLastTick = now;
    if (!isOn()) {
        return status::set(status::Server, crash::isAllowed(crash::Network) ? "server: off in the menu" : "server: off after a crash");
    }
    for (auto const& value : patted) {
        show(player, value);
    }
    if (gShared || gAttempts > kHelloAttempts || gTicksToHello-- > 0) {
        return;
    }
    gTicksToHello = kHelloIntervalTicks;
    if (++gAttempts > kHelloAttempts) {
        return status::set(status::Server, "server: no answer, pats are not shared here");
    }
    crash::watch();
    if (send(kHello, kOwnHello)) {
        status::set(status::Server, fmt::format("server: asked, {} of {}", gAttempts, kHelloAttempts));
    }
}

void pat(void* mob) {
    if (!gShared || !isOn()) {
        return;
    }
    auto const id = game::runtimeIdOf(mob);
    if (id == 0) {
        return status::set(status::Server, "server: can't send: no id of the mob");
    }
    if (send(kPat, std::to_string(id))) {
        status::set(status::Server, fmt::format("server: sent a pat of {}", id));
    }
}

bool receive(std::string_view id, std::string_view value) {
    if (id == kHello && value != kOwnHello) {
        gShared = true;
        auto const version = value.substr(std::min(value.find('|'), value.size() - 1) + 1);
        status::set(status::Server, fmt::format("server: shares pats, plugin {}", version.substr(0, 20)));
        return true;
    }
    if (id == kPatted) {
        std::scoped_lock lock(gMutex);
        if (gPatted.size() < 64) {
            gPatted.emplace_back(value.substr(0, 128));
        }
        return true;
    }
    return false;
}

} // namespace patpat::network

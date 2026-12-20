#include "patpat/Network.h"

#include <atomic>
#include <charconv>
#include <string>
#include <string_view>
#include <vector>

#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"

#include "mc/client/game/ClientInstance.h"
#include "mc/client/network/ClientNetworkHandler.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/network/packet/ScriptMessagePacket.h"
#include "mc/network/packet/ScriptMessagePacketPayload.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"

#include "patpat/PatManager.h"
#include "patpat/PatPat.h"

namespace patpat::network {

namespace {

constexpr int  kProtocolVersion = 1;
constexpr auto kHello           = "patpat:hello";
constexpr auto kPat             = "patpat:pat";
constexpr auto kPatted          = "patpat:patted";

// Hello is repeated a few times: right after joining, the server may not have spawned the player yet.
constexpr int kHelloAttempts      = 5;
constexpr int kHelloIntervalTicks = 60;

std::atomic_int  gHelloAttempts{0};
std::atomic_int  gTicksToHello{kHelloIntervalTicks};
std::atomic_bool gServerHasPatPat{false};

void send(std::string const& id, std::string const& value) {
    ScriptMessagePacket packet{ScriptMessagePacketPayload{id, value}};
    packet.sendToServer();
}

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    size_t                        start = 0;
    while (true) {
        auto end = text.find(separator, start);
        parts.push_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) {
            return parts;
        }
        start = end + 1;
    }
}

bool parseId(std::string_view text, uint64_t& out) {
    auto result = std::from_chars(text.data(), text.data() + text.size(), out);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

void onPatted(std::string_view value) {
    // "<patted runtime id>|<patting player runtime id>|<patting player name>"
    auto     parts = split(value, '|');
    uint64_t targetId = 0, patterId = 0;
    if (parts.size() < 2 || !parseId(parts[0], targetId) || !parseId(parts[1], patterId)) {
        return;
    }
    auto client = ll::service::getClientInstance();
    if (!client) {
        return;
    }
    LocalPlayer* local = client->getLocalPlayer();
    if (local == nullptr) {
        return;
    }
    auto&   level  = local->getLevel();
    Actor*  target = level.getRuntimeEntity(ActorRuntimeID{targetId}, false);
    Player* patter = level.getRuntimePlayer(ActorRuntimeID{patterId});
    if (target == nullptr) {
        debugLog("remote pat of unknown entity {}", targetId);
        return;
    }
    if (target == local) {
        PatPat::getInstance().getSelf().getLogger().info("You were patted by {}", parts.size() > 2 ? parts[2] : "?");
    } else {
        debugLog("remote pat: {} patted {}", parts.size() > 2 ? parts[2] : "?", target->getTypeName());
    }
    PatManager::getInstance().playRemotePat(*target, patter, *client);
}

} // namespace

LL_TYPE_INSTANCE_HOOK(
    ScriptMessageHook,
    ll::memory::HookPriority::Normal,
    ClientNetworkHandler,
    static_cast<void (ClientNetworkHandler::*)(NetworkIdentifier const&, ScriptMessagePacket const&)>(
        &ClientNetworkHandler::$handle
    ),
    void,
    NetworkIdentifier const&   source,
    ScriptMessagePacket const& packet
) {
    std::string const& id = packet.mMessageId;
    if (!id.starts_with("patpat:")) {
        return origin(source, packet);
    }
    std::string const& value = packet.mMessageValue;
    if (id == kHello) {
        if (!gServerHasPatPat.exchange(true)) {
            PatPat::getInstance().getSelf().getLogger().info("The server shares pats (PatPat plugin {})", value);
        }
    } else if (id == kPatted) {
        onPatted(value);
    }
}

void install() { ScriptMessageHook::hook(); }

void remove() { ScriptMessageHook::unhook(); }

void tick(ClientInstance& client) {
    if (gServerHasPatPat || gHelloAttempts >= kHelloAttempts || client.getLocalPlayer() == nullptr
        || !PatPat::getInstance().getConfig().syncWithServer) {
        return;
    }
    if (gTicksToHello-- > 0) {
        return;
    }
    gTicksToHello = kHelloIntervalTicks;
    int  attempt  = ++gHelloAttempts;
    auto version  = PatPat::getInstance().getSelf().getManifest().version;
    send(kHello, std::to_string(kProtocolVersion) + "|" + (version ? version->to_string() : "?"));
    auto& logger = PatPat::getInstance().getSelf().getLogger();
    if (attempt == 1) {
        logger.info("Asked the server whether it shares pats");
    } else if (attempt == kHelloAttempts) {
        logger.info("The server didn't answer: pats are not shared here");
    }
}

void reset() {
    gHelloAttempts   = 0;
    gTicksToHello    = kHelloIntervalTicks; // give the server time to spawn the player
    gServerHasPatPat = false;
}

bool serverHasPatPat() { return gServerHasPatPat; }

void sendPat(uint64_t targetRuntimeId) {
    if (gServerHasPatPat && PatPat::getInstance().getConfig().syncWithServer) {
        send(kPat, std::to_string(targetRuntimeId));
    }
}

} // namespace patpat::network

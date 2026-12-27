#include "Packets.h"

#include "Game.h"
#include "Signatures.h"

#include <cstring>
#include <memory>

namespace game {
namespace {

constexpr int kScriptMessage = 177;

constexpr std::size_t kGetIdSlot        = 2; // in the packet's vtable, after two destructors
constexpr std::size_t kHandleSlot       = 2; // in its dispatcher's
constexpr std::size_t kSendToServerSlot = 3; // in the packet sender's

constexpr std::size_t kPacketDispatcher = 0x20;
constexpr std::size_t kMessageId        = 0x30;
constexpr std::size_t kMessageValue     = kMessageId + 0x18;

std::uintptr_t virtualFunction(void* object, std::size_t slot) {
    std::uintptr_t table = 0, result = 0;
    if (object == nullptr || !readMemory(object, &table, sizeof(table))
        || !readMemory(reinterpret_cast<void*>(table + slot * sizeof(void*)), &result, sizeof(result))) {
        return 0;
    }
    return isGameCode(result) ? result : 0;
}

// An empty script message, or null if the game made something else.
std::shared_ptr<void> create() {
    auto const make = function<std::shared_ptr<void> (*)(int)>(Sig::MinecraftPacketsCreatePacket);
    if (make == nullptr) {
        return nullptr;
    }
    auto       packet = make(kScriptMessage);
    auto const getId  = reinterpret_cast<int (*)(void*)>(virtualFunction(packet.get(), kGetIdSlot));
    if (getId == nullptr || getId(packet.get()) != kScriptMessage) {
        return nullptr;
    }
    // Two empty strings are all zeros.
    std::byte strings[2 * 0x18];
    std::byte const zeros[sizeof(strings)]{};
    if (!readMemory(&at<std::byte>(packet.get(), kMessageId), strings, sizeof(strings))
        || std::memcmp(strings, zeros, sizeof(zeros)) != 0) {
        return nullptr;
    }
    return packet;
}

} // namespace

char const* sendScriptMessage(void* clientInstance, std::string_view id, std::string_view value) {
    static_assert(sizeof(std::string) == 0x18);
    auto const getSender = function<void* (*)(void*)>(Sig::ClientInstanceGetPacketSender);
    if (clientInstance == nullptr) {
        return "no client";
    }
    if (getSender == nullptr) {
        return "no way to the sender";
    }
    void*      sender = getSender(clientInstance);
    auto const send   = reinterpret_cast<void (*)(void*, void*)>(virtualFunction(sender, kSendToServerSlot));
    if (send == nullptr) {
        return "no sender";
    }
    auto const packet = create();
    if (packet == nullptr) {
        return "no packet";
    }
    at<std::string>(packet.get(), kMessageId)    = id;
    at<std::string>(packet.get(), kMessageValue) = value;
    send(sender, packet.get());
    return nullptr;
}

std::uintptr_t findScriptMessageHandler() {
    auto const packet = create();
    if (packet == nullptr) {
        return 0;
    }
    auto const          handle = virtualFunction(at<void*>(packet.get(), kPacketDispatcher), kHandleSlot);
    std::uint32_t code[5];
    if (handle == 0 || !isGameCode(handle + sizeof(code) - 4)) {
        return 0;
    }
    std::memcpy(code, reinterpret_cast<void const*>(handle), sizeof(code));
    // It only passes the packet on: ldr x8, [x2]; mov x0, x2; ldr ...; ldr x3, [x8, ...]; br x3
    bool const expected = code[0] == 0xF9400048 && code[1] == 0xAA0203E0 && (code[3] & 0xFFC003FF) == 0xF9400103
                       && code[4] == 0xD61F0060;
    return expected ? handle : 0;
}

ScriptMessage readScriptMessage(void* packet) {
    return {at<std::string>(packet, kMessageId), at<std::string>(packet, kMessageValue)};
}

} // namespace game

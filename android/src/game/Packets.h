#pragma once
// Script messages to and from the server: two strings, an id and a value. What the mod shares pats with. Offsets and the
// way packets are sent are from BedrockTools (MIT, see LICENSE.BedrockTools).

#include <cstdint>
#include <string>
#include <string_view>

namespace game {

// Null if it was sent, else why it wasn't.
char const* sendScriptMessage(void* clientInstance, std::string_view id, std::string_view value);

// What the game calls with every script message that arrives:
//     void handle(void* self, void const* source, void* handler, std::shared_ptr<void>& packet)
// 0 if it isn't what is expected.
std::uintptr_t findScriptMessageHandler();

struct ScriptMessage {
    std::string id, value;
};
// Of a packet that has arrived.
ScriptMessage readScriptMessage(void* packet);

} // namespace game

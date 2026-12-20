#pragma once

#include <cstdint>

class ClientInstance;

namespace patpat::network {

// PatPat's messages to and from a server with the PatPat Endstone plugin (see endstone-plugin/).
// They travel in ScriptMessagePacket as "patpat:*" message ids; vanilla servers ignore them.

void install();
void remove();

// Called every client tick: says hello to the server once per world.
void tick(ClientInstance& client);
void reset(); // the player left the world

// True once the server answered hello, i.e. it shares pats.
bool serverHasPatPat();

// Tells the server about a pat of the local player.
void sendPat(uint64_t targetRuntimeId);

} // namespace patpat::network

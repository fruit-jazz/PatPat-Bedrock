#pragma once
// Shares pats with the other players on servers with the PatPat plugin. The same messages as in PatPat for Windows:
//
//     client -> server  patpat:hello   "<protocol>|<mod version>"
//     server -> client  patpat:hello   "<protocol>|<plugin version>"
//     client -> server  patpat:pat     "<patted runtime id>"
//     server -> client  patpat:patted  "<patted runtime id>|<patting player runtime id>|<patting player name>"

#include <string_view>

namespace patpat::network {

// The game's client, seen in every frame.
void setClient(void* clientInstance);

// Every tick in a world: says hello to a new server and shows the pats that have come.
void tick(void* player);

// The player has patted this mob.
void pat(void* mob);

// A script message has come, on any thread. True if it was for the mod.
bool receive(std::string_view id, std::string_view value);

} // namespace patpat::network

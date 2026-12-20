#pragma once

#include <string>
#include <string_view>

class Actor;
class IClientInstance;

// Faces of patted players for the Stats page: the front of the head from their skin, hat layer included,
// saved as small pictures in config/faces so they stay after the player leaves.

namespace patpat::faces {

// Saves the face of a patted player, if its skin has the usual layout.
void remember(Actor const& player, std::string const& name);

// The saved face as a texture for the menu ("raw:" and its name in the game's texture group), or empty if there
// is none. Uploads it to the game the first time.
[[nodiscard]] std::string texture(IClientInstance& client, std::string const& name);

// A player's name as stats keep it: no colour codes and no icons from a server's font.
[[nodiscard]] std::string cleanName(std::string_view name);

} // namespace patpat::faces

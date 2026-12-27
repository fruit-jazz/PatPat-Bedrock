#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace patpat {

// What the game calls this kind of mob; its id made readable for mobs of add-ons.
std::string mobName(std::string_view kind, bool russian);

// Players and all mobs of the game itself.
std::vector<std::string> knownKinds();

} // namespace patpat

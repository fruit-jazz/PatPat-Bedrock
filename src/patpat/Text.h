#pragma once

#include <string>

namespace patpat {

// True when the game's language (not the system's) is Russian.
bool isRussianGame();

// Picks the English or Russian text by the game's language.
inline std::string tr(char const* en, char const* ru) { return isRussianGame() ? ru : en; }

// The game's translation of a language key, or an empty string if it has none.
std::string translateKey(std::string const& key);

} // namespace patpat

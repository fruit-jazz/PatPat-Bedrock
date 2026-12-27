#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace game {

// Functions of the game the mod needs, found in libminecraftpe.so by their bytes.
enum class Sig : std::size_t {
#include "PatternNames.inc"
    Count
};

// Looks for all of them at once. False if the game library isn't loaded yet.
bool findSignatures();

// 0 if it wasn't found, or was found more than once.
std::uintptr_t address(Sig sig);

// Whether an address is inside the game's code.
bool isGameCode(std::uintptr_t address);

// Where the game library starts in memory.
std::uintptr_t libraryBase();

int         foundCount();
std::string missingNames();

template <class Fn>
Fn function(Sig sig) {
    return reinterpret_cast<Fn>(address(sig));
}

} // namespace game

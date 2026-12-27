#pragma once
// How many times the player has patted: in total, by kind of mob, and the longest series.

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace patpat::stats {

struct Best {
    std::string   kind;
    std::uint64_t count = 0; // none yet if zero
};

void load(std::filesystem::path const& file);
void save(); // only if something changed

// `series`: which pat in a row this is.
void count(std::string const& kind, int series);

std::uint64_t                                      total();
std::vector<std::pair<std::string, std::uint64_t>> perKind(); // most patted first
Best                                               best();

} // namespace patpat::stats

#pragma once
// The settings, and their page in LeviLauncher's mod menu.

#include <atomic>
#include <filesystem>
#include <string>
#include <string_view>

namespace patpat {

// Changed from the menu while the game reads them.
struct Settings {
    std::atomic<bool> enabled{true}; // the module's own switch in the menu; the launcher remembers it

    std::atomic<bool> hand{true};
    std::atomic<int>  handSize{100};  // percent
    std::atomic<int>  handHeight{0};  // hundredths of a block above the usual place
    std::atomic<bool> hideBehindWalls{true};
    std::atomic<bool> squash{true};
    std::atomic<int>  squashDepth{42}; // hundredths of a block
    std::atomic<int>  length{100};     // percent of what the animation takes
    std::atomic<bool> swing{true};

    std::atomic<bool> series{false};
    std::atomic<bool> seriesCounter{true};

    std::atomic<bool> sync{true};

    std::atomic<bool> sound{true};
    std::atomic<int>  volume{100}; // percent

    std::atomic<bool> requireSneak{true};
    std::atomic<bool> requireEmptyHand{true};
    std::atomic<bool> patPlayers{true};

    std::atomic<bool> status{false};
};

Settings& settings();

namespace menu {

constexpr std::string_view kModule = "patpat"; // its id in the launcher

// Reads the saved settings and puts the page into the mod menu.
void create(std::filesystem::path const& directory, std::string const& modId, bool russian);

// The number of the animation (see Animations.h) this kind of mob is patted with.
int animationFor(std::string const& kind);

// Whether the player doesn't want to pat this kind of mob.
bool isNeverPatted(std::string const& kind);

// A mob of this kind was patted: a new one gets into the menu. The menu and the statistics are brought up to date a
// little later, once the player stops patting.
void patted(std::string const& kind);

// The page's description for the launcher.
std::string schema(bool russian);

// A setting as the menu sends it. False if there is no such setting or the value makes no sense.
bool apply(std::string_view key, std::string_view value);

void load(std::filesystem::path const& file);
void save();

} // namespace menu

} // namespace patpat

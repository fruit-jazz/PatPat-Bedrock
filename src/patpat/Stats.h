#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace patpat {

// The longest series of pats and who it was with.
struct BestSeries {
    std::string entity; // entity type
    std::string player; // the player's name if it was one
    uint64_t    count = 0;
};

// Port of PatPatClientStatsConfig: how many times the player has patted, in total, per entity type and per
// player. Saved as config/stats.json in the mod folder.
class Stats {
public:
    static Stats& getInstance();

    void load();
    void save(); // only if something changed

    // `series`: which pat of a series this is (see Series.h); `player`: the name if a player was patted.
    void count(std::string const& entityType, int series = 1, std::string const& player = {});

    [[nodiscard]] uint64_t total() const;
    // Entity types by pats, most patted first.
    [[nodiscard]] std::vector<std::pair<std::string, uint64_t>> perEntity() const;
    // Players by name, most patted first. Pats from before names were kept are only in perEntity().
    [[nodiscard]] std::vector<std::pair<std::string, uint64_t>> perPlayer() const;

    // Count zero before the first series.
    [[nodiscard]] BestSeries bestSeries() const;

private:
    mutable std::mutex              mMutex;
    uint64_t                        mTotal = 0;
    std::map<std::string, uint64_t> mPerEntity;
    std::map<std::string, uint64_t> mPerPlayer;
    BestSeries                      mBestSeries;
    int                             mUnsaved = 0; // pats since the last save
};

} // namespace patpat

#include "patpat/Stats.h"

#include <algorithm>

#include "nlohmann/json.hpp"

#include "ll/api/io/FileUtils.h"

#include "patpat/Faces.h"
#include "patpat/PatPat.h"
#include "patpat/Series.h"

namespace patpat {

namespace {

// Saved every this many pats, and when the player leaves the world or the game closes.
constexpr int kSaveEvery = 10;

// Name -> count from a JSON object.
void readCounts(nlohmann::json const& json, char const* key, std::map<std::string, uint64_t>& counts) {
    if (auto it = json.find(key); it != json.end() && it->is_object()) {
        for (auto const& [name, count] : it->items()) {
            if (count.is_number_unsigned()) {
                counts[name] = count.get<uint64_t>();
            }
        }
    }
}

std::vector<std::pair<std::string, uint64_t>> mostFirst(std::map<std::string, uint64_t> const& counts) {
    std::vector<std::pair<std::string, uint64_t>> result(counts.begin(), counts.end());
    std::ranges::stable_sort(result, [](auto const& a, auto const& b) { return a.second > b.second; });
    return result;
}

std::filesystem::path statsPath() { return PatPat::getInstance().getSelf().getConfigDir() / "stats.json"; }

} // namespace

Stats& Stats::getInstance() {
    static Stats instance;
    return instance;
}

void Stats::load() {
    std::scoped_lock lock(mMutex);
    mTotal = 0;
    mPerEntity.clear();
    mPerPlayer.clear();
    mBestSeries = {};
    auto content = ll::file_utils::readFile(statsPath());
    if (!content) {
        return;
    }
    auto json = nlohmann::json::parse(*content, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        PatPat::getInstance().getSelf().getLogger().warn("Stats file is broken, starting over");
        return;
    }
    mTotal = json.value("totalPats", uint64_t{0});
    readCounts(json, "entities", mPerEntity);
    std::map<std::string, uint64_t> players;
    readCounts(json, "players", players);
    for (auto const& [name, count] : players) {
        // Names saved with a server's icons in them; nameless ones stay counted under players only.
        if (auto clean = faces::cleanName(name); !clean.empty()) {
            mPerPlayer[clean] += count;
        }
    }
    if (auto it = json.find("bestSeries"); it != json.end() && it->is_object()) {
        mBestSeries = {it->value("entity", std::string{}), faces::cleanName(it->value("player", std::string{})),
                       it->value("count", uint64_t{0})};
    }
}

void Stats::save() {
    std::scoped_lock lock(mMutex);
    if (mUnsaved == 0) {
        return;
    }
    nlohmann::ordered_json json{{"totalPats", mTotal}, {"entities", mPerEntity}, {"players", mPerPlayer}};
    if (mBestSeries.count > 0) {
        json["bestSeries"] = {{"count", mBestSeries.count}, {"entity", mBestSeries.entity}};
        if (!mBestSeries.player.empty()) {
            json["bestSeries"]["player"] = mBestSeries.player;
        }
    }
    if (ll::file_utils::writeFile(statsPath(), json.dump(4))) {
        mUnsaved = 0;
    }
}

void Stats::count(std::string const& entityType, int series, std::string const& player) {
    bool saveNow;
    {
        std::scoped_lock lock(mMutex);
        ++mTotal;
        ++mPerEntity[entityType];
        if (!player.empty()) {
            ++mPerPlayer[player];
        }
        if (series >= patpat::series::kShownFrom && static_cast<uint64_t>(series) > mBestSeries.count) {
            mBestSeries = {entityType, player, static_cast<uint64_t>(series)};
        }
        saveNow = ++mUnsaved >= kSaveEvery;
    }
    if (saveNow) {
        save();
    }
}

BestSeries Stats::bestSeries() const {
    std::scoped_lock lock(mMutex);
    return mBestSeries;
}

uint64_t Stats::total() const {
    std::scoped_lock lock(mMutex);
    return mTotal;
}

std::vector<std::pair<std::string, uint64_t>> Stats::perEntity() const {
    std::scoped_lock lock(mMutex);
    return mostFirst(mPerEntity);
}

std::vector<std::pair<std::string, uint64_t>> Stats::perPlayer() const {
    std::scoped_lock lock(mMutex);
    return mostFirst(mPerPlayer);
}

} // namespace patpat

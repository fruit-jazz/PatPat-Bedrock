#include "Stats.h"

#include "Files.h"
#include "Series.h"

#include <algorithm>
#include <charconv>
#include <map>
#include <mutex>
#include <string_view>

namespace patpat::stats {
namespace {

constexpr std::string_view kTotal = "total", kBest = "best:", kKind = "mob:"; // the last two go before a kind

std::mutex                           gMutex;
std::filesystem::path                gFile;
std::uint64_t                        gTotal = 0;
std::map<std::string, std::uint64_t> gKinds;
Best                                 gBest;
bool                                 gChanged = false;

} // namespace

void load(std::filesystem::path const& file) {
    std::scoped_lock lock(gMutex);
    gFile    = file;
    gTotal   = 0;
    gBest    = {};
    gChanged = false;
    gKinds.clear();
    files::read(file, [](std::string_view key, std::string_view value) {
        std::uint64_t number = 0;
        auto const    result = std::from_chars(value.data(), value.data() + value.size(), number);
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
            return;
        }
        if (key == kTotal) {
            gTotal = number;
        } else if (key.starts_with(kBest) && key.size() > kBest.size()) {
            gBest = {std::string(key.substr(kBest.size())), number};
        } else if (key.starts_with(kKind) && key.size() > kKind.size()) {
            gKinds[std::string(key.substr(kKind.size()))] = number;
        }
    });
}

void save() {
    std::scoped_lock lock(gMutex);
    if (!gChanged || gFile.empty()) {
        return;
    }
    std::string text = std::string(kTotal) + "=" + std::to_string(gTotal) + "\n";
    if (gBest.count > 0) {
        text += std::string(kBest) + gBest.kind + "=" + std::to_string(gBest.count) + "\n";
    }
    for (auto const& [kind, count] : gKinds) {
        text += std::string(kKind) + kind + "=" + std::to_string(count) + "\n";
    }
    gChanged = !files::write(gFile, text);
}

void count(std::string const& kind, int series) {
    std::scoped_lock lock(gMutex);
    gChanged = true;
    ++gTotal;
    if (!files::isKey(kind)) {
        return;
    }
    ++gKinds[kind];
    if (series >= patpat::series::kShownFrom && static_cast<std::uint64_t>(series) > gBest.count) {
        gBest = {kind, static_cast<std::uint64_t>(series)};
    }
}

std::uint64_t total() {
    std::scoped_lock lock(gMutex);
    return gTotal;
}

std::vector<std::pair<std::string, std::uint64_t>> perKind() {
    std::scoped_lock                                   lock(gMutex);
    std::vector<std::pair<std::string, std::uint64_t>> result(gKinds.begin(), gKinds.end());
    std::ranges::stable_sort(result, [](auto const& a, auto const& b) { return a.second > b.second; });
    return result;
}

Best best() {
    std::scoped_lock lock(gMutex);
    return gBest;
}

} // namespace patpat::stats

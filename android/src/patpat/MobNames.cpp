#include "MobNames.h"

#include <algorithm>

namespace patpat {
namespace {

struct MobName {
    std::string_view kind, english, russian;
};
constexpr MobName kNames[] = {
    {"player", "Players", "Игроки"},
#include "generated/MobNames.inc"
};

} // namespace

std::vector<std::string> knownKinds() {
    std::vector<std::string> kinds;
    for (auto const& name : kNames) {
        kinds.emplace_back(name.kind);
    }
    return kinds;
}

std::string mobName(std::string_view kind, bool russian) {
    for (auto const& name : kNames) {
        if (name.kind == kind) {
            return std::string(russian ? name.russian : name.english);
        }
    }
    std::string text(kind.substr(kind.find(':') + 1));
    std::ranges::replace(text, '_', ' ');
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') {
        text[0] = static_cast<char>(text[0] - 'a' + 'A');
    }
    return text;
}

} // namespace patpat

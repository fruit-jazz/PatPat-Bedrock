// The scanner follows the one in BedrockTools (MIT, see LICENSE.BedrockTools): one pass over the code, where
// each instruction is looked up among the patterns' first fully known instructions.
#include "Signatures.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <link.h>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace game {
namespace {

constexpr auto kCount = static_cast<std::size_t>(Sig::Count);

struct Definition {
    std::string_view name;
    std::string_view pattern;
    int              adjustment;
};

constexpr std::array<Definition, kCount> kDefinitions{{
#include "Patterns.inc"
}};

struct Pattern {
    std::vector<int> bytes; // -1 is "any"
    std::size_t      anchorOffset = 0;
    std::uint32_t    anchor       = 0;
};

std::array<std::uintptr_t, kCount> gFound{};
std::array<bool, kCount>           gDuplicate{};
std::uintptr_t                     gCodeBegin = 0, gCodeEnd = 0, gBase = 0;

Pattern compile(std::string_view text) {
    Pattern pattern;
    while (!text.empty()) {
        auto const end   = text.find(' ');
        auto const token = text.substr(0, end);
        int        value = -1;
        if (token != "?") {
            std::from_chars(token.data(), token.data() + token.size(), value, 16);
        }
        pattern.bytes.push_back(value);
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    for (std::size_t i = 0; i + 4 <= pattern.bytes.size(); i += 4) {
        auto const* b = &pattern.bytes[i];
        if (b[0] >= 0 && b[1] >= 0 && b[2] >= 0 && b[3] >= 0) {
            pattern.anchor       = static_cast<std::uint32_t>(b[0] | b[1] << 8 | b[2] << 16) | static_cast<std::uint32_t>(b[3]) << 24;
            pattern.anchorOffset = i;
            break;
        }
    }
    return pattern;
}

struct Scan {
    std::array<Pattern, kCount>                         patterns;
    std::unordered_multimap<std::uint32_t, std::size_t> byAnchor;
    std::vector<bool>                                   maybe = std::vector<bool>(1U << 16);
    bool                                                seen  = false;

    static std::uint16_t bucket(std::uint32_t word) { return static_cast<std::uint16_t>(word ^ (word >> 16)); }

    Scan() {
        for (std::size_t i = 0; i < kCount; ++i) {
            patterns[i] = compile(kDefinitions[i].pattern);
            byAnchor.emplace(patterns[i].anchor, i);
            maybe[bucket(patterns[i].anchor)] = true;
        }
    }

    void segment(std::uintptr_t start, std::size_t size) {
        auto const* code = reinterpret_cast<std::uint8_t const*>(start);
        for (std::size_t offset = 0; offset + 4 <= size; offset += 4) {
            std::uint32_t word;
            std::memcpy(&word, code + offset, 4);
            if (!maybe[bucket(word)]) {
                continue;
            }
            auto [it, last] = byAnchor.equal_range(word);
            for (; it != last; ++it) {
                auto const& pattern = patterns[it->second];
                if (offset < pattern.anchorOffset || pattern.bytes.size() > size - (offset - pattern.anchorOffset)) {
                    continue;
                }
                auto const* first = code + offset - pattern.anchorOffset;
                bool        same  = true;
                for (std::size_t i = 0; same && i < pattern.bytes.size(); ++i) {
                    same = pattern.bytes[i] < 0 || pattern.bytes[i] == first[i];
                }
                if (!same) {
                    continue;
                }
                if (gFound[it->second] != 0) {
                    gDuplicate[it->second] = true;
                }
                gFound[it->second] = reinterpret_cast<std::uintptr_t>(first) + kDefinitions[it->second].adjustment;
            }
        }
    }
};

int visit(dl_phdr_info* info, std::size_t, void* data) {
    std::string_view const path = info->dlpi_name != nullptr ? info->dlpi_name : "";
    if (path.substr(path.find_last_of('/') + 1) != "libminecraftpe.so") {
        return 0;
    }
    auto& scan = *static_cast<Scan*>(data);
    scan.seen  = true;
    gBase      = info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        auto const& header = info->dlpi_phdr[i];
        if (header.p_type != PT_LOAD || (header.p_flags & (PF_X | PF_R)) != (PF_X | PF_R)) {
            continue;
        }
        std::uintptr_t const start = info->dlpi_addr + header.p_vaddr;
        gCodeBegin                 = gCodeBegin == 0 ? start : std::min(gCodeBegin, start);
        gCodeEnd                   = std::max<std::uintptr_t>(gCodeEnd, start + header.p_filesz);
        scan.segment(start, header.p_filesz);
    }
    return 1;
}

} // namespace

bool findSignatures() {
    gFound.fill(0);
    gDuplicate.fill(false);
    gCodeBegin = gCodeEnd = 0;
    Scan scan;
    dl_iterate_phdr(visit, &scan);
    for (std::size_t i = 0; i < kCount; ++i) {
        if (gDuplicate[i]) {
            gFound[i] = 0;
        }
    }
    return scan.seen;
}

std::uintptr_t address(Sig sig) { return gFound[static_cast<std::size_t>(sig)]; }

bool isGameCode(std::uintptr_t address) { return address >= gCodeBegin && address + 4 <= gCodeEnd && address % 4 == 0; }

std::uintptr_t libraryBase() { return gBase; }

int foundCount() {
    return static_cast<int>(std::count_if(gFound.begin(), gFound.end(), [](auto a) { return a != 0; }));
}

std::string missingNames() {
    std::string names;
    for (std::size_t i = 0; i < kCount; ++i) {
        if (gFound[i] == 0) {
            names += names.empty() ? "" : ", ";
            names += kDefinitions[i].name;
            names += gDuplicate[i] ? "(x2)" : "";
        }
    }
    return names;
}

} // namespace game

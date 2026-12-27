#include "Animations.h"

#include "Embed.h"

#include <algorithm>
#include <cstddef>

PATPAT_EMBED(patpat_rectangles, PATPAT_SOURCES "/patpat/generated/rectangles.bin");

namespace patpat::animations {
namespace {

#include "generated/Animations.inc"

std::span<Rect const> rectangles(int frame) {
    return {reinterpret_cast<Rect const*>(patpat_rectangles) + kFrameStarts[frame], kFrameStarts[frame + 1] - kFrameStarts[frame]};
}

} // namespace

Glyphs const& glyphs() { return kGlyphs; }

std::span<Rect const> glyph(char character, int color) {
    int const column = character >= '0' && character <= '9' ? character - '0' + 1 : 0;
    return rectangles(kGlyphs.firstFrame + std::clamp(color, 0, 3) * kGlyphs.columns + column);
}

std::span<Preset const> presets() { return kPresets; }

int find(std::string_view id) {
    auto const it = std::ranges::find(kPresets, id, &Preset::id);
    return it != std::end(kPresets) ? static_cast<int>(it - kPresets) : -1;
}

Look const& look(int preset, std::string_view mob) {
    auto const& [id, english, russian, author, first, count] = kPresets[std::clamp<int>(preset, 0, std::size(kPresets) - 1)];
    for (auto const& each : std::span(kLooks).subspan(first, count)) {
        if (each.mob.empty() || each.mob == mob) {
            return each;
        }
    }
    return kLooks[0];
}

Sprite const& sprite(Look const& look) { return kSprites[look.sprite]; }

std::span<Rect const> frame(Look const& look, int index) {
    auto const& [first, frames, width, height] = sprite(look);
    return rectangles(first + std::clamp(index, 0, frames - 1));
}

} // namespace patpat::animations

#pragma once
// What can show up over a patted mob: the hand and PatPat's collection. Made by tools/make_animations.py.

#include <cstdint>
#include <span>
#include <string_view>

namespace patpat::animations {

// A part of a picture in one colour, in cells of its sprite.
struct Rect {
    std::uint8_t x, y, w, h, r, g, b;
};
static_assert(sizeof(Rect) == 7);

struct Sprite {
    int firstFrame, frames;
    int width, height; // in cells
};

struct PatSound {
    int   first, count; // which files, one of them is picked at random
    float minPitch, maxPitch, volume;
};

struct Look {
    std::string_view mob; // for this kind of mob only; empty for all
    int              sprite;
    float            durationMs;
    float            width, height;   // relative to the hand; negative ones mirror
    float            right, up, away; // blocks, as the viewer sees it
    PatSound         sound;
};

struct Preset {
    std::string_view id, english, russian, author;
    int              first, count; // its looks
};

std::span<Preset const> presets(); // the first one is the usual hand
int                     find(std::string_view id); // -1 if there is no such preset

// What a preset does to this kind of mob. Some are for a few kinds only: the others get the hand.
Look const& look(int preset, std::string_view mob);

// A character of the series counter, "x" or a digit, in one of its four colours.
struct Glyphs {
    int firstFrame, columns;
    int width, height; // of one, in cells
};
Glyphs const&         glyphs();
std::span<Rect const> glyph(char character, int color);

Sprite const&         sprite(Look const& look);
std::span<Rect const> frame(Look const& look, int index);

} // namespace patpat::animations

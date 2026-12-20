#pragma once

#include <span>
#include <string_view>

class MinecraftUIRenderContext;

// The drawing primitives of PatPat's settings menu, in the game's GUI units; Canvas.h builds on them.
// The way they reach the renderer follows Lamium's widgets
// (https://github.com/amatouhake/Lamium, LGPL-3.0, copyright 2026 amatouhake).

namespace patpat::ui {

struct Rgb {
    float r, g, b;
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    [[nodiscard]] bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    [[nodiscard]] Rect inset(float by) const { return {x + by, y + by, w - by * 2, h - by * 2}; }
};

// Rectangles of one colour, drawn together.
void  fillRects(MinecraftUIRenderContext&, std::span<Rect const> areas, Rgb color, float opacity);
float textWidth(MinecraftUIRenderContext&, std::string_view text, float scale);
// One line of text with a soft shadow. Text is batched: it ends up above all shapes until flushText.
void drawText(MinecraftUIRenderContext&, float x, float y, std::string_view text, Rgb color, float opacity, float scale);
// A part of a resource pack's texture, or of one the mod made ("raw:" and its name); `uv` is in fractions of it.
// Draws nothing and returns false while the texture is loading or missing.
bool drawTexture(MinecraftUIRenderContext&, std::string_view texture, Rect const& area, Rect const& uv, float opacity);

} // namespace patpat::ui

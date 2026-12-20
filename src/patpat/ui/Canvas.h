#pragma once

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "patpat/ui/Draw.h"

// What the settings menu is drawn with, on top of the few primitives in Draw.h: pixel-stepped round corners,
// one-colour pixel icons, fitted text, and clipping and fading for the scrolled pages.

namespace patpat::ui {

namespace palette {
inline constexpr Rgb window{.082F, .075F, .102F}, sidebar{.110F, .098F, .137F}, card{.145F, .129F, .180F},
    cardHover{.188F, .169F, .235F}, stage{.063F, .055F, .082F}, line{.235F, .212F, .290F}, white{1, 1, 1},
    text{.965F, .949F, .980F}, dim{.690F, .655F, .745F}, faint{.463F, .427F, .525F}, accent{1.F, .494F, .659F},
    accentDeep{.643F, .243F, .400F}, off{.275F, .251F, .333F}, danger{1.F, .400F, .420F};
} // namespace palette

// A one-colour picture: '#' is a filled pixel.
struct Icon {
    std::initializer_list<std::string_view> rows;
};

class Canvas {
public:
    explicit Canvas(MinecraftUIRenderContext& context) : mContext(context) {}

    float               opacity = 1; // of everything drawn
    std::optional<Rect> clip;        // shapes and pictures are cut at it, text fades out across it

    void rect(Rect const& area, Rgb color, float alpha = 1) { rects({&area, 1}, color, alpha); }
    void rects(std::span<Rect const> areas, Rgb color, float alpha = 1);
    // A rectangle with corners stepped like a pixel-art circle, radius 0 to 4.
    void round(Rect const& area, Rgb color, float alpha = 1, int radius = 2);
    void icon(Icon const& icon, float x, float y, Rgb color, float alpha = 1, float pixel = 1);
    // False while the texture is still loading.
    bool image(std::string_view texture, Rect const& area, float alpha = 1, Rect const& uv = {0, 0, 1, 1});

    [[nodiscard]] float width(std::string_view text, float scale = 1) { return textWidth(mContext, text, scale); }
    // One line; cut with "..." when maxWidth is given and the text is longer.
    void text(float x, float y, std::string text, Rgb color, float alpha = 1, float scale = 1, float maxWidth = 0);
    void textCenter(float centerX, float y, std::string text, Rgb color, float alpha = 1, float scale = 1,
                    float maxWidth = 0);
    void textRight(float right, float y, std::string const& text, Rgb color, float alpha = 1, float scale = 1);
    // Splits the text into lines of at most maxWidth; the last allowed line is cut with "...".
    std::vector<std::string> wrap(std::string_view text, float maxWidth, size_t maxLines);

private:
    std::string fit(std::string text, float maxWidth, float scale);

    MinecraftUIRenderContext& mContext;
};

inline Rgb mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

} // namespace patpat::ui

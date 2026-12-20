#include "patpat/ui/Canvas.h"

#include <array>

namespace patpat::ui {

namespace {

// How far each row from the edge is inset, for every corner radius.
constexpr std::array<std::array<float, 4>, 5> kCorners{{{0, 0, 0, 0}, {1, 0, 0, 0}, {2, 1, 0, 0}, {3, 1, 1, 0}, {4, 2, 1, 1}}};

Rect intersect(Rect const& a, Rect const& b) {
    float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::min(a.x + a.w, b.x + b.w) - x, std::min(a.y + a.h, b.y + b.h) - y};
}

// The game measures some Cyrillic lines a little shorter than it draws them.
constexpr float kMeasureSlack = 1.03F;

void dropLastLetter(std::string& text) {
    while (text.size() > 1 && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) {
        text.pop_back();
    }
    text.pop_back();
}

} // namespace

void Canvas::rects(std::span<Rect const> areas, Rgb color, float alpha) {
    alpha *= opacity;
    if (alpha <= .004F) {
        return;
    }
    std::vector<Rect> visible;
    visible.reserve(areas.size());
    for (auto area : areas) {
        if (clip) {
            area = intersect(area, *clip);
        }
        if (area.w > 0 && area.h > 0) {
            visible.push_back(area);
        }
    }
    if (!visible.empty()) {
        fillRects(mContext, visible, color, alpha);
    }
}

void Canvas::round(Rect const& area, Rgb color, float alpha, int radius) {
    radius = std::clamp(radius, 0, std::min(4, static_cast<int>(std::min(area.w, area.h) / 2)));
    std::vector<Rect> strips;
    auto const&       corner = kCorners[radius];
    for (int i = 0; i < radius;) { // rows with the same inset make one strip
        int end = i + 1;
        while (end < radius && corner[end] == corner[i]) {
            ++end;
        }
        float inset = corner[i], from = static_cast<float>(i), tall = static_cast<float>(end - i);
        strips.push_back({area.x + inset, area.y + from, area.w - inset * 2, tall});
        strips.push_back({area.x + inset, area.y + area.h - from - tall, area.w - inset * 2, tall});
        i = end;
    }
    float edge = static_cast<float>(radius);
    strips.push_back({area.x, area.y + edge, area.w, area.h - edge * 2});
    rects(strips, color, alpha);
}

void Canvas::icon(Icon const& icon, float x, float y, Rgb color, float alpha, float pixel) {
    std::vector<Rect> blocks;
    float             top = y;
    for (auto row : icon.rows) {
        for (size_t at = row.find('#'); at != std::string_view::npos;) {
            size_t end = std::min(row.find_first_not_of('#', at), row.size());
            Rect   run{x + static_cast<float>(at) * pixel, top, static_cast<float>(end - at) * pixel, pixel};
            // The same run right above only gets taller: every rectangle is a draw call.
            auto above = std::ranges::find_if(blocks, [&](Rect const& each) {
                return each.x == run.x && each.w == run.w && each.y + each.h == run.y;
            });
            if (above != blocks.end()) {
                above->h += pixel;
            } else {
                blocks.push_back(run);
            }
            at = row.find('#', end);
        }
        top += pixel;
    }
    rects(blocks, color, alpha);
}

bool Canvas::image(std::string_view texture, Rect const& area, float alpha, Rect const& uv) {
    Rect shown = clip ? intersect(area, *clip) : area;
    if (shown.w <= 0 || shown.h <= 0 || alpha * opacity <= .004F) {
        return true;
    }
    Rect part{
        uv.x + uv.w * (shown.x - area.x) / area.w,
        uv.y + uv.h * (shown.y - area.y) / area.h,
        uv.w * shown.w / area.w,
        uv.h * shown.h / area.h,
    };
    return drawTexture(mContext, texture, shown, part, alpha * opacity);
}

std::string Canvas::fit(std::string text, float maxWidth, float scale) {
    maxWidth /= kMeasureSlack;
    if (maxWidth <= 0 || width(text, scale) <= maxWidth) {
        return text;
    }
    while (!text.empty()) {
        dropLastLetter(text);
        while (!text.empty() && text.back() == ' ') {
            text.pop_back();
        }
        if (width(text + "...", scale) <= maxWidth) {
            return text + "...";
        }
    }
    return {};
}

void Canvas::text(float x, float y, std::string text, Rgb color, float alpha, float scale, float maxWidth) {
    alpha *= opacity;
    if (clip) {
        // Text can't be cut, so a line fades away as it leaves the page.
        float above = clip->y - y, below = y + 8 * scale - (clip->y + clip->h);
        alpha *= std::clamp(1 - (std::max(above, below) + 1) / 3, 0.F, 1.F);
    }
    if (alpha <= .02F) {
        return;
    }
    text = fit(std::move(text), maxWidth, scale);
    if (!text.empty()) {
        drawText(mContext, x, y, text, color, alpha, scale);
    }
}

void Canvas::textCenter(float centerX, float y, std::string text, Rgb color, float alpha, float scale, float maxWidth) {
    text = fit(std::move(text), maxWidth, scale);
    this->text(centerX - (width(text, scale) - scale) / 2, y, text, color, alpha, scale);
}

void Canvas::textRight(float right, float y, std::string const& text, Rgb color, float alpha, float scale) {
    this->text(right - width(text, scale) + scale, y, text, color, alpha, scale);
}

std::vector<std::string> Canvas::wrap(std::string_view text, float maxWidth, size_t maxLines) {
    std::vector<std::string> lines;
    std::string              line;
    for (size_t at = 0; at < text.size();) {
        size_t      end = std::min(text.find(' ', at), text.size());
        std::string word{text.substr(at, end - at)};
        auto        longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(longer) * kMeasureSlack > maxWidth) {
            if (lines.size() + 1 == maxLines) {
                lines.push_back(fit(line + " " + std::string{text.substr(at)}, maxWidth, 1));
                return lines;
            }
            lines.push_back(fit(std::move(line), maxWidth, 1));
            line = std::move(word);
        } else {
            line = std::move(longer);
        }
        at = end + 1;
    }
    if (!line.empty()) {
        lines.push_back(fit(std::move(line), maxWidth, 1));
    }
    return lines;
}

} // namespace patpat::ui

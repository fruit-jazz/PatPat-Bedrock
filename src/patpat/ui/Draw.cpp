#include "patpat/ui/Draw.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <unordered_map>

#include "mc/client/game/IClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/gui/CaretMeasureData.h"
#include "mc/client/gui/Font.h"
#include "mc/client/gui/FontHandle.h"
#include "mc/client/gui/FontRepository.h"
#include "mc/client/gui/TextAlignment.h"
#include "mc/client/gui/TextMeasureData.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/math/Color.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/input/RectangleArea.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/renderer/TextureLoadState.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"

namespace patpat::ui {

namespace {

constexpr mce::Color kWhite{1.F, 1.F, 1.F, 1.F};

mce::Color color(Rgb value) { return {value.r, value.g, value.b, 1.F}; }

Font& defaultFont(MinecraftUIRenderContext& context) {
    IClientInstance& client = context.mClient;
    // FontHandle::getFont is gone since 1.26.60; the handle still holds the font itself.
    FontHandle                   handle = client.getMinecraftGame_DEPRECATED().getFontRepository()->getFontFromFontType("default");
    std::shared_ptr<Font> const& font   = handle.mDefaultFont;
    return *font; // the font repository keeps it alive
}

void drawRun(MinecraftUIRenderContext& context, Font& font, float x, float y, float width, std::string_view text, Rgb value,
             float opacity, float scale) {
    auto constexpr         align = ::ui::TextAlignment::Left;
    TextMeasureData const  measureData{scale, 0.0F, false, false, false, align};
    CaretMeasureData const caret{-1, false};
    context.drawText(font, RectangleArea{x, x + width, y, y + 14 * scale}, std::string{text}, color(value), opacity, align,
                     measureData, caret);
}

} // namespace

void fillRects(MinecraftUIRenderContext& context, std::span<Rect const> areas, Rgb value, float opacity) {
    static HashedString const material{"ui_fillColor"};
    for (auto const& area : areas) {
        context.fillRectangle(RectangleArea{area.x, area.x + area.w, area.y, area.y + area.h}, color(value),
                              std::clamp(opacity, 0.F, 1.F));
        context.flushImages(kWhite, 1, material);
    }
}

float textWidth(MinecraftUIRenderContext& context, std::string_view text, float scale) {
    return static_cast<float>(defaultFont(context).getLineLength(text, 1.0F, false)) * scale;
}

void drawText(MinecraftUIRenderContext& context, float x, float y, std::string_view text, Rgb value, float opacity,
              float scale) {
    auto& font = defaultFont(context);
    // The game cuts text at its rectangle, so leave plenty of room: the menu has already made it fit.
    float width = static_cast<float>(font.getLineLength(text, 1.0F, false)) * scale * 1.2F + 20;
    // A shadow half a unit away reads cleaner than the engine's one-unit shadow.
    drawRun(context, font, x + .5F, y + .5F, width, text, Rgb{value.r * .25F, value.g * .25F, value.b * .25F}, opacity, scale);
    drawRun(context, font, x, y, width, text, value, opacity, scale);
}

bool drawTexture(MinecraftUIRenderContext& context, std::string_view texture, Rect const& area, Rect const& uv,
                 float opacity) {
    bool runtime = texture.starts_with("raw:"); // made by the mod, such as faces
    auto pointer = context.getTexture(
        runtime ? ResourceLocation(Core::PathView(texture.substr(4)), ResourceFileSystem::Raw)
                : ResourceLocation(Core::PathView(texture)),
        false
    );
    std::shared_ptr<BedrockTextureData const> const& data = pointer.mClientTexture;
    if (!data) {
        return false;
    }
    // While a texture is still loading the game hands out its purple and black "missing" texture.
    // Skip it until it is ready; if the state never says so, draw it anyway after a while.
    IsMissingTexture missing = data->mIsMissingTexture;
    if (missing == IsMissingTexture::Yes) {
        return false;
    }
    TextureLoadState state = data->mTextureLoadState;
    if (!runtime && (static_cast<uchar>(state) & static_cast<uchar>(TextureLoadState::LoadedBit)) == 0) {
        static std::unordered_map<std::string, std::chrono::steady_clock::time_point> firstSeen;
        auto now   = std::chrono::steady_clock::now();
        auto first = firstSeen.try_emplace(std::string{texture}, now).first->second;
        if (now - first < std::chrono::seconds(2)) {
            return false;
        }
    }
    static HashedString const material{"ui_textured_and_glcolor"};
    context.drawImage(*data->mClientTexture, glm::vec2{area.x, area.y}, glm::vec2{area.w, area.h}, glm::vec2{uv.x, uv.y},
                      glm::vec2{uv.w, uv.h}, false);
    context.flushImages(kWhite, std::clamp(opacity, 0.F, 1.F), material);
    return true;
}

} // namespace patpat::ui

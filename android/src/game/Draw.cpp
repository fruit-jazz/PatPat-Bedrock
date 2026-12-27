// How the game's Tessellator and materials are called follows BedrockTools (MIT, see LICENSE.BedrockTools).
#include "Draw.h"

#include "Signatures.h"

#include <array>
#include <cstring>
#include <string_view>

namespace game {
namespace {

struct HashedString {
    explicit constexpr HashedString(std::string_view text) : hash(hashOf(text)), data(text.data()), size(text.size()) {}
    std::uint64_t       hash;
    char const*         data;
    std::size_t         size;
    std::uint64_t       padding   = 0;
    std::uint32_t       kind      = 1;
    std::uint32_t       reserved  = 0;
    HashedString const* lastMatch = nullptr; // the game writes here, even through a const pointer
};
static_assert(sizeof(HashedString) == 0x30);

// mce::MaterialPtr. Never released: the material lives as long as the game does.
struct MaterialPtr {
    void* pointer[2]{};
};

// The address an adrp/add pair, or a lone adr, puts in a register.
std::uintptr_t addressLoadedAt(std::uintptr_t code) {
    std::uint32_t words[2];
    std::memcpy(words, reinterpret_cast<void const*>(code), sizeof(words));
    auto immediate = static_cast<std::int64_t>(((words[0] >> 29) & 3U) | ((words[0] >> 3) & 0x1FFFFCU));
    if (immediate >= 0x100000) {
        immediate -= 0x200000;
    }
    if ((words[0] & 0x9F000000U) == 0x10000000U) {
        return code + static_cast<std::uintptr_t>(immediate);
    }
    if ((words[0] & 0x9F000000U) != 0x90000000U || (words[1] & 0xFFC00000U) != 0x91000000U
        || ((words[1] >> 5) & 31U) != (words[0] & 31U)) {
        return 0;
    }
    return (code & ~std::uintptr_t{4095}) + static_cast<std::uintptr_t>(immediate * 4096) + ((words[1] >> 10) & 4095U);
}

// The game's materials for plain colours, by their names in its ui.material and ui3D.material.
class ColorMaterial {
public:
    explicit constexpr ColorMaterial(std::string_view name) : mName(name) {}

    void* get() {
        if (mPointer.pointer[0] == nullptr && mWait-- <= 0) {
            mWait = 60;
            find();
        }
        return mPointer.pointer[0] != nullptr ? &mPointer : nullptr;
    }

private:
    void find() {
        auto get       = function<void (*)(MaterialPtr*, void*, HashedString const*)>(Sig::RenderMaterialGroupGetMaterial);
        auto groupCode = address(Sig::RenderMaterialGroupCommon);
        auto group     = groupCode != 0 ? addressLoadedAt(groupCode) : 0;
        if (get == nullptr || group == 0) {
            return;
        }
        // Not const: the game writes into it (lastMatch) while it looks for the material.
        HashedString name{mName};
        MaterialPtr  found;
        get(&found, reinterpret_cast<void*>(group + 32), &name);
        // The game may answer with an entry that has a name but no material behind it.
        struct {
            std::uint64_t hash;
            std::uint64_t name[5];
            void*         material;
        } entry{};
        if (found.pointer[0] == nullptr
            || (readMemory(found.pointer[0], &entry, sizeof(entry)) && entry.hash == name.hash && entry.material == nullptr)) {
            return;
        }
        mPointer = found;
    }

    std::string_view mName;
    MaterialPtr      mPointer;
    int              mWait = 0;
};

// The game multiplies everything drawn by a colour that is left over from whatever was drawn before.
class WhiteShaderColor {
public:
    explicit WhiteShaderColor(void* screenContext) : mHolder(at<std::byte*>(screenContext, 0x30)) {
        if (mHolder != nullptr) {
            constexpr std::array<float, 4> white{1, 1, 1, 1};
            std::memcpy(mSaved.data(), mHolder, sizeof(mSaved));
            set(white);
        }
    }
    ~WhiteShaderColor() {
        if (mHolder != nullptr) {
            set(mSaved);
        }
    }
    WhiteShaderColor(WhiteShaderColor const&)            = delete;
    WhiteShaderColor& operator=(WhiteShaderColor const&) = delete;
    explicit          operator bool() const { return mHolder != nullptr; }

private:
    void set(std::array<float, 4> const& color) {
        std::memcpy(mHolder, color.data(), sizeof(color));
        mHolder[0x10] = std::byte{1};
    }
    std::byte*           mHolder;
    std::array<float, 4> mSaved{};
};

} // namespace

DrawResult drawQuads(void* screenContext, void* levelRendererPlayer, std::span<Quad const> quads, bool hideBehindWalls) {
    static auto const begin  = function<void (*)(void*, void*, int, int, int)>(Sig::TessellatorBegin);
    static auto const color  = function<void (*)(void*, float, float, float, float)>(Sig::TessellatorColor);
    static auto const vertex = function<void (*)(void*, float, float, float)>(Sig::TessellatorVertex);
    static auto const render = function<void (*)(void*, void*, void*, void*)>(Sig::MeshHelpersRenderMeshImmediately2);
    if (begin == nullptr || color == nullptr || vertex == nullptr || render == nullptr) {
        return DrawResult::NoFunctions;
    }
    if (screenContext == nullptr || levelRendererPlayer == nullptr || quads.empty()) {
        return DrawResult::NoContext;
    }
    void* tessellator = at<void*>(screenContext, 0xB0);
    if (tessellator == nullptr) {
        return DrawResult::NoContext;
    }
    // "debug" looks at the depth of what is already drawn, "ui_fill_color" doesn't.
    static ColorMaterial solid("debug"), flat("ui_fill_color");
    void*                material = hideBehindWalls ? solid.get() : nullptr;
    auto const           result   = material != nullptr ? DrawResult::Drawn : DrawResult::DrawnThroughWalls;
    if (material == nullptr) {
        material = flat.get();
    }
    if (material == nullptr) {
        return DrawResult::NoMaterial;
    }
    WhiteShaderColor white(screenContext);
    if (!white) {
        return DrawResult::NoContext;
    }

    constexpr int kQuadList = 1;
    begin(tessellator, nullptr, kQuadList, static_cast<int>(quads.size()) * 8, 0);
    for (auto const& quad : quads) {
        color(tessellator, quad.r, quad.g, quad.b, 1);
        // Both ways round, so it shows whichever side the material hides.
        for (int i : {0, 1, 2, 3, 3, 2, 1, 0}) {
            vertex(tessellator, quad.corners[i].x, quad.corners[i].y, quad.corners[i].z);
        }
    }
    alignas(8) std::byte meshData[0x58]{};
    render(screenContext, tessellator, material, meshData);
    return result;
}

} // namespace game

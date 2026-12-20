#pragma once

#include <filesystem>
#include <string>
#include <vector>

class Actor;
class Player;

namespace patpat {

// One pat animation: the hand sprite, its timing and its sound.
struct Animation {
    std::string id         = "patpat:hand"; // where it comes from, for logs
    float       durationMs = 240.0F;
    float       offsetY    = 0.0F; // extra height of the hand, blocks
    std::string sound      = "patpat.pat";
    // The sprite of the hand drawn as a quad (Hooks.cpp): a strip of `frames` frames side by side.
    std::string texture = "textures/patpat/hand";
    int         frames  = 5;
    float       scaleX  = 1.0F; // quad size relative to the default hand; negative mirrors the sprite
    float       scaleY  = 1.0F;
    float       offsetX = 0.0F; // blocks along the screen (right, away from the viewer) for the quad
    float       offsetZ = 0.0F;
    float       volume     = 1.0F;
    float       minPitch   = 1.0F;
    float       maxPitch   = 1.0F;
};

// A ready-made animation set from PatPat's built-in collection (patpat/collection/<id>/).
struct AnimationPreset {
    std::string id;
    std::string nameEn, nameRu;
    std::string author;
    std::string license;
    std::string url;
};

// Custom animations, in the format of the Java mod (see README):
// a pack's patpat/animations/*.json picks a texture, frames, duration and sound for some mobs.
class AnimationRegistry {
public:
    static AnimationRegistry& getInstance();

    // bundledPack: PatPat's own pack in the mod folder (built-in animations and the collection).
    // dataDir: the game's "Minecraft Bedrock" folder, to find the player's active packs.
    void load(std::filesystem::path const& bundledPack, std::filesystem::path const& dataDir);
    // Reads the packs again, e.g. when a world is joined after the player changed their packs.
    void reload();

    // The animation for patting `target`: the one picked for this mob in the settings, then the player's
    // packs, then PatPat's built-in ones, then the collection preset picked for everyone, then the default hand.
    [[nodiscard]] Animation const& choose(Actor const& target, Player const* whoPats) const;

    [[nodiscard]] std::vector<AnimationPreset> const& presets() const { return mPresets; }

    // What a preset looks like, for the settings menu; the default hand for an empty or unknown id.
    [[nodiscard]] Animation const& preview(std::string const& presetId) const;

private:
    struct PlayerMatch {
        std::string name, uuid;
    };
    struct EntityMatch {
        std::string              id; // normalized entity id or "all"
        std::string              name, uuid;
        std::vector<PlayerMatch> from; // empty: patted by anyone
    };
    struct Entry {
        Animation                animation;
        int                      priority  = 0;
        bool                     blacklist = false;
        bool                     useForAll = false;
        std::vector<EntityMatch> entities;
        std::string              source; // pack/file, for logs
    };

    // Reads one pack folder's animation files, sorted the Java mod's way.
    std::vector<Entry> loadFolder(std::filesystem::path const& folder, std::filesystem::path const& packRoot,
                                  std::string const& packName);

    // A preset's animations, null for an unknown id.
    std::vector<Entry> const* presetEntries(std::string const& id) const;
    Animation const* match(std::vector<Entry> const& entries, Actor const& target, Player const* whoPats) const;

    std::vector<Entry>              mEntries; // player packs, then PatPat's own animations
    std::vector<AnimationPreset>    mPresets;
    std::vector<std::vector<Entry>> mPresetEntries; // parallel to mPresets
    Animation                       mDefault;
    std::filesystem::path           mBundledPack, mDataDir;
};

} // namespace patpat

#pragma once

#include <map>
#include <string>
#include <vector>

namespace patpat {

// Mirrors the useful parts of PatPatClientConfig from the Java mod.
// Saved as config/config.json in the mod folder.
struct Config {
    int version = 14;

    bool modEnabled      = true;
    bool debugLogEnabled = false; // log every step of a pat to the game log

    // Share pats with a server that has the PatPat Endstone plugin (sends "patpat:*" script messages).
    bool syncWithServer = true;

    // Copy the bundled resource pack into the game and enable it as a global resource pack on startup.
    bool autoInstallResourcePack = true;

    // Pat combination: right mouse button, optionally only while sneaking (Shift),
    // like the default "Shift + Right Click" binding of the original mod.
    bool requireSneak     = true;
    bool requireEmptyHand = true;
    bool patPlayers       = true;

    // Patting one mob without a break speeds up the hand and raises the pitch (see Series.h).
    bool seriesEnabled        = false; // opt-in
    bool seriesCounterEnabled = true; // "x10" next to the hand

    // Visual
    bool  handEnabled   = true;  // animated hand above the patted mob
    bool  hidingNicknameEnabled = true; // hide the mob's name tag while it is patted
    // A patted mob turns its head to whoever pats it and makes its sound: a cat purrs, a dog pants.
    bool  reactionsEnabled      = true;
    // When another player pats you, your view dips with the pat (PatPat's "camera shaking"), first person only.
    bool  cameraShakeEnabled    = true;
    bool  squishEnabled = true;  // squash the mob vertically while patting
    bool  swingHand     = true;  // swing the player's arm (also visible to others)
    float patWeight     = 0.425F; // how deep the mob gets squashed, in blocks

    // Moves the hand of every animation, in blocks: right, up, away from you (the Java mod's animationOffsets).
    float animationOffsetX = 0.0F;
    float animationOffsetY = 0.0F;
    float animationOffsetZ = 0.0F;

    // Animation from the built-in collection (patpat/collection/<id>), empty for the default hand.
    std::string animation{};
    // The same for single mobs, e.g. "minecraft:creeper": "bonk". Mobs that aren't here get `animation`.
    std::map<std::string, std::string> mobAnimations{};

    // Sounds
    bool  soundsEnabled = true;
    float soundsVolume  = 1.0F;

    // Entity type ids that can't be patted, e.g. "minecraft:ender_dragon".
    std::vector<std::string> ignoredMobs{};
};

// The animation picked for this very mob (see Config::mobAnimations), null if there is none.
inline std::string const* ownAnimation(Config const& config, std::string const& mob) {
    auto it = config.mobAnimations.find(mob);
    if (it == config.mobAnimations.end() && mob.starts_with("minecraft:")) {
        it = config.mobAnimations.find(mob.substr(10)); // written by hand without the namespace
    }
    return it == config.mobAnimations.end() ? nullptr : &it->second;
}

} // namespace patpat

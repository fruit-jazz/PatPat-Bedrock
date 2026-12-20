#pragma once

#include <algorithm>
#include <cmath>

// Pat series: patting one mob without a break makes the hand faster, the sound higher and a counter grow
// next to the hand. Shared by the world (PatManager, Hooks) and the menu's preview.

namespace patpat::series {

inline constexpr float kGapMs     = 900;  // a longer break ends the series
inline constexpr int   kShownFrom = 3;    // the counter appears with this pat
inline constexpr float kMaxSpeed  = 2;    // reached after kRampPats pats
inline constexpr int   kRampPats  = 30;

inline float speed(int count) {
    return 1 + (kMaxSpeed - 1) * std::clamp(static_cast<float>(count - 1) / kRampPats, 0.0F, 1.0F);
}

inline float pitch(float speed) { return 1 + (speed - 1) * .5F; }

// The counter's sprite: a grid of "x0123456789" in a row for every tier.
inline constexpr auto  kTexture = "textures/patpat/series";
inline constexpr int   kColumns = 11, kTiers = 4;
inline constexpr float kGlyphAspect = 7.0F / 9.0F;                         // width to height
inline constexpr float kGlyphU = 7.0F / 8.0F, kGlyphV = 9.0F / 10.0F;      // the rest of a cell is padding

inline int tier(int count) { return count >= 100 ? 3 : count >= 50 ? 2 : count >= 20 ? 1 : 0; }

// Size of the counter: it jumps with every pat, more so when the colour changes, and shrinks away at the end.
inline float pop(int count, float sinceMs) {
    bool  milestone = tier(count) != tier(count - 1);
    float hit       = std::max(0.0F, 1 - sinceMs / (milestone ? 260.0F : 140.0F));
    float leaving   = std::clamp((kGapMs - sinceMs) / 160, 0.0F, 1.0F);
    return (1 + (milestone ? .8F : .25F) * hit) * leaving;
}

} // namespace patpat::series

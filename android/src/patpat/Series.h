#pragma once
// Pat series: patting one mob without a break makes the animation faster, the sound higher and a counter grow next to
// it. Same numbers as in PatPat for Windows.

#include <algorithm>

namespace patpat::series {

inline constexpr float kGapMs     = 900; // a longer break ends the series
inline constexpr int   kShownFrom = 3;   // the counter appears with this pat
inline constexpr float kMaxSpeed  = 2;   // reached after kRampPats pats
inline constexpr int   kRampPats  = 30;

inline float speed(int count) {
    return 1 + (kMaxSpeed - 1) * std::clamp(static_cast<float>(count - 1) / kRampPats, 0.F, 1.F);
}

inline float pitch(float speed) { return 1 + (speed - 1) * .5F; }

// The colour of the counter.
inline int tier(int count) { return count >= 100 ? 3 : count >= 50 ? 2 : count >= 20 ? 1 : 0; }

// Size of the counter: it jumps with every pat, more so when the colour changes, and shrinks away at the end.
inline float pop(int count, float sinceMs) {
    bool const  milestone = tier(count) != tier(count - 1);
    float const hit       = std::max(0.F, 1 - sinceMs / (milestone ? 260.F : 140.F));
    float const leaving   = std::clamp((kGapMs - sinceMs) / 160, 0.F, 1.F);
    return (1 + (milestone ? .8F : .25F) * hit) * leaving;
}

} // namespace patpat::series

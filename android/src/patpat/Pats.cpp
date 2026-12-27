#include "Pats.h"

#include "Series.h"
#include "Settings.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <numbers>
#include <span>
#include <string>

namespace patpat::pats {
namespace {

using animations::Look;

using Clock = std::chrono::steady_clock;

constexpr float kRepeatMs     = 90; // tapping faster than this doesn't restart the pat
constexpr float kHandHalfSize = 0.425F;
constexpr float kNameTagAbove = 0.5F;
constexpr float kHandAbove    = 0.11F;

struct Pat {
    void*             mob;
    Look const*       look;
    float             durationMs;
    game::AABB        bounds;
    Clock::time_point started;
    float             part  = 1; // of its last step, where it was drawn in that frame
    std::uint64_t     frame  = 0;
    bool              isSelf = false;
};

std::mutex       gMutex;
std::vector<Pat> gPats;
std::uint64_t    gFrame = 1;

// The mob patted without a break.
struct Series {
    void*             mob   = nullptr;
    int               count = 0;
    game::AABB        bounds{};
    Clock::time_point last{};
} gSeries;

constexpr std::chrono::duration<float, std::milli> kTick{50};
Clock::time_point                                  gTick{}; // when the last tick was due

float msSince(Clock::time_point time) {
    return std::chrono::duration<float, std::milli>(Clock::now() - time).count();
}

// How far the pat has gone, 0 to 1, slowing down towards the end.
float progress(Pat const& pat) {
    float const left = 1 - std::clamp(msSince(pat.started) / pat.durationMs, 0.F, 1.F);
    return 1 - left * left;
}

bool isOver(Pat const& pat) { return msSince(pat.started) >= pat.durationMs; }

Pat* find(void* mob) {
    auto it = std::find_if(gPats.begin(), gPats.end(), [&](Pat const& pat) { return pat.mob == mob; });
    return it != gPats.end() && !isOver(*it) ? &*it : nullptr;
}

game::Vec3 operator+(game::Vec3 a, game::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
game::Vec3 operator*(game::Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
game::Vec3 cross(game::Vec3 a, game::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float length(game::Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

Pat& add(void* mob, game::AABB const& bounds, Look const& look, float speed) {
    std::erase_if(gPats, [&](Pat const& pat) { return pat.mob == mob || isOver(pat); });
    float const usual = look.durationMs * static_cast<float>(settings().length) / 100;
    return gPats.emplace_back(Pat{mob, &look, usual / speed, bounds, Clock::now()});
}

// The counter is next to the mob a little longer than the animation is over it.
bool isCounterShown() {
    return gSeries.count >= series::kShownFrom && settings().series && settings().seriesCounter
        && msSince(gSeries.last) < series::kGapMs;
}

// Moves the bounds to where the mob is right now. They stay if it is gone or something else is in its place.
void place(void* mob, float part, game::AABB& bounds) {
    if (game::Motion motion; game::readMotion(mob, motion)) {
        auto const now = game::boundsAt(motion, part);
        if (length(now.min + bounds.min * -1) < 8) {
            bounds = now;
        }
    }
}

// A picture facing the camera, upright.
class Board {
public:
    // Null distance if the point is too close to the camera to draw at.
    explicit Board(game::Vec3 at) : mAt(at), mDistance(length(at)) {
        if (mDistance < 0.05F) {
            mDistance = 0;
            return;
        }
        mAway                = at * (1 / mDistance);
        mRight               = cross(mAway, {0, 1, 0});
        float const sideways = length(mRight);
        mRight               = sideways > 0.001F ? mRight * (1 / sideways) : game::Vec3{1, 0, 0};
        mUp                  = cross(mRight, mAway);
    }
    explicit operator bool() const { return mDistance > 0; }

    void move(float right, float up, float away) {
        // Never past the camera, however close the mob is.
        mAt = mAt + mRight * right + mUp * up + mAway * std::max(away, 0.3F - mDistance);
    }

    // `width` and `height` are of the whole picture in blocks, `cellsX` and `cellsY` in cells.
    void draw(std::span<animations::Rect const> rects, int cellsX, int cellsY, float width, float height,
              std::vector<game::Quad>& quads) const {
        auto const corner = [&](int x, int y) {
            return mAt + mRight * (width * (static_cast<float>(x) / static_cast<float>(cellsX) - 0.5F))
                 + mUp * (height * (0.5F - static_cast<float>(y) / static_cast<float>(cellsY)));
        };
        for (auto const& [x, y, w, h, r, g, b] : rects) {
            quads.push_back({
                {corner(x, y), corner(x + w, y), corner(x + w, y + h), corner(x, y + h)},
                static_cast<float>(r) / 255,
                static_cast<float>(g) / 255,
                static_cast<float>(b) / 255
            });
        }
    }

private:
    game::Vec3 mAt, mRight{}, mUp{}, mAway{};
    float      mDistance;
};

// "x10" up and to the right of the hand, a little closer to the viewer so a big animation doesn't cover it.
void drawCounter(game::Vec3 const& camera, std::vector<game::Quad>& quads) {
    constexpr float kTall = 0.3F, kRight = 0.5F, kUp = 0.25F, kCloser = 0.3F;
    auto const& [min, max] = gSeries.bounds;
    Board board({(min.x + max.x) / 2 - camera.x, max.y + kNameTagAbove + kHandAbove - camera.y, (min.z + max.z) / 2 - camera.z});
    float const tall = kTall * series::pop(gSeries.count, msSince(gSeries.last));
    if (!board || tall <= 0) {
        return;
    }
    auto const&       glyphs = animations::glyphs();
    float const       aspect = static_cast<float>(glyphs.width) / static_cast<float>(glyphs.height);
    std::string const text   = "x" + std::to_string(gSeries.count);
    auto const        length = static_cast<float>(text.size());
    board.move(kRight + kTall * aspect * length / 2 - tall * aspect * (length - 1) / 2, kUp, -kCloser);
    for (char const character : text) {
        board.draw(animations::glyph(character, series::tier(gSeries.count)), glyphs.width, glyphs.height, tall * aspect, tall, quads);
        board.move(tall * aspect, 0, 0);
    }
}

} // namespace

float scaleAt(float progress, float mobHeight) {
    float const depth = static_cast<float>(settings().squashDepth) / 100;
    float const range = std::min(depth / std::max(mobHeight, 0.1F), 1.F);
    return 1 - range * std::sin(std::numbers::pi_v<float> * progress);
}

int frameAt(float progress, int frames) {
    return std::clamp(static_cast<int>(static_cast<float>(frames) * progress), 0, frames - 1);
}

int start(void* mob, game::AABB const& bounds, Look const& look) {
    std::scoped_lock lock(gMutex);
    if (Pat* pat = find(mob); pat != nullptr && msSince(pat->started) < kRepeatMs) {
        return 0;
    }
    if (!settings().series || gSeries.mob != mob || msSince(gSeries.last) > series::kGapMs) {
        gSeries.count = 0;
    }
    gSeries = {mob, gSeries.count + 1, bounds, Clock::now()};
    add(mob, bounds, look, series::speed(gSeries.count));
    return gSeries.count;
}

void startOther(void* mob, game::AABB const& bounds, Look const& look, bool isSelf) {
    std::scoped_lock lock(gMutex);
    add(mob, bounds, look, 1).isSelf = isSelf;
}

float drawn(void* mob, float part, float mobHeight) {
    std::scoped_lock lock(gMutex);
    Pat*             pat = find(mob);
    if (pat == nullptr) {
        return 1;
    }
    pat->part  = part;
    pat->frame = gFrame;
    return scaleAt(progress(*pat), mobHeight);
}

void tick() {
    std::scoped_lock lock(gMutex);
    // Ticks run at the first frame after they are due, so the earliest ones tell the time best.
    auto const  now  = Clock::now();
    auto const  due  = gTick + std::chrono::duration_cast<Clock::duration>(kTick);
    float const late = std::chrono::duration<float, std::milli>(now - due).count();
    if (late < 0 || late > kTick.count()) {
        gTick = now;
    } else {
        gTick = due + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float, std::milli>(late * 0.02F));
    }
}

void beginFrame() {
    std::scoped_lock lock(gMutex);
    ++gFrame;
}

float tickPart() {
    std::scoped_lock lock(gMutex);
    return std::clamp(msSince(gTick) / kTick.count(), 0.F, 1.F);
}

bool isPatted(void* mob) {
    std::scoped_lock lock(gMutex);
    return find(mob) != nullptr;
}

bool any() {
    std::scoped_lock lock(gMutex);
    return (settings().hand && !std::all_of(gPats.begin(), gPats.end(), isOver)) || isCounterShown();
}

void clear() {
    std::scoped_lock lock(gMutex);
    gPats.clear();
    gSeries = {};
}

bool collectQuads(game::Vec3 const& camera, std::vector<game::Quad>& quads) {
    float const      clock = tickPart();
    bool             exact = true;
    float const      size = static_cast<float>(settings().handSize) / 100;
    float const      up   = kHandAbove + static_cast<float>(settings().handHeight) / 100;
    std::scoped_lock lock(gMutex);
    for (Pat& pat : gPats) {
        if (isOver(pat) || !settings().hand) {
            continue;
        }
        bool const isDrawn = pat.frame == gFrame;
        if (pat.isSelf && !isDrawn) {
            continue;
        }
        exact              = exact && isDrawn;
        place(pat.mob, isDrawn ? pat.part : clock, pat.bounds);

        auto const& look       = *pat.look;
        auto const& [min, max] = pat.bounds;
        float const height     = max.y - min.y;
        float const done       = progress(pat);
        // It rides down with the mob's head.
        Board board({
            (min.x + max.x) / 2 - camera.x,
            min.y + (height + kNameTagAbove) * scaleAt(done, height) + up + look.up - camera.y,
            (min.z + max.z) / 2 - camera.z
        });
        if (!board) {
            continue;
        }
        board.move(look.right, 0, look.away);
        auto const& sprite = animations::sprite(look);
        board.draw(
            animations::frame(look, frameAt(done, sprite.frames)), sprite.width, sprite.height,
            2 * kHandHalfSize * size * look.width, 2 * kHandHalfSize * size * look.height, quads
        );
    }
    if (isCounterShown()) {
        auto const pat     = std::ranges::find(gPats, gSeries.mob, &Pat::mob);
        bool const isDrawn = pat != gPats.end() && pat->frame == gFrame;
        place(gSeries.mob, isDrawn ? pat->part : clock, gSeries.bounds);
        drawCounter(camera, quads);
    }
    return exact;
}

} // namespace patpat::pats

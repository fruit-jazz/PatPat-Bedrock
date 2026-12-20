#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

#include "mc/deps/core/math/Vec3.h"
#include "mc/legacy/ActorRuntimeID.h"

class Actor;
class ClientInstance;
class LocalPlayer;
class Player;

namespace patpat {

// Ticks between two pats while the pat combination is held.
inline constexpr int kPatCooldownTicks = 4;
// Ticks between two pats by separate clicks: clicking faster than holding pats faster, and every pat starts the
// animation over, as in the Java mod.
inline constexpr int kClickCooldownTicks = 2;

// A hand drawn as a quad above a patted actor (see Hooks.cpp).
struct HandQuad {
    std::string texture;
    int         frames   = 5;
    float       progress = 0; // 0..1 through the pat
    float       scaleX = 1, scaleY = 1;
    float       offsetX = 0, offsetY = 0, offsetZ = 0;
};

// The player's running pat series on a mob (see Series.h).
struct PatSeries {
    int   count   = 0;
    float sinceMs = 0; // since its last pat
};

// A patted mob looking at whoever pats it.
struct Look {
    Vec3  at;         // the patter's eyes
    float weight = 0; // 0..1: how far its head is turned
};

// Port of PatPatClientManager: keeps track of patted entities and their animation progress.
class PatManager {
public:
    static PatManager& getInstance();

    // Called every client level tick.
    void tick(ClientInstance& client);

    // Mouse input hook. Returns true if the event should be swallowed.
    bool onUseButton(bool pressed);

    // A pat of another player, shared by the server (see Network.cpp). `patter` is null if unknown.
    void playRemotePat(Actor& target, Player const* patter, ClientInstance& client);

    // Render hook: vertical scale for the entity, or nullopt if it isn't being patted or squashing is off.
    std::optional<float> getSquish(Actor const& actor);
    // The same scale whether or not squashing is shown, e.g. for the hand height and the camera dip.
    std::optional<float> getPatScale(Actor const& actor);

    // True while the actor's pat animation is playing.
    bool isPatted(Actor const& actor);

    // The quad hand of a patted actor at this moment, if it has one.
    std::optional<HandQuad> getHandQuad(Actor const& actor);

    // The series counter to show next to this actor, if any.
    std::optional<PatSeries> getSeries(Actor const& actor);

    // Where a patted mob looks, while it does.
    std::optional<Look> getLook(Actor const& actor);

    void clear();

private:
    struct PatEntity {
        std::chrono::steady_clock::time_point start;
        float                                 durationMs = 240.0F; // of the animation used
        std::optional<HandQuad>               quad;                // drawn by the render hooks
    };

    Actor* findTarget(ClientInstance& client, std::string& reason) const;
    void   pat(Actor& target, LocalPlayer& player, ClientInstance& client);
    // `speed` above 1 shortens the animation and raises the pitch.
    void   playPat(Actor& target, Player const* patter, ClientInstance& client, float speed = 1);
    // Counts a pat of the player; returns the length of the series, 1 for its first pat.
    int    countSeries(Actor const& target);

    // A mob's reaction to a pat: its head turns to the patter, and its sound now and then.
    void react(Actor& target, Player const* patter, ClientInstance& client);

    struct Reaction {
        std::chrono::steady_clock::time_point start, last, voiced;
        Vec3                                  at;
    };

    std::mutex                                    mMutex;
    std::unordered_map<ActorRuntimeID, PatEntity>   mPatEntities;
    std::unordered_map<ActorRuntimeID, Reaction>    mReactions;

    // The series: who is being patted, how many times, and when last.
    std::optional<ActorRuntimeID>         mSeriesTarget;
    int                                   mSeriesCount = 0;
    std::chrono::steady_clock::time_point mSeriesLast;

    std::atomic_bool mUseHeld{false};    // right mouse button held and swallowed by us
    std::atomic_bool mCanPat{false};     // a valid target was under the crosshair on the last tick
    std::atomic_int  mClicks{0};         // presses not yet turned into pats
    int              mCooldown{0};       // ticks until holding the button pats again
    int              mSinceLastPat{1000}; // ticks
    std::string      mLastReason;
};

} // namespace patpat

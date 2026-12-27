#pragma once
// What the mod reads out of the game's objects. The offsets are for Minecraft 1.26.71 arm64 and come from
// BedrockTools (MIT, see LICENSE.BedrockTools).

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace game {

struct Vec2 {
    float x, y;
};
struct Vec3 {
    float x, y, z;
};
struct AABB {
    Vec3 min, max;
};

// The hash the game keeps next to a string (HashedString).
constexpr std::uint64_t hashOf(std::string_view text) {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    for (unsigned char c : text) {
        hash = c ^ (0x100000001B3ULL * hash);
    }
    return hash;
}

// Copies memory that may not be there. False if it isn't.
bool readMemory(void const* from, void* to, std::size_t size);

template <class T>
T& at(void* object, std::size_t offset) {
    return *reinterpret_cast<T*>(static_cast<std::byte*>(object) + offset);
}

// Actor
bool isMob(void* actor); // players too
bool isPlayer(void* actor);
// "player", "cow", or "addon:thing" for mobs that aren't the game's own; empty if it can't be told.
std::string kindOf(void* actor);
bool getBounds(void* actor, AABB& bounds);

void* levelOf(void* actor);
// The number the server knows it by; 0 if it can't be told.
std::uint64_t runtimeIdOf(void* actor);
// In the player's world; null if there is none with this number.
void* findActor(void* player, std::uint64_t runtimeId);

// The last step of an actor. It is drawn somewhere on the way from the tick before to this one.
struct Motion {
    Vec3 before{}, now{};
    AABB bounds{}; // at `now`
};
// False if the actor is gone, which is safe to ask about.
bool readMotion(void* actor, Motion& motion);
// The bounds when `part` of the step is made, 0 to 1.
AABB boundsAt(Motion const& motion, float part);
// How much of the step is made where the actor is drawn. `drawnAt` is in the world or relative to the camera.
float partOf(Motion const& motion, Vec3 const& camera, Vec3 const& drawnAt);

// Player
struct Sneak {
    bool          known = false; // the input component was found
    bool          down  = false;
    std::uint32_t input = 0, flags = 0;
};
Sneak getSneak(void* player);
bool  isHandEmpty(void* player);
void  swing(void* player);
void* playerOf(void* gameMode);

// Rendering
constexpr std::size_t kCameraPosition = 0x61C; // in LevelRendererPlayer
void*                 levelRendererPlayer(void* levelRenderer);
// The world matrix in use, column by column; null if it can't be reached.
float* currentMatrix(void* actorRenderContext);

// ActorRenderDispatcher::render with the camera position, the one mobs in the world are drawn through. The
// signature is of the short overload before it, which only fills the camera position in and jumps there.
std::uintptr_t findActorRender();

} // namespace game

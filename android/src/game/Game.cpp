#include "Game.h"

#include "Signatures.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include <sys/uio.h>
#include <unistd.h>

namespace game {
namespace {

constexpr std::size_t kActorEntityContext = 0x8;
constexpr std::size_t kActorLevel         = 0x1F0;
constexpr std::size_t kActorRendererId    = 0x1F8; // a HashedString, right before the categories
constexpr std::size_t kActorCategories    = 0x228;
constexpr std::size_t kActorStateVector   = 0x230;
constexpr std::size_t kActorBounds        = 0x238;

constexpr std::uint32_t kCategoryMob = 2;

constexpr std::uint32_t kMoveInputComponent = 0x018B1887;
constexpr std::size_t   kMoveInputSize      = 0x64;
constexpr std::size_t   kMoveInputFlags     = 0x60;

constexpr std::uint32_t kRuntimeIdComponent = 0xFC0DBBB5; // FNV-1a of "RuntimeIDComponent"

// A component of an entity, looked up in the entity registry by the hash of its type.
std::byte* component(void* actor, std::uint32_t id, std::size_t componentSize) {
    struct Node {
        std::size_t   next;
        std::uint32_t id;
        std::uint32_t padding;
        void*         storage;
        std::uint64_t owner;
    };
    static_assert(sizeof(Node) == 0x20);
    constexpr std::uint32_t kIndexMask = 0x3FFFF, kSparsePage = 2048, kPackedPage = 128;

    void* context  = static_cast<std::byte*>(actor) + kActorEntityContext;
    void* registry = at<void*>(context, 0x8);
    if (registry == nullptr) {
        return nullptr;
    }
    auto* buckets    = at<std::size_t*>(registry, 0x38);
    auto* bucketsEnd = at<std::size_t*>(registry, 0x40);
    auto* nodes      = at<Node*>(registry, 0x50);
    auto* nodesEnd   = at<Node*>(registry, 0x58);
    if (buckets == nullptr || bucketsEnd <= buckets || nodes == nullptr || nodesEnd <= nodes) {
        return nullptr;
    }
    auto const bucketCount = static_cast<std::size_t>(bucketsEnd - buckets);
    auto const nodeCount   = static_cast<std::size_t>(nodesEnd - nodes);
    if ((bucketCount & (bucketCount - 1)) != 0) {
        return nullptr;
    }
    void* storage = nullptr;
    auto  index   = buckets[(bucketCount - 1) & id];
    for (auto left = nodeCount; left != 0 && index < nodeCount; --left, index = nodes[index].next) {
        if (nodes[index].id == id) {
            storage = nodes[index].storage;
            break;
        }
    }
    if (storage == nullptr) {
        return nullptr;
    }

    auto const entity      = at<std::uint32_t>(context, 0x10);
    auto const entityIndex = entity & kIndexMask;
    auto*      sparse      = at<std::uint32_t**>(storage, 0x8);
    auto*      sparseEnd   = at<std::uint32_t**>(storage, 0x10);
    if (sparse == nullptr || sparseEnd <= sparse
        || entityIndex / kSparsePage >= static_cast<std::size_t>(sparseEnd - sparse)
        || sparse[entityIndex / kSparsePage] == nullptr) {
        return nullptr;
    }
    auto const packed = sparse[entityIndex / kSparsePage][entityIndex % kSparsePage];
    if ((packed ^ (entity & ~kIndexMask)) >= kIndexMask) {
        return nullptr;
    }
    auto const packedIndex = packed & kIndexMask;
    auto*      payload     = at<std::byte**>(storage, 0x50);
    auto*      payloadEnd  = at<std::byte**>(storage, 0x58);
    if (payload == nullptr || payloadEnd <= payload
        || packedIndex / kPackedPage >= static_cast<std::size_t>(payloadEnd - payload)
        || payload[packedIndex / kPackedPage] == nullptr) {
        return nullptr;
    }
    return payload[packedIndex / kPackedPage] + packedIndex % kPackedPage * componentSize;
}

} // namespace

bool readMemory(void const* from, void* to, std::size_t size) {
    iovec local{to, size}, remote{const_cast<void*>(from), size};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
}

std::string kindOf(void* actor) {
    if (isPlayer(actor)) {
        return "player";
    }
    struct Id {
        std::uint64_t hash;
        std::byte     text[32]; // a std::string or a std::string_view
        std::uint64_t lastMatch;
    } const id = at<Id>(actor, kActorRendererId);
    static_assert(kActorRendererId + sizeof(Id) == kActorCategories);

    // Whichever way the text is kept, it is the right one if its hash is.
    char       text[128];
    auto const check = [&](void const* data, std::uint64_t size) -> std::string {
        if (size == 0 || size > sizeof(text) || !readMemory(data, text, size) || hashOf({text, size}) != id.hash) {
            return {};
        }
        return {text, size};
    };
    std::uint64_t words[3];
    std::memcpy(words, id.text, sizeof(words));
    auto const  tag  = static_cast<std::uint8_t>(id.text[0]);
    std::string kind = check(reinterpret_cast<void const*>(words[0]), words[1]); // view
    if (kind.empty()) {
        kind = (tag & 1) != 0 ? check(reinterpret_cast<void const*>(words[2]), words[1]) // long string
                              : check(id.text + 1, std::min<std::uint64_t>(tag >> 1, 22)); // short string
    }
    if (constexpr std::string_view own = "minecraft:"; kind.starts_with(own)) {
        kind.erase(0, own.size());
    }
    return kind;
}

void* levelOf(void* actor) { return at<void*>(actor, kActorLevel); }

std::uint64_t runtimeIdOf(void* actor) {
    std::uint64_t id = 0;
    void const*   from = component(actor, kRuntimeIdComponent, sizeof(id));
    return from != nullptr && readMemory(from, &id, sizeof(id)) ? id : 0;
}

void* findActor(void* player, std::uint64_t runtimeId) {
    auto const list  = function<std::vector<void*> (*)(void*)>(Sig::LevelGetRuntimeActorList);
    void*      level = levelOf(player);
    if (runtimeId == 0) {
        return nullptr;
    }
    if (runtimeIdOf(player) == runtimeId) {
        return player;
    }
    if (list == nullptr || level == nullptr) {
        return nullptr;
    }
    for (void* actor : list(level)) {
        if (actor != nullptr && runtimeIdOf(actor) == runtimeId) {
            return actor;
        }
    }
    return nullptr;
}

bool isMob(void* actor) { return (at<std::uint32_t>(actor, kActorCategories) & kCategoryMob) != 0; }

bool isPlayer(void* actor) {
    auto check = function<bool (*)(void*)>(Sig::ActorIsPlayer);
    return check != nullptr && check(actor);
}

bool getBounds(void* actor, AABB& bounds) {
    Motion motion;
    if (!readMotion(actor, motion)) {
        return false;
    }
    bounds = motion.bounds;
    return true;
}

bool readMotion(void* actor, Motion& motion) {
    struct {
        void* state;
        void* bounds;
    } components;
    static_assert(kActorBounds == kActorStateVector + sizeof(void*));
    if (!readMemory(static_cast<std::byte*>(actor) + kActorStateVector, &components, sizeof(components))
        || components.state == nullptr || components.bounds == nullptr) {
        return false;
    }
    Vec3 positions[2]; // now and a tick ago
    AABB box;
    if (!readMemory(components.state, positions, sizeof(positions)) || !readMemory(components.bounds, &box, sizeof(box))) {
        return false;
    }
    for (Vec3 const& each : {positions[0], positions[1], box.min, box.max}) {
        if (!std::isfinite(each.x) || !std::isfinite(each.y) || !std::isfinite(each.z)) {
            return false;
        }
    }
    if (box.max.y <= box.min.y) {
        return false;
    }
    motion = {positions[1], positions[0], box};
    return true;
}

namespace {

struct Step {
    Vec3  by;
    float sideways, upwards; // squared
};
constexpr float kStill = 1e-8F, kTeleport = 64;

Step stepOf(Motion const& motion) {
    Vec3 const by{motion.now.x - motion.before.x, motion.now.y - motion.before.y, motion.now.z - motion.before.z};
    Step const step{by, by.x * by.x + by.z * by.z, by.y * by.y};
    return step.sideways + step.upwards <= kTeleport ? step : Step{};
}

} // namespace

AABB boundsAt(Motion const& motion, float part) {
    Vec3 const  by   = stepOf(motion).by;
    float const back = std::clamp(part, 0.F, 1.F) - 1;
    AABB        bounds = motion.bounds;
    for (Vec3* corner : {&bounds.min, &bounds.max}) {
        corner->x += by.x * back;
        corner->y += by.y * back;
        corner->z += by.z * back;
    }
    return bounds;
}

float partOf(Motion const& motion, Vec3 const& camera, Vec3 const& drawnAt) {
    auto const& [before, now, bounds] = motion;
    Step const step                   = stepOf(motion);
    if (step.sideways + step.upwards <= kStill) {
        return 1;
    }
    auto const distance = [&](Vec3 const& a) {
        return (a.x - now.x) * (a.x - now.x) + (a.y - now.y) * (a.y - now.y) + (a.z - now.z) * (a.z - now.z);
    };
    Vec3       drawn = drawnAt;
    Vec3 const inWorld{drawnAt.x + camera.x, drawnAt.y + camera.y, drawnAt.z + camera.z};
    if (distance(inWorld) < distance(drawn)) {
        drawn = inWorld;
    }
    // By height only when it moves straight up or down: some are drawn from their feet and some from their eyes.
    float const part = step.sideways > kStill
                         ? ((drawn.x - before.x) * step.by.x + (drawn.z - before.z) * step.by.z) / step.sideways
                         : (drawn.y - before.y) / step.by.y;
    return std::isfinite(part) ? std::clamp(part, 0.F, 1.F) : 1;
}

Sneak getSneak(void* player) {
    Sneak sneak;
    if (auto* input = component(player, kMoveInputComponent, kMoveInputSize)) {
        std::uint16_t flags = 0;
        std::memcpy(&sneak.input, input, sizeof(sneak.input));
        std::memcpy(&flags, input + kMoveInputFlags, sizeof(flags));
        sneak.flags = flags;
        sneak.known = true;
        sneak.down  = ((sneak.input | sneak.flags) & 1U) != 0; // SneakDown, Sneaking
    }
    return sneak;
}

bool isHandEmpty(void* player) {
    auto getCarriedItem = function<void* (*)(void*)>(Sig::PlayerGetCarriedItem);
    if (getCarriedItem == nullptr) {
        return true;
    }
    void* stack = getCarriedItem(player);
    if (stack == nullptr) {
        return true;
    }
    void* counter = at<void*>(stack, 0x8);
    return counter == nullptr || at<void*>(counter, 0) == nullptr;
}

void swing(void* player) {
    if (auto swingHand = function<void (*)(void*, std::uint8_t, std::uint8_t)>(Sig::LocalPlayerSwing)) {
        swingHand(player, 3, 0); // ActorSwingSource::Interact, HandSlot::Mainhand
    }
}

void* playerOf(void* gameMode) { return gameMode != nullptr ? at<void*>(gameMode, 0x8) : nullptr; }

void* levelRendererPlayer(void* levelRenderer) {
    return levelRenderer != nullptr ? at<void*>(levelRenderer, 0x440) : nullptr;
}

float* currentMatrix(void* context) {
    void* screen = at<void*>(context, 0x28);
    void* stack  = screen != nullptr ? at<void*>(screen, 0x18) : nullptr;
    if (stack == nullptr) {
        return nullptr;
    }
    // std::deque<Matrix>, 64 matrices to a block
    auto**     blocks = at<std::byte**>(stack, 0x50);
    auto const start  = at<std::size_t>(stack, 0x68);
    auto const size   = at<std::size_t>(stack, 0x70);
    if (blocks == nullptr || size == 0 || size > 4096 || start > 4096) {
        return nullptr;
    }
    auto const last  = start + size - 1;
    auto*      block = blocks[last / 64];
    if (block == nullptr) {
        return nullptr;
    }
    auto* matrix = reinterpret_cast<float*>(block + last % 64 * 64);
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(matrix[i])) {
            return nullptr;
        }
    }
    return matrix;
}

std::uintptr_t findActorRender() {
    auto const shorter = address(Sig::ActorRenderDispatcherRender);
    if (shorter == 0) {
        return 0;
    }
    // mov w6, w5; mov x5, x4; mov x4, x3; adrp x3; add x3, x3, #; b render
    auto const    branch = shorter + 5 * 4;
    std::uint32_t word;
    std::memcpy(&word, reinterpret_cast<void const*>(branch), sizeof(word));
    if ((word & 0xFC000000U) != 0x14000000U) {
        return 0;
    }
    auto offset = static_cast<std::int64_t>(word & 0x03FFFFFFU);
    if (offset >= 0x02000000) {
        offset -= 0x04000000;
    }
    auto const target = branch + static_cast<std::uintptr_t>(offset * 4);
    return isGameCode(target) ? target : 0;
}

} // namespace game

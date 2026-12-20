#include "patpat/PatManager.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <numbers>
#include <random>
#include <string_view>
#include <utility>
#include <vector>

#include "patpat/Animations.h"
#include "patpat/Faces.h"
#include "patpat/Network.h"
#include "patpat/PatPat.h"
#include "patpat/Series.h"
#include "patpat/Stats.h"

#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/client/sound/SoundEngine.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/audio/ServerSoundHandle.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/ActorCategory.h"
#include "mc/world/actor/ActorSwingSource.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/item/HandSlot.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/level/Level.h"
#include "mc/world/phys/HitResult.h"
#include "mc/world/phys/HitResultType.h"

namespace patpat {

namespace {

// Height above the mob's head where the hand starts, matching the Java mod:
// name tag attachment (+0.5) plus the 0.11 offset used by PatPatClientRenderer.
constexpr float kHandOffsetY = 0.61F;

float elapsedMs(std::chrono::steady_clock::time_point start) {
    using namespace std::chrono;
    return duration<float, std::milli>(steady_clock::now() - start).count();
}

// Same easing as PatPatClientManager#getAnimationProgress.
float easedProgress(float elapsed, float duration) {
    float progress = std::clamp(elapsed / duration, 0.0F, 1.0F);
    return 1.0F - (1.0F - progress) * (1.0F - progress);
}

} // namespace

PatManager& PatManager::getInstance() {
    static PatManager instance;
    return instance;
}

void PatManager::clear() {
    std::scoped_lock lock(mMutex);
    mPatEntities.clear();
    mReactions.clear();
    mSeriesTarget.reset();
    mSeriesCount = 0;
    mUseHeld  = false;
    mCanPat   = false;
    mCooldown = 0;
    mClicks   = 0;
}

Actor* PatManager::findTarget(ClientInstance& client, std::string& reason) const {
    auto const& config = PatPat::getInstance().getConfig();
    if (!config.modEnabled) {
        reason = "mod disabled";
        return nullptr;
    }
    if (client.isShowingMenu()) {
        reason = "menu is open";
        return nullptr;
    }

    LocalPlayer* player = client.getLocalPlayer();
    if (player == nullptr || !player->isAlive()) {
        reason = "no local player";
        return nullptr;
    }
    if (config.requireSneak && !player->isSneaking()) {
        reason = "not sneaking";
        return nullptr;
    }
    if (config.requireEmptyHand && !player->getSelectedItem().isNull()) {
        reason = "hand is not empty";
        return nullptr;
    }

    HitResult& hit = player->getLevel().getHitResult();
    if (hit.mType != HitResultType::Entity) {
        reason = fmt::format("no entity in crosshair (hit type {})", static_cast<int>(hit.mType));
        return nullptr;
    }

    Actor* target = hit.getEntity();
    if (target == nullptr || target == player) {
        reason = "hit entity is null or self";
        return nullptr;
    }
    // Only "living" entities, like LivingEntity in Java.
    if (!target->hasCategory(ActorCategory::Mob) || !target->isAlive() || target->isInvisible()) {
        reason = fmt::format("{} is not a visible living mob", target->getTypeName());
        return nullptr;
    }
    if (!config.patPlayers && target->isPlayer()) {
        reason = "players can't be patted";
        return nullptr;
    }
    auto const& type = target->getTypeName();
    if (std::ranges::find(config.ignoredMobs, type) != config.ignoredMobs.end()) {
        reason = fmt::format("{} is ignored", type);
        return nullptr;
    }
    reason = fmt::format("target {}", type);
    return target;
}

void PatManager::tick(ClientInstance& client) {
    if (mCooldown > 0) {
        --mCooldown;
    }
    if (mSinceLastPat < 1000) {
        ++mSinceLastPat;
    }

    {
        std::scoped_lock lock(mMutex);
        std::erase_if(mPatEntities, [](auto const& entry) {
            return elapsedMs(entry.second.start) > entry.second.durationMs;
        });
    }

    std::string reason;
    Actor*      target = findTarget(client, reason);
    mCanPat            = target != nullptr;
    if (reason != mLastReason) {
        debugLog("tick: {}", reason);
        mLastReason = std::move(reason);
    }

    if (target == nullptr) {
        mClicks = 0;
        return;
    }
    // A new click pats as soon as the short click cooldown allows, even if the button is already released;
    // holding it pats on the longer hold cooldown.
    bool clicked = mClicks > 0 && mSinceLastPat >= kClickCooldownTicks;
    bool held    = mUseHeld && mCooldown == 0;
    if (!clicked && !held) {
        return;
    }
    if (clicked) {
        --mClicks;
    }
    if (LocalPlayer* player = client.getLocalPlayer()) {
        pat(*target, *player, client);
    }
}

bool PatManager::onUseButton(bool pressed) {
    debugLog("right mouse button {} (can pat: {})", pressed ? "down" : "up", mCanPat.load());
    if (pressed) {
        if (!mCanPat) {
            return false;
        }
        mUseHeld = true;
        mClicks  = std::min(mClicks + 1, 2); // at most one click waits behind the current pat
        return true;
    }
    // Swallow the release only if we swallowed the press.
    return mUseHeld.exchange(false);
}

namespace {

// A patted player's name: the account's, else what the name tag shows.
std::string playerName(Actor const& target) {
    if (!target.isPlayer()) {
        return {};
    }
    auto name = faces::cleanName(static_cast<Player const&>(target).mName.get());
    return name.empty() ? faces::cleanName(target.getNameTag()) : name;
}

} // namespace

void PatManager::pat(Actor& target, LocalPlayer& player, ClientInstance& client) {
    int   count = PatPat::getInstance().getConfig().seriesEnabled ? countSeries(target) : 1;
    float speed = series::speed(count);
    mCooldown     = std::max(1, static_cast<int>(std::lround(kPatCooldownTicks / speed)));
    mSinceLastPat = 0;
    playPat(target, &player, client, speed);
    auto name = playerName(target);
    Stats::getInstance().count(target.getTypeName(), count, name);
    faces::remember(target, name);
    if (PatPat::getInstance().getConfig().swingHand) {
        player.swing(ActorSwingSource::Interact, HandSlot::Mainhand);
    }
    network::sendPat(target.getRuntimeID().rawID);
}

namespace {

// What a mob says when patted: its ambient sound, but a cat purrs and a dog pants.
constexpr std::pair<std::string_view, std::string_view> kVoices[] = {
        {"allay", "mob.allay.idle"},
        {"armadillo", "mob.armadillo.ambient"},
        {"axolotl", "mob.axolotl.idle"},
        {"blaze", "mob.blaze.breathe"},
        {"bogged", "mob.bogged.ambient"},
        {"breeze", "mob.breeze.idle_ground"},
        {"camel", "mob.camel.ambient"},
        {"camel_husk", "mob.camel_husk.ambient"},
        {"cat", "mob.cat.purr"},
        {"cave_spider", "mob.spider.say"},
        {"chicken", "mob.chicken.say"},
        {"cow", "mob.cow.say"},
        {"creaking", "mob.creaking.ambient"},
        {"dolphin", "mob.dolphin.idle"},
        {"donkey", "mob.horse.donkey.idle"},
        {"drowned", "mob.drowned.say"},
        {"enderman", "mob.endermen.idle"},
        {"endermite", "mob.endermite.say"},
        {"evocation_illager", "mob.evocation_illager.ambient"},
        {"fox", "mob.fox.ambient"},
        {"frog", "mob.frog.ambient"},
        {"glow_squid", "mob.glow_squid.ambient"},
        {"goat", "mob.goat.ambient"},
        {"guardian", "mob.guardian.land_idle"},
        {"happy_ghast", "mob.happy_ghast.ambient"},
        {"hoglin", "mob.hoglin.ambient"},
        {"horse", "mob.horse.idle"},
        {"husk", "mob.husk.ambient"},
        {"llama", "mob.llama.idle"},
        {"mooshroom", "mob.cow.say"},
        {"mule", "mob.horse.donkey.idle"},
        {"nautilus", "mob.nautilus.ambient"},
        {"ocelot", "mob.cat.purr"},
        {"panda", "mob.panda.idle"},
        {"parched", "mob.parched.ambient"},
        {"parrot", "mob.parrot.idle"},
        {"phantom", "mob.phantom.idle"},
        {"pig", "mob.pig.say"},
        {"piglin", "mob.piglin.ambient"},
        {"piglin_brute", "mob.piglin_brute.ambient"},
        {"pillager", "mob.pillager.idle"},
        {"polar_bear", "mob.polarbear.idle"},
        {"rabbit", "mob.rabbit.idle"},
        {"ravager", "mob.ravager.ambient"},
        {"sheep", "mob.sheep.say"},
        {"shulker", "mob.shulker.ambient"},
        {"silverfish", "mob.silverfish.say"},
        {"skeleton", "mob.skeleton.say"},
        {"skeleton_horse", "mob.horse.skeleton.idle"},
        {"sniffer", "mob.sniffer.idle"},
        {"spider", "mob.spider.say"},
        {"squid", "mob.squid.ambient"},
        {"stray", "mob.stray.ambient"},
        {"strider", "mob.strider.idle"},
        {"trader_llama", "mob.llama.idle"},
        {"turtle", "mob.turtle.ambient"},
        {"vex", "mob.vex.ambient"},
        {"villager", "mob.villager.idle"},
        {"villager_v2", "mob.villager.idle"},
        {"vindicator", "mob.vindicator.idle"},
        {"wandering_trader", "mob.wanderingtrader.idle"},
        {"witch", "mob.witch.ambient"},
        {"wither_skeleton", "entity.wither_skeleton.ambient"},
        {"wolf", "mob.wolf.panting"},
        {"zoglin", "mob.zoglin.idle"},
        {"zombie", "mob.zombie.say"},
        {"zombie_horse", "mob.horse.zombie.idle"},
        {"zombie_nautilus", "mob.zombie_nautilus.ambient"},
        {"zombie_pigman", "mob.zombiepig.zpig"},
        {"zombie_villager", "mob.zombie_villager.say"},
        {"zombie_villager_v2", "mob.zombie_villager.say"},
};

std::string_view voiceOf(std::string_view type) {
    if (auto colon = type.find(':'); colon != std::string_view::npos) {
        type.remove_prefix(colon + 1);
    }
    for (auto const& [mob, sound] : kVoices) {
        if (mob == type) {
            return sound;
        }
    }
    return {};
}

constexpr auto kLookHold = std::chrono::milliseconds(1100); // after the last pat
constexpr float kLookFadeMs = 450, kLookTurnMs = 180;
constexpr auto kVoiceEvery = std::chrono::milliseconds(1600);

} // namespace

void PatManager::react(Actor& target, Player const* patter, ClientInstance& client) {
    auto now   = std::chrono::steady_clock::now();
    bool voice = false;
    {
        std::scoped_lock lock(mMutex);
        auto [it, added] = mReactions.try_emplace(target.getRuntimeID());
        auto& reaction   = it->second;
        if (added || now - reaction.last > kLookHold + std::chrono::milliseconds(static_cast<int>(kLookFadeMs))) {
            reaction.start  = now;
            reaction.voiced = {};
        }
        reaction.last = now;
        if (now - reaction.voiced > kVoiceEvery) {
            reaction.voiced = now;
            voice           = true;
        }
        if (patter != nullptr) {
            reaction.at = patter->getPosition(); // a player's position is at its eyes
        } else if (added) {
            mReactions.erase(it); // nobody to look at
        }
    }
    auto const& config = PatPat::getInstance().getConfig();
    auto        sound  = voiceOf(target.getTypeName());
    if (!voice || sound.empty() || !config.soundsEnabled || config.soundsVolume <= 0) {
        return;
    }
    static std::mt19937 random{std::random_device{}()};
    float pitch = std::uniform_real_distribution<float>{.85F, 1.15F}(random) * (target.isBaby() ? 1.4F : 1.F);
    auto const& aabb = target.getAABB();
    Vec3        at{(aabb.min.x + aabb.max.x) / 2, (aabb.min.y + aabb.max.y) / 2, (aabb.min.z + aabb.max.z) / 2};
    client.getSoundEngine()->play(std::string{sound}, at, .8F * config.soundsVolume, pitch, std::nullopt);
}

std::optional<Look> PatManager::getLook(Actor const& actor) {
    auto const& config = PatPat::getInstance().getConfig();
    if (!config.modEnabled || !config.reactionsEnabled) {
        return std::nullopt;
    }
    std::scoped_lock lock(mMutex);
    auto             it = mReactions.find(actor.getRuntimeID());
    if (it == mReactions.end()) {
        return std::nullopt;
    }
    using Ms    = std::chrono::duration<float, std::milli>;
    auto  now   = std::chrono::steady_clock::now();
    float since = Ms(now - it->second.last).count() - Ms(kLookHold).count();
    if (since > kLookFadeMs) {
        mReactions.erase(it);
        return std::nullopt;
    }
    float in     = std::min(Ms(now - it->second.start).count() / kLookTurnMs, 1.F);
    float out    = since > 0 ? 1 - since / kLookFadeMs : 1;
    auto  smooth = [](float t) { return t * t * (3 - 2 * t); };
    return Look{it->second.at, smooth(in) * smooth(out)};
}

int PatManager::countSeries(Actor const& target) {
    std::scoped_lock lock(mMutex);
    auto             id = target.getRuntimeID();
    if (mSeriesTarget != id || elapsedMs(mSeriesLast) > series::kGapMs) {
        mSeriesTarget = id;
        mSeriesCount  = 0;
    }
    mSeriesLast = std::chrono::steady_clock::now();
    return ++mSeriesCount;
}

std::optional<PatSeries> PatManager::getSeries(Actor const& actor) {
    auto const& config = PatPat::getInstance().getConfig();
    if (!config.modEnabled || !config.seriesEnabled || !config.seriesCounterEnabled) {
        return std::nullopt;
    }
    std::scoped_lock lock(mMutex);
    if (mSeriesCount < series::kShownFrom || mSeriesTarget != actor.getRuntimeID()) {
        return std::nullopt;
    }
    float since = elapsedMs(mSeriesLast);
    if (since > series::kGapMs) {
        return std::nullopt;
    }
    return PatSeries{mSeriesCount, since};
}

void PatManager::playRemotePat(Actor& target, Player const* patter, ClientInstance& client) {
    if (!PatPat::getInstance().getConfig().modEnabled) {
        return;
    }
    playPat(target, patter, client);
}

void PatManager::playPat(Actor& target, Player const* patter, ClientInstance& client, float speed) {
    auto const& config    = PatPat::getInstance().getConfig();
    auto const& animation = AnimationRegistry::getInstance().choose(target, patter);
    debugLog(
        "pat {} (runtime id {}) with {}",
        target.getTypeName(),
        target.getRuntimeID().rawID,
        animation.id
    );

    LocalPlayer* local    = client.getLocalPlayer();
    bool         selfPat  = local != nullptr && &target == local;
    bool         quadHand = config.handEnabled && !selfPat;
    {
        std::scoped_lock lock(mMutex);
        PatEntity        entity{std::chrono::steady_clock::now(), animation.durationMs / speed};
        if (quadHand) {
            entity.quad = HandQuad{
                .texture = animation.texture,
                .frames  = std::max(animation.frames, 1),
                .scaleX  = animation.scaleX,
                .scaleY  = animation.scaleY,
                .offsetX = animation.offsetX,
                .offsetY = animation.offsetY,
                .offsetZ = animation.offsetZ,
            };
        }
        mPatEntities[target.getRuntimeID()] = std::move(entity);
    }
    if (quadHand) {
        // Start loading the sprite now; the render hooks skip the hand until it is loaded.
        if (auto textures = client.getTextureGroup()) {
            (void)textures->getTexture(
                ResourceLocation(Core::PathView(animation.texture)),
                false,
                std::nullopt,
                cg::TextureSetLayerType::Color
            );
        }
    }

    if (config.reactionsEnabled && !selfPat) {
        react(target, patter, client);
    }

    auto const& aabb = target.getAABB();
    Vec3        head{
        (aabb.min.x + aabb.max.x) / 2.0F,
        aabb.max.y + kHandOffsetY + animation.offsetY,
        (aabb.min.z + aabb.max.z) / 2.0F
    };

    float volume = config.soundsVolume * animation.volume;
    if (config.soundsEnabled && volume > 0.0F && !animation.sound.empty()) {
        static std::mt19937 random{std::random_device{}()};
        float pitch = animation.minPitch;
        if (animation.maxPitch > animation.minPitch) {
            pitch = std::uniform_real_distribution<float>{animation.minPitch, animation.maxPitch}(random);
        }
        auto handle = client.getSoundEngine()->play(animation.sound, head, volume, pitch * series::pitch(speed), std::nullopt);
        debugLog("played sound {} (handle {})", animation.sound, handle);
    }
}

bool PatManager::isPatted(Actor const& actor) {
    std::scoped_lock lock(mMutex);
    auto             it = mPatEntities.find(actor.getRuntimeID());
    return it != mPatEntities.end() && elapsedMs(it->second.start) <= it->second.durationMs;
}

std::optional<HandQuad> PatManager::getHandQuad(Actor const& actor) {
    std::scoped_lock lock(mMutex);
    auto             it = mPatEntities.find(actor.getRuntimeID());
    if (it == mPatEntities.end() || !it->second.quad) {
        return std::nullopt;
    }
    float elapsed = elapsedMs(it->second.start);
    if (elapsed > it->second.durationMs) {
        return std::nullopt;
    }
    HandQuad quad = *it->second.quad;
    quad.progress = std::clamp(elapsed / it->second.durationMs, 0.0F, 1.0F);
    return quad;
}

std::optional<float> PatManager::getSquish(Actor const& actor) {
    if (!PatPat::getInstance().getConfig().squishEnabled) {
        return std::nullopt;
    }
    return getPatScale(actor);
}

std::optional<float> PatManager::getPatScale(Actor const& actor) {
    auto const& config = PatPat::getInstance().getConfig();
    if (!config.modEnabled) {
        return std::nullopt;
    }

    PatEntity patEntity;
    {
        std::scoped_lock lock(mMutex);
        auto             it = mPatEntities.find(actor.getRuntimeID());
        if (it == mPatEntities.end()) {
            return std::nullopt;
        }
        patEntity = it->second;
    }

    float elapsed = elapsedMs(patEntity.start);
    if (elapsed > patEntity.durationMs) {
        return std::nullopt;
    }

    auto const& aabb   = actor.getAABB();
    float       height = aabb.max.y - aabb.min.y;
    if (height <= 0.0F) {
        return std::nullopt;
    }

    // scaleY = (1 - range) + range * (1 - sin(progress * PI)), range = patWeight / height
    float range    = std::min(config.patWeight / height, 1.0F);
    float progress = easedProgress(elapsed, patEntity.durationMs);
    return (1.0F - range) + range * (1.0F - std::sin(progress * std::numbers::pi_v<float>));
}

} // namespace patpat

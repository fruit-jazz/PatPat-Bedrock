#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>
#include <optional>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include "ll/api/memory/Hook.h"

#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/actor/ActorRenderData.h"
#include "mc/client/renderer/actor/ActorRenderDispatcher.h"
#include "mc/client/renderer/actor/ActorRenderer.h"
#include "mc/client/renderer/actor/DataDrivenRenderer.h"
#include "mc/client/renderer/actor/v2/DataDrivenRendererV2.h"
#include "mc/client/gui/Font.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/common/client/renderer/helpers/MeshHelpers.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/TextureLoadState.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/core/math/Color.h"
#include "mc/deps/core/math/Matrix.h"
#include "mc/deps/minecraft_renderer/objects/NameTagRenderObject.h"
#include "mc/deps/minecraft_renderer/game/ShadowContext.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/deps/renderer/MatrixStack.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/world/actor/Actor.h"
#include "mc/entity/components/ActorHeadRotationComponent.h"
#include "mc/entity/components/ActorRotationComponent.h"
#include "mc/entity/components/MobBodyRotationComponent.h"
#include "mc/deps/ecs/gamerefs_entity/EntityContext.h"
#include "mc/world/actor/BuiltInActorComponents.h"

#include "patpat/PatManager.h"
#include "patpat/PatPat.h"
#include "patpat/Series.h"

// Port of PatPatClientRenderer: squash the patted entity along Y around its feet, and draw the patting hand
// as a textured quad above it, the way the Java mod renders it.
//
// Since 1.26 most mobs are drawn in batches by DataDrivenRendererV2, which builds their transforms
// internally. While a mob is being patted it is kept out of that batch, so the game draws it through
// the legacy ActorRenderDispatcher / DataDrivenRenderer path, where the world matrix can be scaled.

namespace patpat {

namespace {

// The actor whose world matrix is currently squashed, so nested render calls don't squash it again.
thread_local Actor const* gSquashing = nullptr;

std::atomic_bool gSquishLogged{false};

// Logs every (hook, entity type) pair once, to see which render path mobs go through.
void logRenderPathOnce(char const* path, Actor const& actor) {
    if (!PatPat::getInstance().getConfig().debugLogEnabled) {
        return;
    }
    static std::mutex                      mutex;
    static std::unordered_set<std::string> seen;
    std::string                            key = std::string(path) + " " + actor.getTypeName();
    std::scoped_lock                       lock(mutex);
    if (seen.insert(key).second) {
        debugLog("render path: {}", key);
    }
}

Vec3 const& getCameraTarget(BaseActorRenderContext& context) {
    std::unique_ptr<BaseActorRenderContext::Impl>& impl = context.mImpl;
    return impl->mCameraTargetPosition;
}

// ---------------------------------------------------------------------------------------------------------
// The hand as a quad, like PatPatClientRenderer: a camera-facing sprite above the mob, drawn right after the
// mob itself, so it follows it exactly.

// PatPatClientRenderer#render: the quad is 0.85 blocks wide, 0.11 above the name tag point, which sits
// 0.5 above the mob's head.
constexpr float kHandHalfSize = 0.425F;
constexpr float kNameTagAbove = 0.5F;
constexpr float kHandAbove    = 0.11F;

// Nesting of the render hooks for one actor: the hand is drawn once, by the outermost one.
thread_local int gRenderDepth = 0;

mce::MaterialPtr const* handMaterial() {
    static std::optional<mce::MaterialPtr> material;
    static bool                            looked = false;
    if (!looked) {
        looked = true;
        // particles_alpha is what the particle hand uses: alpha-tested, lit like the world around it.
        for (auto name : {"particles_alpha", "name_tag", "entity_alphatest"}) {
            for (auto* group : {&mce::RenderMaterialGroup::common(), &mce::RenderMaterialGroup::switchable()}) {
                mce::MaterialPtr                                candidate(*group, HashedString{name});
                std::shared_ptr<mce::RenderMaterialInfo> const& info = candidate.mRenderMaterialInfoPtr;
                if (info) {
                    material.emplace(candidate);
                    PatPat::getInstance().getSelf().getLogger().info("Hand quad material: {}", name);
                    return &*material;
                }
            }
        }
        PatPat::getInstance().getSelf().getLogger().warn("No material for the hand quad, it won't be drawn");
    }
    return material ? &*material : nullptr;
}

float easedProgress(HandQuad const& quad) { return 1.0F - (1.0F - quad.progress) * (1.0F - quad.progress); }

bool firstPerson(IClientInstance& client) { return client.getOptions().getPlayerViewPerspective() == 0; }

// A part of a texture as a camera-facing quad. `center` is relative to the camera target, like the world matrix.
struct Sprite {
    Vec3  center;
    float halfW, halfH;
    float u0, v0, u1, v1;
};

// Sprites of one texture, drawn together.
void drawSprites(BaseActorRenderContext& context, std::string const& path, std::vector<Sprite> const& sprites) {
    auto const* material = handMaterial();
    if (material == nullptr) {
        return;
    }
    IClientInstance& client   = context.mClientInstance;
    auto             textures = client.getTextureGroup();
    if (!textures) {
        return;
    }
    auto texture = textures->getTexture(
        ResourceLocation(Core::PathView(path)),
        false,
        std::nullopt,
        cg::TextureSetLayerType::Color
    );
    std::shared_ptr<BedrockTextureData const> const& data = texture.mClientTexture;
    if (!data) {
        return;
    }
    // Still loading: the game would draw its purple and black placeholder.
    TextureLoadState state = data->mTextureLoadState;
    if ((static_cast<uchar>(state) & static_cast<uchar>(TextureLoadState::LoadedBit)) == 0) {
        return;
    }

    ScreenContext&   screen = context.mScreenContext;
    mce::Camera&     camera = screen.camera;
    glm::vec3 const& right  = camera.mRight;
    glm::vec3 const& up     = camera.mUp;

    Tessellator& tessellator = screen.tessellator;
    tessellator.begin(Tessellator::DebugContextCallback{}, mce::PrimitiveMode::QuadList,
                      static_cast<int>(sprites.size()) * 8, false);
    tessellator.color(1.0F, 1.0F, 1.0F, 1.0F);
    // Tessellator::simpleQuad is gone since 1.26.60: the texture coordinates are set the way it set them,
    // in the first UV slot, before each vertex. Both windings, so the sprite shows whichever way it culls.
    std::optional<glm::vec2>& uv = tessellator.mNextUV[0];
    auto corner = [&](Vec3 const& position, float u, float v) {
        uv = glm::vec2{u, v};
        tessellator.vertex(position.x, position.y, position.z);
    };
    for (auto const& [center, halfW, halfH, u0, v0, u1, v1] : sprites) {
        Vec3 r{right.x * halfW, right.y * halfW, right.z * halfW};
        Vec3 u{up.x * halfH, up.y * halfH, up.z * halfH};
        Vec3 topLeft     = center - r + u;
        Vec3 topRight    = center + r + u;
        Vec3 bottomRight = center + r - u;
        Vec3 bottomLeft  = center - r - u;
        corner(topLeft, u0, v0);
        corner(topRight, u1, v0);
        corner(bottomRight, u1, v1);
        corner(bottomLeft, u0, v1);
        corner(bottomLeft, u0, v1);
        corner(bottomRight, u1, v1);
        corner(topRight, u1, v0);
        corner(topLeft, u0, v0);
    }

    std::unique_ptr<BaseActorRenderContext::Impl>& impl = context.mImpl;
    MeshHelpers::renderMeshImmediately(screen, tessellator, *material, texture, impl->mOffscreenCaptureDescription);
}

// The middle of the mob's feet where it is drawn this frame, between its last two tick positions,
// relative to the camera target.
Vec3 drawnFeet(BaseActorRenderContext& context, Actor& actor, Vec3 const& cameraTarget) {
    auto const& aabb  = actor.getAABB();
    Vec3        drawn = actor.getInterpolatedPosition(context.mFrameAlpha);
    Vec3 const& now   = actor.getPosition();
    return {
        (aabb.min.x + aabb.max.x) / 2.0F + (drawn.x - now.x) - cameraTarget.x,
        aabb.min.y + (drawn.y - now.y) - cameraTarget.y,
        (aabb.min.z + aabb.max.z) / 2.0F + (drawn.z - now.z) - cameraTarget.z
    };
}

Vec3 along(glm::vec3 const& direction, float blocks) {
    return {direction.x * blocks, direction.y * blocks, direction.z * blocks};
}

float heightOf(Actor const& actor) {
    auto const& aabb = actor.getAABB();
    return std::max(aabb.max.y - aabb.min.y, 0.1F);
}

// The hand over a patted mob.
void drawHandQuad(BaseActorRenderContext& context, Actor& actor, Vec3 const& cameraTarget) {
    auto quad = PatManager::getInstance().getHandQuad(actor);
    if (!quad) {
        return;
    }
    auto const& config = PatPat::getInstance().getConfig();

    // The hand rides the name tag point down as the mob is squashed, whether or not the squash is shown.
    float height = heightOf(actor);
    float range  = std::min(config.patWeight / height, 1.0F);
    float squash = 1.0F - range * std::sin(std::numbers::pi_v<float> * easedProgress(*quad));
    Vec3  center = drawnFeet(context, actor, cameraTarget);
    center.y    += (height + kNameTagAbove) * squash + kHandAbove + quad->offsetY + config.animationOffsetY;

    // The x/z offsets are along the screen, as in the Java mod: right, and away from the viewer.
    ScreenContext& screen = context.mScreenContext;
    mce::Camera&   camera = screen.camera;
    center = center + along(camera.mRight, quad->offsetX + .85F * config.animationOffsetX)
           + along(camera.mForward, quad->offsetZ + .85F * config.animationOffsetZ);

    // PatPatClientManager#getAnimationProgress: the eased progress picks the frame.
    int frame = std::clamp(
        static_cast<int>(std::floor(static_cast<float>(quad->frames) * easedProgress(*quad))),
        0,
        quad->frames - 1
    );
    float u0 = static_cast<float>(frame) / static_cast<float>(quad->frames);
    float u1 = static_cast<float>(frame + 1) / static_cast<float>(quad->frames);
    float v0 = 0, v1 = 1;
    if (quad->scaleX < 0) {
        std::swap(u0, u1);
    }
    if (quad->scaleY < 0) {
        std::swap(v0, v1);
    }

    drawSprites(
        context,
        quad->texture,
        {{center, kHandHalfSize * std::abs(quad->scaleX), kHandHalfSize * std::abs(quad->scaleY), u0, v0, u1, v1}}
    );
}

// "x10" up and to the right of the hand, a little closer to the viewer so a big animation doesn't cover it.
void drawSeriesCounter(BaseActorRenderContext& context, Actor& actor, Vec3 const& cameraTarget) {
    auto running = PatManager::getInstance().getSeries(actor);
    if (!running) {
        return;
    }
    constexpr float kGlyphHeight = .3F, kRight = .5F, kUp = .25F, kCloser = .3F;
    float           tall = kGlyphHeight * series::pop(running->count, running->sinceMs);
    if (tall <= 0) {
        return;
    }
    float        wide = tall * series::kGlyphAspect;
    std::string  text = "x" + std::to_string(running->count);
    auto         row  = static_cast<float>(series::tier(running->count));

    ScreenContext& screen = context.mScreenContext;
    mce::Camera&   camera = screen.camera;
    Vec3           middle = drawnFeet(context, actor, cameraTarget);
    middle.y += heightOf(actor) + kNameTagAbove + kHandAbove;
    middle    = middle + along(camera.mUp, kUp) - along(camera.mForward, kCloser)
           + along(camera.mRight, kRight + kGlyphHeight * series::kGlyphAspect * static_cast<float>(text.size()) / 2);

    std::vector<Sprite> sprites;
    for (size_t i = 0; i < text.size(); ++i) {
        auto  column = static_cast<float>(text[i] == 'x' ? 0 : text[i] - '0' + 1);
        float u      = column / series::kColumns, v = row / series::kTiers;
        float shift  = (static_cast<float>(i) - static_cast<float>(text.size() - 1) / 2) * wide;
        sprites.push_back({middle + along(camera.mRight, shift), wide / 2, tall / 2, u, v,
                           u + series::kGlyphU / series::kColumns, v + series::kGlyphV / series::kTiers});
    }
    drawSprites(context, series::kTexture, sprites);
}

// Calls `render` with the camera world matrix squashed around the actor's feet, if it is being patted.
template <class Fn>
void renderSquashed(
    BaseActorRenderContext& context,
    Actor&                  actor,
    Vec3 const&             cameraTarget,
    char const*             path,
    Fn&&                    render
) {
    logRenderPathOnce(path, actor);
    if (gSquashing == &actor) {
        return render();
    }
    auto squish = PatManager::getInstance().getSquish(actor);
    if (!squish) {
        return render();
    }

    // The world matrix is camera relative, so the pivot is the entity's feet minus the camera target.
    auto const& aabb = actor.getAABB();
    Vec3        pivot{
        (aabb.min.x + aabb.max.x) / 2.0F - cameraTarget.x,
        aabb.min.y - cameraTarget.y,
        (aabb.min.z + aabb.max.z) / 2.0F - cameraTarget.z
    };

    ScreenContext& screen = context.mScreenContext;
    mce::Camera&   camera = screen.camera;
    MatrixStack&   stack  = camera.worldMatrixStack;
    auto           pushed = stack.push(false); // pops the matrix when it goes out of scope
    Matrix&        matrix = *pushed.mat;
    matrix.translate(pivot.x, pivot.y, pivot.z);
    matrix.scale(1.0F, *squish, 1.0F);
    matrix.translate(-pivot.x, -pivot.y, -pivot.z);

    if (!gSquishLogged.exchange(true)) {
        debugLog("squish applied via {} to {} (scaleY {})", path, actor.getTypeName(), *squish);
    }

    gSquashing = &actor;
    render();
    gSquashing = nullptr;
}

// Turns a patted mob's head to whoever pats it while it is drawn, and back afterwards: the game keeps moving
// it as before.
class LookingHead {
public:
    explicit LookingHead(Actor& actor) {
        auto look = PatManager::getInstance().getLook(actor);
        if (!look || look->weight <= 0) {
            return;
        }
        auto head = actor.getEntityContext().tryGetComponent<ActorHeadRotationComponent>();
        auto body = actor.getEntityContext().tryGetComponent<MobBodyRotationComponent>();
        if (!head || !body) {
            return;
        }
        mHead     = &*head;
        mRotation = &*actor.mBuiltInComponents->mActorRotationComponent.get();
        mSaved    = {mHead->mYHeadRot, mHead->mYHeadRotO, mRotation->mRot->x, mRotation->mRotPrev->x};

        auto const& aabb = actor.getAABB();
        Vec3        eyes{(aabb.min.x + aabb.max.x) / 2, aabb.min.y + (aabb.max.y - aabb.min.y) * .85F,
                         (aabb.min.z + aabb.max.z) / 2};
        float dx = look->at.x - eyes.x, dy = look->at.y - eyes.y, dz = look->at.z - eyes.z;
        float yaw   = -std::atan2(dx, dz) * 180 / std::numbers::pi_v<float>;
        float pitch = -std::atan2(dy, std::sqrt(dx * dx + dz * dz)) * 180 / std::numbers::pi_v<float>;
        // Not further round than a neck goes, from where the body faces.
        float bodyYaw = body->mYBodyRot;
        float turn    = std::clamp(std::remainder(yaw - bodyYaw, 360.F), -75.F, 75.F);
        auto  toward  = [&](float from, float to) { return from + std::remainder(to - from, 360.F) * look->weight; };
        float newYaw   = toward(mHead->mYHeadRot, bodyYaw + turn);
        float newPitch = toward(mRotation->mRot->x, std::clamp(pitch, -50.F, 40.F));
        mHead->mYHeadRot = mHead->mYHeadRotO = newYaw;
        mRotation->mRot->x = mRotation->mRotPrev->x = newPitch;
    }
    ~LookingHead() {
        if (mHead) {
            mHead->mYHeadRot  = mSaved[0];
            mHead->mYHeadRotO = mSaved[1];
            mRotation->mRot->x     = mSaved[2];
            mRotation->mRotPrev->x = mSaved[3];
        }
    }
    LookingHead(LookingHead const&)            = delete;
    LookingHead& operator=(LookingHead const&) = delete;

private:
    ActorHeadRotationComponent* mHead     = nullptr;
    ActorRotationComponent*     mRotation = nullptr;
    std::array<float, 4>        mSaved{};
};

// The actor through one render hook: squashed if patted, looking at the patter, then its quad hand and the
// series counter, drawn by the outermost hook.
template <class Fn>
void renderPatted(
    BaseActorRenderContext& context,
    Actor&                  actor,
    Vec3 const&             cameraTarget,
    char const*             path,
    Fn&&                    render
) {
    ++gRenderDepth;
    {
        std::optional<LookingHead> looking;
        if (gRenderDepth == 1) {
            looking.emplace(actor);
        }
        renderSquashed(context, actor, cameraTarget, path, std::forward<Fn>(render));
    }
    if (gRenderDepth == 1) {
        drawHandQuad(context, actor, cameraTarget);
        drawSeriesCounter(context, actor, cameraTarget);
    }
    --gRenderDepth;
}

} // namespace

// Keep patted mobs out of the batched V2 renderer so they are drawn through the hookable path below,
// where they get squashed and their hand gets drawn.
LL_TYPE_INSTANCE_HOOK(
    DataDrivenV2AddActorHook,
    ll::memory::HookPriority::Normal,
    DataDrivenRendererV2,
    &DataDrivenRendererV2::tryAddActor,
    bool,
    Actor&                                actor,
    std::shared_ptr<ActorRenderer> const& renderer,
    ShadowContext                         shadowContext
) {
    logRenderPathOnce("DataDrivenRendererV2::tryAddActor", actor);
    auto& manager = PatManager::getInstance();
    if (manager.getSquish(actor) || manager.getHandQuad(actor) || manager.getSeries(actor) || manager.getLook(actor)) {
        return false;
    }
    return origin(actor, renderer, shadowContext);
}

LL_TYPE_INSTANCE_HOOK(
    ActorRenderSimpleHook,
    ll::memory::HookPriority::Normal,
    ActorRenderDispatcher,
    static_cast<void (ActorRenderDispatcher::*)(BaseActorRenderContext&, Actor&, bool)>(&ActorRenderDispatcher::render),
    void,
    BaseActorRenderContext& context,
    Actor&                  entity,
    bool                    ignoreLighting
) {
    renderPatted(context, entity, getCameraTarget(context), "ActorRenderDispatcher::render(3)", [&] {
        origin(context, entity, ignoreLighting);
    });
}

LL_TYPE_INSTANCE_HOOK(
    ActorRenderHook,
    ll::memory::HookPriority::Normal,
    ActorRenderDispatcher,
    static_cast<void (ActorRenderDispatcher::*)(
        BaseActorRenderContext&,
        Actor&,
        Vec3 const&,
        Vec3 const&,
        Vec2 const&,
        bool
    )>(&ActorRenderDispatcher::render),
    void,
    BaseActorRenderContext& context,
    Actor&                  entity,
    Vec3 const&             cameraTargetPos,
    Vec3 const&             pos,
    Vec2 const&             rot,
    bool                    ignoreLighting
) {
    renderPatted(context, entity, cameraTargetPos, "ActorRenderDispatcher::render(6)", [&] {
        origin(context, entity, cameraTargetPos, pos, rot, ignoreLighting);
    });
}

LL_TYPE_INSTANCE_HOOK(
    DataDrivenRenderHook,
    ll::memory::HookPriority::Normal,
    DataDrivenRenderer,
    &DataDrivenRenderer::$render,
    void,
    BaseActorRenderContext& context,
    ActorRenderData&        renderData
) {
    Actor* actor = renderData.mActor;
    if (actor == nullptr) {
        return origin(context, renderData);
    }
    renderPatted(context, *actor, getCameraTarget(context), "DataDrivenRenderer::render", [&] {
        origin(context, renderData);
    });
}

// Port of the "hidingNicknameEnabled" option: no name tag above a mob while it is patted.
LL_TYPE_INSTANCE_HOOK(
    NameTagHook,
    ll::memory::HookPriority::Normal,
    ActorRenderDispatcher,
    &ActorRenderDispatcher::extractRenderTextObjects,
    std::vector<NameTagRenderObject>,
    Font&              font,
    Tessellator&       tessellator,
    Actor&             actor,
    std::string const& str,
    Vec3               camTargetPos,
    float              a,
    mce::Color         color
) {
    auto const& config = PatPat::getInstance().getConfig();
    if (config.modEnabled && config.hidingNicknameEnabled && PatManager::getInstance().isPatted(actor)) {
        logRenderPathOnce("ActorRenderDispatcher::extractRenderTextObjects (hidden)", actor);
        return {};
    }
    return origin(font, tessellator, actor, str, camTargetPos, a, color);
}

// Port of PatPat's camera shaking (CameraMixin): while you are patted in first person, your eyes dip as
// your head is pressed down. setupCamera works out the positions the world is drawn from, so they are
// lowered after it.
float cameraDrop() {
    if (!PatPat::getInstance().getConfig().cameraShakeEnabled) {
        return 0;
    }
    auto client = ll::service::getClientInstance();
    if (!client) {
        return 0;
    }
    LocalPlayer* local = client->getLocalPlayer();
    if (local == nullptr || !firstPerson(*client)) {
        return 0;
    }
    auto scale = PatManager::getInstance().getPatScale(*local);
    if (!scale) {
        return 0;
    }
    float eyeHeight = std::max(local->getHeadPos().y - local->getAABB().min.y, 0.0F);
    return eyeHeight * (1.0F - *scale);
}

// Lowers a height for one frame. If the game didn't write it again since, the old value is put back first,
// so the dips never add up.
struct Lowered {
    float original = 0, lowered = 0;
    bool  active = false;

    void restore(float& y) {
        if (active && y == lowered) {
            y = original;
        }
        active = false;
    }
    void lower(float& y, float drop) {
        original = y;
        y       -= drop;
        lowered  = y;
        active   = true;
    }
};

LL_TYPE_INSTANCE_HOOK(
    CameraDipHook,
    ll::memory::HookPriority::Normal,
    LevelRendererPlayer,
    &LevelRendererPlayer::setupCamera,
    void,
    mce::Camera& camera,
    float        a
) {
    static Lowered position, target;

    Vec3& cameraPos = mCameraPos;
    Vec3& targetPos = mCameraTargetPos;
    position.restore(cameraPos.y);
    target.restore(targetPos.y);
    origin(camera, a);
    if (float drop = cameraDrop(); drop > 0) {
        position.lower(cameraPos.y, drop);
        target.lower(targetPos.y, drop);
    }
}

void installHooks() {
    CameraDipHook::hook();
    NameTagHook::hook();
    DataDrivenV2AddActorHook::hook();
    ActorRenderSimpleHook::hook();
    ActorRenderHook::hook();
    DataDrivenRenderHook::hook();
}

void removeHooks() {
    CameraDipHook::unhook();
    NameTagHook::unhook();
    DataDrivenV2AddActorHook::unhook();
    ActorRenderSimpleHook::unhook();
    ActorRenderHook::unhook();
    DataDrivenRenderHook::unhook();
}

} // namespace patpat

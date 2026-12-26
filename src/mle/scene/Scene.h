#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "Anim.h"
#include "Moving.h"
#include "mle/assets/AssetHnd.h"
#include "mle/finish/Finish.h"
#include "mle/lighting/DirectLight.h"
#include "mle/lighting/RadianceCascades.h"
#include "mle/render/GamePass.h"
#include "mle/shaders/scene.h"

namespace mle {
/// A model in the world. Its scale has to be above 0.
struct SceneModel {
    ModelHnd model{};  ///< While it loads it is a box.
    Moving<cook::Transform> place{};
    AnimPlayer anim{};  ///< For a model with a skeleton. Without a clip it has the pose of rest.
    /// Something in a hand: the number of the model in SceneView::models that holds it, which has to come before this one. Then `joint` and `place` are
    /// those of a socket, see Model::socket().
    u32 held_by = NO_INDEX;
    u32 joint = NO_INDEX;
    /// How it is in the way of indirect light. With OCCLUDER_NORMAL, something that glows is only light, like a flame. Small things close to a flame,
    /// like its torch, should be OCCLUDER_NONE: they are smaller than what the light can see, and their shadows flicker when the camera moves.
    u32 occluder = OCCLUDER_SOLID;
    bool is_ground = false;  ///< The others stand on it.
};

/// What a game shows of its world.
struct SceneView {
    Moving<Camera> camera{};
    std::vector<SceneModel> models{};
    std::vector<Lamp> lamps{};           ///< They throw no shadows. For a light that does, let a model glow.
    std::vector<GlowingLight> lights{};  ///< What glowing models give, for the time when they are outside of the picture
    Daylight day{};                      ///< Its ground is what lights things from below at the edge of the picture.
    Fog fog{};
    Grading grading{};
    f32 exposure = 1.0F;
    f32 ground = 0.0F;           ///< z of the ground in the middle of the picture
    vec2f heights{0.0F, 10.0F};  ///< The lowest and the highest z of everything, see SunShadow. Less makes shadows sharper.
};

/// How far the ground in the middle of the picture has moved, in pixels. The grid of the cascades sticks to it.
class GroundMotion final {
  public:
    /// For each picture
    void next(const ViewData& view, f32 ground);

    [[nodiscard]] vec2i moved() const { return vec2i{glm::round(moved_)}; }
    /// From the camera to that ground
    [[nodiscard]] f32 distance() const { return distance_; }

  private:
    std::optional<vec3f> middle_;  // Of the last picture. None when it had no ground there.
    vec2d moved_{0.0};
    f32 distance_ = 1.0F;
};

/// Draws a SceneView: models with the light of sun, sky, lamps and of everything that glows.
///
/// void World::draw(FramePacket& packet) {
///     auto& view = packet.reuse<SceneView>();
///     view.camera = camera_;
///     view.models.assign(...);  // All of it, because it is an older one.
///     packet.draw(scene_, PassPlace::BEFORE_UI);
///     packet.moving = true;
/// }
///
/// Materials with alpha = "blend" or a surface of their own look as if they had neither. Setting: gfx.indirect_light
class Scene final : public GamePass {
  public:
    void add(Graph& g, const FramePacket& packet, GraphImage target) override;

    /// All images have a guard band around what somebody sees, see ViewCI.
    struct Out {
        ViewData view{};
        GBuffer gbuffer;
        GraphImage ground_depth{};  ///< As if there was only ground
        Lights lights;
        GraphImage lit{};
    };
    /// Everything up to the light, for a picture of this size. Render thread, and once in each graph.
    [[nodiscard]] Out draw(Graph& g, const SceneView& scene, f32 alpha, vec2u size);

  private:
    struct Thing {
        const Model* model = nullptr;
        mat4f to_world{};
        AABB box;                  // In the world
        SceneJointPtr joints = 0;  // In the memory of this frame
        u32 occluder = 0;
        bool is_ground = false;
    };
    /// Things with the same model, one after the other
    struct Batch {
        const Model* model = nullptr;
        u32 first = 0;
        u32 count = 0;
    };
    struct Batches {
        SceneInstancePtr instances = 0;
        usize first = 0;  // In batches_
        usize count = 0;
    };

    /// Where the joints of a model are, and what the card needs for them
    void pose(const AnimPlayer& anim, const Model& model, f32 alpha, Thing& thing);
    /// Everything that a camera or the sun sees. The ground comes first, and things with the same model are next to each other.
    void collect(const SceneView& scene, f32 alpha);
    [[nodiscard]] Batches batches(std::span<const Thing> things, const mat4f& view_proj);
    /// The pipeline for a material is at [it has holes][it has two sides].
    using Pipelines4 = std::array<std::array<GraphicsPipeline<ScenePC>, 2>, 2>;
    void draw(Pass& p, const Batches& batches, const Pipelines4& pipelines) const;
    [[nodiscard]] static Pipelines4 surfaces();
    [[nodiscard]] static Pipelines4 shadows();
    [[nodiscard]] static GiQuality wantedQuality();

  private:
    Pipelines4 surfaces_ = surfaces();
    Pipelines4 shadows_ = shadows();
    GraphicsPipeline<IndirectPC> indirect_ = Pipelines::i().add<IndirectPC>(GraphicsCI{.name = "Indirect",
                                                                                       .vert = "mle/shaders/fullscreen.vert",
                                                                                       .frag = "mle/shaders/indirect.frag",
                                                                                       .colors = {DirectLight::LIT},
                                                                                       .blend = Blend::ADDITIVE});
    GraphicsPipeline<PicturePC> picture_ = Pipelines::i().add<PicturePC>(GraphicsCI{.name = "Scene.Picture",
                                                                                    .vert = "mle/shaders/fullscreen.vert",
                                                                                    .frag = "mle/shaders/picture.frag",
                                                                                    .colors = {Fmt::BGRA8_SRGB},
                                                                                    .blend = Blend::PREMULTIPLIED});
    DirectLight direct_;
    GiQuality quality_ = wantedQuality();
    RadianceCascades cascades_{quality_};
    Finish finish_;
    GroundMotion ground_;
    // Of this picture
    /// For things in its hands
    struct Holder {
        mat4f to_world{};
        usize first_joint = 0;  // In joints_
        usize joints = 0;
    };
    std::vector<Holder> holders_;  // One for each model
    std::vector<mat4f> joints_;    // From each joint of all models to its model
    std::vector<cook::Transform> pose_;
    std::vector<Thing> things_;
    std::vector<Batch> batches_;
};
}  // namespace mle

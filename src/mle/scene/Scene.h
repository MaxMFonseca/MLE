#pragma once

#include <array>
#include <chrono>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Anim.h"
#include "LiveMesh.h"
#include "Marks.h"
#include "Moving.h"
#include "mle/assets/AssetHnd.h"
#include "mle/effects/Particles.h"
#include "mle/finish/Finish.h"
#include "mle/lighting/DirectLight.h"
#include "mle/lighting/RadianceCascades.h"
#include "mle/render/GamePass.h"
#include "mle/shaders/particles.h"
#include "mle/shaders/scene.h"

namespace mle {
struct MaterialLook;

/// A model in the world. Its scale has to be above 0.
struct SceneModel {
    ModelHnd model{};    ///< While it loads it is a box.
    LiveMeshPtr live{};  ///< Triangles of the game itself, instead of a model
    Moving<cook::Transform> place{};
    AnimPlayer anim{};  ///< For a model with a skeleton. Without a clip it has the pose of rest.
    /// Something else that the joint `over_from` does, and all that hang on it: `over_from = model->joint("spine")` strikes while the legs run. See
    /// AnimPlayer::over(). Each of the two has its own events.
    AnimPlayer over{};
    u32 over_from = 0;
    /// Something in a hand: the number of the model in SceneView::models that holds it, which has to come before this one. Then `joint` and `place` are
    /// those of a socket, see Model::socket().
    u32 held_by = NO_INDEX;
    u32 joint = NO_INDEX;
    /// How it is in the way of indirect light. What glows is never in the way: it is only light. Small things close to something that glows should be
    /// OCCLUDER_NONE: they are smaller than what the light can see, and their shadows flicker when the camera moves.
    u32 occluder = OCCLUDER_SOLID;
    bool is_ground = false;  ///< The others stand on it.
    /// It is what is seen of a Lamp, like the flame of a torch: it throws no shadow, and its glow lights nothing, because the lamp does that.
    bool is_lamp = false;
    /// A Lamp is in it or right at it, like in a torch or a lantern. It throws no shadow in the light of this one, but in that of all others.
    bool holds_lamp = false;
    /// Nobody sees it, but sun and lamps do: it only throws shadows. So the light of the moon comes through the windows of a house without a roof, into which
    /// the camera looks from above. It is not in the way of indirect light.
    bool only_shadow = false;
    /// Below 1 it is see-through as a whole, like the preview of a building, and nobody sees its inner sides. Then it throws no shadow and is not in the way of
    /// light. The same is true for materials with alpha = "blend".
    f32 opacity = 1.0F;
    /// Only for what is see-through: a lower one is drawn first, no matter how far away it is. So water with -1 is below all smoke. Particles have 0.
    i32 order = 0;
    std::array<Color, 4> colors{WHITE, WHITE, WHITE, WHITE};  ///< For materials with thing_color. Their alpha does not count.
    /// All of it turns into this color, with light of its own, so it is as bright at night: white for somebody who is hit. The alpha says how far, from 0 to 1.
    /// It works with every material. The game lets it fade. What it holds has a flash of its own.
    Color flash{1.0F, 1.0F, 1.0F, 0.0F};

    static constexpr Color WHITE{1.0F, 1.0F, 1.0F};
};

/// A lamp that somebody carries. It is where he is in the picture, also between two steps of the game.
struct HeldLamp {
    Lamp lamp{};             ///< `pos` is relative to what holds it.
    u32 held_by = NO_INDEX;  ///< Like SceneModel::held_by
    u32 joint = NO_INDEX;    ///< Without one it does not sway like a hand, and neither do all the shadows around it.
};

/// Flat water that shows the world above it, like a calm lake. For that the world is drawn once more, from below the water. Surfaces of a game see it with
/// mirrored() in mle/surface.glsl. In it there is no fog, no paint on the ground, and the light from all around is that of the picture itself.
struct Mirror {
    AABB place{};      ///< Where the water is. Its top is the surface. As long as nobody sees it, nothing is drawn.
    f32 scale = 0.5F;  ///< Size of what is drawn, compared with the picture. Not above 1
};

/// What a game shows of its world.
struct SceneView {
    Moving<Camera> camera{};
    std::vector<SceneModel> models{};
    std::vector<GroundMark> marks{};
    std::vector<Lamp> lamps{};           ///< For what is seen of them, see SceneModel::is_lamp.
    std::vector<HeldLamp> held_lamps{};
    std::vector<GlowingLight> lights{};  ///< What glowing models give, for the time when they are outside of the picture
    std::vector<Moving<GlowingLight>> glows{};  ///< Light with nothing that is seen. Effects::draw() has written them, and more can come after it.
    ParticlesView particles{};                  ///< From Effects::draw()
    std::optional<Mirror> mirror{};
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
/// See-through things are drawn from far to near, by the middle of the boxes of their models, so two of them should not go through each other, and a window of
/// a large house is better a model of its own. For large water and the sky there is SceneModel::order. A material with a surface of its own looks like the
/// standard one until its shader is compiled, and when there is a mistake in it. If it is see-through, nobody sees it until then. Setting: gfx.indirect_light
class Scene final : public GamePass {
  public:
    void add(Graph& g, const FramePacket& packet, GraphImage target) override;

    /// What water shows
    struct InWater {
        mat4f view_proj{};
        GraphImage lit{};
        GraphImage depth{};
    };
    /// As if the camera didn't shake for Finish::taa()
    struct StillDepth {
        GraphImage all{};
        GraphImage ground{};  ///< As if there was only ground
    };
    /// All images have a guard band around what somebody sees, see ViewCI.
    struct Out {
        ViewData view{};
        ViewData still{};  ///< The same without the shake of Finish::taa(), for all that is drawn after drawAir()
        bool has_taa = false;
        f32 dt = 0.0F;  ///< Seconds since the last picture
        GBuffer gbuffer;
        GraphImage ground_depth{};  ///< As if there was only ground
        Lights lights;
        GraphImage lit{};
        std::optional<InWater> mirror{};
        std::optional<StillDepth> still_depth{};  ///< See stillDepth().
    };
    using Clock = std::chrono::steady_clock;
    /// Everything up to the light, for a picture of this size. `time` is that of the game in seconds, and says also how far things have moved since the last
    /// picture. `at` is FramePacket::time.at, for what fades also while the game stands still. Without it, a picture takes 1/60 s. Render thread, and once in
    /// each graph.
    [[nodiscard]] Out draw(Graph& g, const SceneView& scene, f32 alpha, vec2u size, f64 time = 0.0, Clock::time_point at = {});
    /// Then what is between the eye and these surfaces, into Out::lit: fog and see-through things. In the same graph, and never without it: only this takes
    /// the shake out of the picture again.
    void drawAir(Graph& g, Out& out);
    /// What is in front, for passes that draw with Out::still after drawAir(), like the mask of an outline. With gfx.taa, the first call draws everything once
    /// more, but only its depth. After draw(), in the same graph.
    [[nodiscard]] StillDepth stillDepth(Graph& g, Out& out);
    /// Warnings, into a picture of Finish::develop()
    void drawWarnings(Graph& g, Out& out, const GraphImage& picture);

  private:
    /// What a thing is made of. Only one of the two is there.
    struct Shape {
        const Model* model = nullptr;
        const LiveMesh* live = nullptr;

        [[nodiscard]] const Geometry& geometry() const { return live != nullptr ? live->geometry() : model->geometry(); }
        [[nodiscard]] const Material& material(const cook::MeshInfo::Submesh& submesh) const;
        /// Whether that part lets others through
        [[nodiscard]] bool isClear(const cook::MeshInfo::Submesh& submesh) const;
        auto operator<=>(const Shape&) const = default;
    };
    struct Thing {
        Shape shape;
        mat4f to_world{};
        AABB box;                  // In the world
        SceneJointPtr joints = 0;  // In the memory of this frame
        mat4f last_to_world{};     // In the last picture
        SceneJointPtr last_joints = 0;
        u32 occluder = 0;
        bool is_ground = false;
        bool is_lamp = false;
        bool holds_lamp = false;
        bool only_shadow = false;
        bool moves = true;
        std::array<u32, 4> colors{};
        u32 flash = 0;
        f32 opacity = 1.0F;
        i32 order = 0;
        u64 contents = LampShadows::ALWAYS;  // See contentsOf(). Only when a lamp with a shadow is near
    };
    /// Things with the same shape, one after the other
    struct Batch {
        Shape shape;
        u32 first = 0;
        u32 count = 0;
    };
    struct Batches {
        SceneInstancePtr instances = 0;
        usize first = 0;  // In batches_
        usize count = 0;
    };

    /// Where the joints of a model are, and what the card needs for them
    void pose(const SceneModel& one, const Model& model, f32 alpha, f32 last, Thing& thing);
    /// From something that this model holds to the world. holders_ has to have it.
    [[nodiscard]] mat4f inHand(u32 held_by, u32 joint) const;
    /// The same for the last picture
    [[nodiscard]] mat4f wasInHand(u32 held_by, u32 joint) const;
    /// Everything that a camera or the sun sees. The ground comes first, and things with the same shape are next to each other.
    /// `last` is the alpha of the last picture, counted from the same step. So it can be below 0.
    void collect(const SceneView& scene, f32 alpha, f32 last);
    /// Whether each of them was in the same place in the last picture
    void compare();
    /// Fills seen_ with those that a camera or the sun sees. The same shapes stay next to each other.
    void find(std::span<const Thing> things, const mat4f& view_proj);
    /// Of seen_
    [[nodiscard]] Batches batches();
    void drawLampShadows(Graph& g, const ViewData& view, f32 dt);
    /// Another number as soon as something is different in its shadow, or LampShadows::ALWAYS
    [[nodiscard]] static u64 contentsOf(const Thing& thing);
    /// Of all in seen_, for LampShadows::change()
    [[nodiscard]] u64 contents() const;
    /// Something see-through
    struct ClearPart {
        const Thing* thing = nullptr;  // None: a particle, and `submesh` is its number.
        u32 submesh = NO_INDEX;        // NO_INDEX: the whole thing, with its front first
        f32 distance = 0.0F;           // Along the way that the camera looks
    };
    struct ClearDraw {
        std::optional<Shape> shape{};  // None: particles
        u32 submesh = NO_INDEX;
        u32 first = 0;
        u32 count = 0;
    };
    struct ClearMemory {
        SceneInstancePtr things = 0;
        ParticlePtr particles = 0;
        usize first = 0;  // In clear_draws_
        usize count = 0;
    };
    /// Adds to clear_draws_, from far to near.
    [[nodiscard]] ClearMemory collectClear(const ViewData& view);
    /// Into `lit`, in front of what has this depth
    void drawClear(Graph& g, const Lights& lights, const GraphImage& solid, const GraphImage& lit, const std::optional<InWater>& mirror);
    [[nodiscard]] std::optional<InWater> drawMirror(Graph& g, const SceneView& scene, f32 alpha, const Out& out, const DirectLight::In& light,
                                                    std::optional<LightAround> floating);
    /// Fills particles_ with those that somebody can see.
    void collect(const ParticlesView& particles, const ViewData& view, f32 alpha);
    [[nodiscard]] static SceneInstance toInstance(const Thing& thing);

    /// Everything that one shader for surfaces is needed for
    struct Shaders {
        /// At [MaterialLook::Alpha][it has two sides]
        using Each = std::array<std::array<GraphicsPipeline<ScenePC>, 2>, 3>;
        Each solid;
        Each shadow;
        Each front;  // Of a see-through thing, only its depth
        Each depth;  // Of a solid thing
        Each clear;

        explicit Shaders(const std::string& frag);
    };
    /// Compiles the shaders of its surfaces, also when nobody sees them yet
    void prepare(const Shape& shape);
    /// nullptr: something see-through whose shader is still compiled
    [[nodiscard]] const GraphicsPipeline<ScenePC>* pipeline(const MaterialLook& look, Shaders::Each Shaders::* kind);
    void draw(Pass& p, const Batches& batches, Shaders::Each Shaders::* kind);
    void draw(Pass& p, SceneInstancePtr instances, const ClearDraw& one, Shaders::Each Shaders::* kind);
    void draw(Pass& p, SceneInstancePtr instances, const Shape& shape, const cook::MeshInfo::Submesh& submesh, u32 first, u32 count,
              Shaders::Each Shaders::* kind);
    [[nodiscard]] static GiQuality wantedQuality();

  private:
    Shaders standard_{"mle/shaders/scene.frag"};
    std::map<std::string, Shaders> others_;  // Those of games, by their files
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
    LampShadows lamp_shadows_;
    FogLight fog_light_;
    Clock::time_point drawn_at_{};
    DirectLight direct_;
    GiQuality quality_ = wantedQuality();
    RadianceCascades cascades_{quality_};
    std::optional<mat4f> last_view_proj_;  // Of the last picture
    std::optional<mat4f> last_still_;      // And without its shake
    f64 last_time_ = 0.0;
    u32 number_ = 0;  // Of the picture
    Finish finish_;
    GroundMotion ground_;
    std::vector<u64> stands_;  // All things without joints: a number for shape and place, sorted
    std::vector<u64> stood_;   // Those of the last picture
    // Of this picture
    /// For things in its hands
    struct Holder {
        mat4f to_world{};
        mat4f last_to_world{};
        usize first_joint = 0;  // In joints_
        usize joints = 0;
    };
    std::vector<Lamp> lamps_;      // Those that somebody holds too
    std::vector<Holder> holders_;  // One for each model
    std::vector<mat4f> joints_;    // From each joint of all models to its model
    std::vector<mat4f> last_joints_;
    std::vector<cook::Transform> pose_;
    std::vector<Thing> things_;
    std::vector<const Thing*> seen_;
    std::vector<const Thing*> near_;  // All that a lamp can reach
    std::vector<Batch> batches_;
    std::vector<ClearPart> clear_parts_;
    Marks marks_;
    std::vector<ClearDraw> clear_draws_;
    std::vector<ParticleData> particles_;
    std::vector<GlowingLight> glows_;
    GraphicsPipeline<ParticlesPC> particle_ = Pipelines::i().add<ParticlesPC>(GraphicsCI{.name = "Scene.Particles",
                                                                                         .vert = "mle/shaders/particles.vert",
                                                                                         .frag = "mle/shaders/particles.frag",
                                                                                         .colors = {DirectLight::LIT},
                                                                                         .blend = Blend::PREMULTIPLIED,
                                                                                         .depth = GBuffer::DEPTH,
                                                                                         .depth_write = false});
};
}  // namespace mle

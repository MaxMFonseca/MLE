#pragma once

#include <optional>
#include <string>
#include <vector>

#include "../graph/GraphTest.h"
#include "mle/core/Console.h"
#include "mle/lighting/DirectLight.h"
#include "shaders/shapes.h"

// Pictures without models and materials: a small world of boxes and balls, drawn into the images of GBuffer by the card, and the light on it
// once more on the CPU, as slow and simple as possible.

/// Another value for a setting, for one test
class Setting final {
  public:
    MLE_NO_COPY_MOVE(Setting)
    Setting(const char* name, std::string_view value) :
        setting_(Console::i().find(name)),
        before_(setting_->toString()) {
        EXPECT_EQ(setting_->setFromString(value), Result::OK);
    }
    ~Setting() { EXPECT_EQ(setting_->setFromString(before_), Result::OK); }

  private:
    CVarBase* setting_;
    std::string before_;
};

struct Look {
    vec3f albedo{0.5F};
    f32 occlusion = 1.0F;
    vec3f emission{0.0F};
    f32 glow = 1.0F;
    f32 roughness = 1.0F;
    f32 metal = 0.0F;
    u32 occluder = OCCLUDER_SOLID;
};

/// Those that make trouble: small, odd, wide, and one where the images are larger than what somebody sees
const std::vector<ViewCI> SIZES = {{.visible = {64, 64}}, {.visible = {161, 91}}, {.visible = {336, 144}}, {.visible = {130, 71}, .guard = 19}};

class Stage final {
  public:
    /// Half of the size, along its own axes
    void box(vec3f center, vec3f size, const Look& look = {}, const quat& turn = glm::identity<quat>()) { add(center, size, look, turn, 0); }
    void ball(vec3f center, vec3f size, const Look& look = {}, const quat& turn = glm::identity<quat>()) { add(center, size, look, turn, 1); }
    /// Its surface is at z = 0, or on a slope that goes up along y.
    void ground(const Look& look = {}, f32 slope = 0.0F);

    [[nodiscard]] GBuffer draw(Graph& g, const ViewData& view) const;
    /// With another pipeline, in a pass that has everything it needs
    void draw(Pass& p, const GraphicsPipeline<ShapesPC>& pipeline, const ViewData& view, u32 number = 0) const;
    [[nodiscard]] SunShadow cast(Graph& g, const ViewData& view, const SunShadow::CI& ci) const;
    /// Nothing here ever moves, but `things` can say that something has.
    void cast(Graph& g, const ViewData& view, std::span<const Lamp> lamps, LampShadows& shadows, u64 things = 1) const;

    struct Hit {
        const Shape* shape = nullptr;  ///< None when the ray hits nothing
        f64 distance = inf<f64>();
        vec3f pos{};
        vec3f normal{};
    };
    [[nodiscard]] Hit trace(const Ray3f& ray) const;

    /// Everything that a surface can look like, on ground from -18, -10 to 18, 10
    static Stage random(u64 seed);

  private:
    void add(vec3f center, vec3f size, const Look& look, const quat& turn, u32 ball);

  private:
    std::vector<Shape> shapes_;
    GraphicsPipeline<ShapesPC> surface_ = Pipelines::i().add<ShapesPC>(GraphicsCI{
        .name = "Shapes",
        .vert = "shaders/shapes.vert",
        .frag = "shaders/shapes_surface.frag",
        .colors = GBuffer::colors(),
        .depth = GBuffer::DEPTH,
    });
    GraphicsPipeline<ShapesPC> shadow_ = Pipelines::i().add<ShapesPC>(GraphicsCI{
        .name = "Shapes.Shadow",
        .vert = "shaders/shapes.vert",
        .frag = "shaders/shapes_shadow.frag",
        .depth = Fmt::D32F,
        .depth_clamp = true,
    });
};

/// From above, as in a game. Pitch 1.57 looks straight down, and y is up in the picture.
Camera gameCamera(vec3f target = vec3f{0.0F}, f32 pitch = 1.25F, f32 distance = 23.75F);

struct Shot {
    // Everything that DirectLight needs besides the images
    Camera camera = gameCamera();
    ViewCI view{.visible = {160, 90}};
    Daylight day{};
    std::vector<Lamp> lamps{};
    bool shadow = false;
    vec2f heights{0.0F, 3.0F};
    bool ambient = true;
    LampShadows* lamp_shadows = nullptr;
    u64 lamp_things = 1;  ///< Another number: something has moved.
};
/// All passes of a shot, up to the light
struct Lit {
    ViewData view{};
    GBuffer gbuffer;
    DirectLight::Out light;
};
Lit drawLit(Graph& g, DirectLight& direct, const Stage& stage, const Shot& shot);

struct Photo {
    vec2u size{};
    std::vector<vec4f> lit;
    std::vector<vec3f> source;

    [[nodiscard]] vec4f at(vec2u pixel) const { return lit.at((usize{pixel.y} * size.x) + pixel.x); }
    [[nodiscard]] vec3f sourceAt(vec2u pixel) const { return source.at((usize{pixel.y} * size.x) + pixel.x); }
    /// Where a place in the world is seen
    [[nodiscard]] vec2u pixelOf(const Shot& shot, vec3f pos) const;
};
Photo photograph(const Stage& stage, const Shot& shot);

/// What mle/light.glsl says about places in the world, with the light of a shot
std::vector<LightProbeResult> probeLight(const Stage& stage, const Shot& shot, const std::vector<LightProbe>& probes);

/// A color in R11G11B10F. What glm has for this is wrong for the smallest numbers.
vec3f unpackLight(u32 packed);

/// An image of a graph as numbers, when the graph has run. Any format that the lighting uses.
class Pixels final {
  public:
    Pixels() = default;
    Pixels(Graph& g, const GraphImage& image);
    [[nodiscard]] std::vector<vec4f> read(const GpuPoint& point) const;

  private:
    Fmt format_ = Fmt::UNDEFINED;
    BufferHnd buffer_;
};

// The same light on the CPU

/// Light with the power 1 from one direction, as the eye sees it on a surface
vec3f referenceBrdf(const Look& look, vec3f normal, vec3f to_light, vec3f to_eye);
/// Sun and lamps, all of them. The shadow of the sun has hard edges.
vec3f referenceLight(const Look& look, vec3f pos, vec3f normal, vec3f to_eye, const Shot& shot, f32 sun_seen = 1.0F);
/// What the eye sees of the light from all around when nothing is in its way
vec3f referenceAround(const Look& look, vec3f normal, vec3f to_eye, const Daylight& day);
Look lookOf(const Shape& shape);

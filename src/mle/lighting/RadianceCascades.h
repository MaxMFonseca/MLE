#pragma once

#include <array>
#include <optional>
#include <span>

#include "CascadeMath.h"
#include "mle/gpu/Pipelines.h"
#include "mle/graph/Graph.h"
#include "mle/shaders/view.h"

namespace mle {
/// Something that glows without being solid, like fire or magic
struct GlowingLight {
    vec3f center{};
    f32 half_width = 0.2F;
    f32 half_height = 0.2F;
    vec3f intensity{};  ///< Far away it gives intensity * cos / distance^2.
};
/// For Moving<GlowingLight>
[[nodiscard]] inline GlowingLight between(const GlowingLight& a, const GlowingLight& b, f32 t) {
    return {.center = glm::mix(a.center, b.center, t),
            .half_width = std::lerp(a.half_width, b.half_width, t),
            .half_height = std::lerp(a.half_height, b.half_height, t),
            .intensity = glm::mix(a.intensity, b.intensity, t)};
}

/// Light from all around for each place in a picture, see mle/light.glsl. Its numbers are those of LightData.
struct LightAround {
    std::array<GraphImage, 3> colors{};
    vec2f scale{1.0F};
    vec2f offset{0.0F};
    /// ViewData::view_proj of the picture that it belongs to, when another one uses it
    std::optional<mat4f> view_proj{};
};

/// Light that surfaces, glowing things and the sky send to each other, from what the camera sees. CascadeMath.h says how it works. One is enough for
/// all views. Render thread.
/// It is made for cameras that look down. It keeps the height of a light and its place in the picture, so the camera has to be at least 1 higher than the
/// middle of each light. From lower the light gets lost or is in a wrong place.
class RadianceCascades final {
  public:
    struct In {
        const ViewData& view;
        f32 distance = 1.0F;    ///< From the camera to the ground in the middle of the picture
        vec2i ground_moved{0};  ///< Pixels that this ground has moved since the start. Add up the exact steps, and round only the sum.
        vec3f sun_dir{0.0F, 0.0F, 1.0F};
        vec3f sky{0.0F};                         ///< What a ray sees that leaves the picture upwards
        vec3f far_ground{0.0F};                  ///< And downwards: how bright open ground is
        std::span<const GlowingLight> lights{};  ///< All that can be outside of the picture. Those inside of it are in `media`.
        std::span<const GlowingLight> glows{};   ///< Balls of light with nothing that is seen, inside of the picture or not

        // Those of GBuffer and DirectLight
        GraphImage depth{};
        GraphImage ground_depth{};  ///< A copy of the depth when only the ground was drawn: where nothing is on it, both are exactly the same.
        GraphImage normal{};
        GraphImage emission{};
        GraphImage extra{};
        GraphImage source{};

        /// Glowing air: the average for each texel of the small pictures, see cascades::Layout. Both add up.
        struct Media {
            GraphImage light{};  ///< Radiance that the camera sees
            GraphImage shape{};  ///< Middle and half height in the world / AIR_UNITS, and the place from the middle / AIR_TEXELS, times r + g + b
        };
        std::optional<Media> media{};

        /// The camera of the last picture. Probes sit on what the camera sees, so when it moves they are on other things in each picture, and what they find is
        /// a little different. With this the light changes slowly, but new light is there at once. Without it every picture is on its own, also for the
        /// next one. Only one view of a graph can have it.
        std::optional<mat4f> last_view_proj{};
        f32 dt = 0.0F;  ///< Seconds since that picture
    };
    struct Out {
        /// What a white card at each pixel sends back, or white metal where metal is, for `aroundColor() * light`, and 1 / depth, which is below 0 for what
        /// moves. As large as the G-buffer, but only the visible part has something in it.
        GraphImage light{};
        /// Of the probes of the first cascade: a vector and a number for red, green and blue. A surface gets dot(vector, normal) + number.
        std::array<GraphImage, 3> colors{};
        /// The same for what floats over the surfaces, like water and smoke: without the light of probes that look to a side
        std::array<GraphImage, 3> floating{};
        cascades::Layout layout;

        // What the passes give to each other
        GraphImage solid{};
        GraphImage source{};
        GraphImage emission{};
        GraphImage normal{};
        GraphImage air{};
        GraphImage air_shape{};
        GraphImage whole{};                                    ///< All energy that gets to those probes, no matter from where: for metal
        GraphBuffer probes{};                                  ///< Of all cascades
        std::array<GraphBuffer, cascades::MAX_LEVELS> rays{};  ///< The first cascade has none.

        /// For surfaces that another picture shows, like a mirror
        [[nodiscard]] LightAround around() const;
        /// For things that are not in the images of the camera, like glass and smoke
        [[nodiscard]] LightAround aroundFloating() const;
    };

    explicit RadianceCascades(GiQuality quality = GiQuality::MEDIUM) { setQuality(quality); }
    void setQuality(GiQuality quality);

    /// Between Gpu::beginFrame() and Gpu::endFrame(). Nothing when the quality is OFF, or the picture is too small or
    /// larger than MAX_SIZE: then every place gets the sky.
    [[nodiscard]] std::optional<Out> draw(Graph& g, const In& in) const;

  private:
    template <typename PC>
    static ComputePipeline<PC> add(const char* name, const char* shader, const ShaderConstants& constants = {});
    /// Smaller pictures of the air, for rays that go far
    void makeAirMips(Graph& g, const Out& out) const;
    /// From the last one to the first, which gives the light of the probes
    void drawCascades(Graph& g, const In& in, const cascades::CascadeData& data, Out& out) const;
    /// Out::floating, from the light of the probes
    void drawFloating(Graph& g, const cascades::CascadeData& data, Out& out) const;
    /// The light of each pixel, from the probes around it and from the last picture
    void drawPixels(Graph& g, const In& in, const cascades::CascadeData& data, Out& out) const;

  private:
    std::optional<cascades::Settings> settings_;  // None when it is OFF
    ComputePipeline<cascades::CascadeSurfacesPC> surfaces_;
    ComputePipeline<cascades::CascadeEdgesPC> edges_;
    GraphicsPipeline<cascades::CascadeGlowPC> glow_;
    ComputePipeline<cascades::CascadeAirPC> air_;
    ComputePipeline<cascades::CascadeAirPC> air_mips_;
    ComputePipeline<cascades::CascadeProbesPC> probes_;
    ComputePipeline<cascades::CascadePC> cascade_;
    ComputePipeline<cascades::CascadePC> first_cascade_;
    ComputePipeline<cascades::CascadeFloatingPC> floating_;
    ComputePipeline<cascades::CascadeLimitsPC> limits_;
    ComputePipeline<cascades::CascadePixelsPC> pixels_;
};
}  // namespace mle

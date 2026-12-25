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

/// Light that surfaces, glowing things and the sky send to each other, from what the camera sees. CascadeMath.h says how it works. One is enough for
/// all views. Render thread.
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
    };
    struct Out {
        /// What a white card at each pixel sends back, for `albedo * light`. As large as the G-buffer, but only the visible part has something in it.
        GraphImage light{};
        /// Of the probes of the first cascade: a vector and a number for red, green and blue. A surface gets dot(vector, normal) + number.
        std::array<GraphImage, 3> colors{};
        cascades::Layout layout;

        // What the passes give to each other
        GraphImage solid{};
        GraphImage source{};
        GraphImage emission{};
        GraphImage normal{};
        GraphImage air{};
        GraphImage air_shape{};
        GraphBuffer probes{};                                  ///< Of all cascades
        std::array<GraphBuffer, cascades::MAX_LEVELS> rays{};  ///< The first cascade has none.
    };

    explicit RadianceCascades(GiQuality quality = GiQuality::MEDIUM) { setQuality(quality); }
    void setQuality(GiQuality quality);

    /// Between Gpu::beginFrame() and Gpu::endFrame(). Nothing when the quality is OFF, or the picture is too small or
    /// larger than MAX_SIZE: then every place gets the sky.
    [[nodiscard]] std::optional<Out> draw(Graph& g, const In& in) const;

  private:
    template <typename PC>
    static ComputePipeline<PC> add(const char* name, const char* shader, const ShaderConstants& constants = {});

  private:
    std::optional<cascades::Settings> settings_;  // None when it is OFF
    ComputePipeline<cascades::CascadeSurfacesPC> surfaces_;
    ComputePipeline<cascades::CascadeEdgesPC> edges_;
    ComputePipeline<cascades::CascadeAirPC> air_;
    ComputePipeline<cascades::CascadeAirPC> air_mips_;
    ComputePipeline<cascades::CascadeProbesPC> probes_;
    ComputePipeline<cascades::CascadePC> cascade_;
    ComputePipeline<cascades::CascadePC> first_cascade_;
    ComputePipeline<cascades::CascadePixelsPC> pixels_;
};
}  // namespace mle

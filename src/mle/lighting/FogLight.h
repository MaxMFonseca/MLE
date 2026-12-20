#pragma once

#include <array>
#include <optional>

#include "mle/graph/Graph.h"
#include "mle/shaders/fog_light.h"
#include "mle/shaders/view.h"

namespace mle {
class Lights;

/// The light in the fog, everywhere between the eye and the end of the picture. See FogLight.
struct FogAir {
    GraphImage volume{};
    vec2u count{};  ///< So many places next to each other, in one slice
    vec2f scale{};  ///< The same, but only up to the edge of the picture
    f32 near = 0.0F;
    f32 far = 1.0F;
};

/// Gives fog the light of sun and lamps with their shadows, and lets the mist drift in patches. Without it, fog has the light of the surface behind it.
///
/// First it finds the light and the patches in cells that are fixed in the world. The camera only decides which of them are needed, so nothing in them
/// changes when it moves, and nobody has to mix this picture with the last ones. Then it adds them up along the rays of the camera, for one in so many
/// pixels and in slices from near to far. mle/fog.glsl reads that: it only gives the color of the fog and how patchy it is. How much the fog hides is
/// calculated for each pixel.
///
/// lights.setAir(fog_light_.draw(g, {.lights = lights, .ground = ground, .time = time}));
///
/// Setting: gfx.fog_light. One is enough for one view. Render thread.
class FogLight final {
  public:
    struct In {
        const Lights& lights;  ///< After setAround()
        f32 ground = 0.0F;     ///< z of the ground in the middle of the picture
        f32 time = 0.0F;       ///< In seconds. The mist only drifts while it goes on.
    };

    /// Nothing when the view has neither mist nor haze.
    [[nodiscard]] std::optional<FogAir> draw(Graph& g, const In& in);

  private:
    /// Where the cells begin for this view. Always a whole number of cells.
    [[nodiscard]] static vec3f originOf(const ViewData& view, f32 ground, u32 level);
    /// The depths between which there can be fog
    [[nodiscard]] static vec2f depthsOf(const ViewData& view, f32 ground);

  private:
    ComputePipeline<FogCellsPC> cells_ = Pipelines::i().add<FogCellsPC>(ComputeCI{.name = "Fog.Cells", .shader = "mle/shaders/fog_cells.comp"});
    ComputePipeline<FogVolumePC> volume_ = Pipelines::i().add<FogVolumePC>(ComputeCI{.name = "Fog.Volume", .shader = "mle/shaders/fog_volume.comp"});
    vec2d drift_{0.0};
    f32 time_ = 0.0F;
};
}  // namespace mle

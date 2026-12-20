#pragma once

#include <vector>

#include "Fog.h"
#include "mle/graph/Graph.h"
#include "mle/math/Camera.h"
#include "mle/shaders/view.h"

namespace mle {
struct ViewCI {
    vec2u visible{};  ///< Size of the picture that somebody sees
    u32 guard = 0;    ///< Pixels around it, for light from things that are just outside
    f32 exposure = 1.0F;
    f32 time = 0.0F;  ///< In seconds, for things that move in shaders
    Fog fog{};
};
/// What p.view() needs for all shaders with mle/gbuffer.glsl. Passes that read images or light add their numbers: GBuffer::ids() and Lights::view().
[[nodiscard]] ViewData viewData(const Camera& camera, const ViewCI& ci);

/// The images between the surfaces of a world and their light. mle/gbuffer.glsl writes and reads them.
///
/// const GBuffer gbuffer{g, view};
/// auto pass = g.graphics("Models");
/// gbuffer.draw(pass, Clear{});
/// pass.run([=, this](Pass& p) { p.view(view); ... });
struct GBuffer {
    static constexpr auto ALBEDO = Fmt::RGBA8_SRGB;    ///< Base color, and the occlusion of the material
    static constexpr auto NORMAL = Fmt::A2B10G10R10;   ///< Normal, roughness, and OCCLUDER_
    static constexpr auto EMISSION = Fmt::R11G11B10F;  ///< Linear, and not limited to 1
    static constexpr auto EXTRA = Fmt::RGBA16F;  ///< Metal, glow, and by how many pixels it has moved since the last picture, or without gfx.taa only whether
    static constexpr auto DEPTH = Fmt::D32F;           ///< 1 is close, and 0 is far away.
    /// For GraphicsCI::colors, in the order of writeSurface()
    [[nodiscard]] static std::vector<Fmt> colors() { return {ALBEDO, NORMAL, EMISSION, EXTRA}; }

    GraphImage albedo{};
    GraphImage normal{};
    GraphImage emission{};
    GraphImage extra{};
    GraphImage depth{};

    GBuffer() = default;
    /// New ones for this frame. The first pass that draws into them has to clear them.
    GBuffer(Graph& g, const ViewData& view);

    /// The pass draws into all of them.
    void draw(PassBuilder<PassKind::GRAPHICS>& pass, const GraphLoad& load) const;
    /// The shaders of the pass read all of them.
    template <PassKind KIND>
    void sample(PassBuilder<KIND>& pass) const {
        pass.sample(albedo).sample(normal).sample(emission).sample(extra).sample(depth);
    }
    /// For ViewData::gbuffer, in a pass after sample()
    [[nodiscard]] GBufferIds ids(const Pass& p) const;
};
}  // namespace mle

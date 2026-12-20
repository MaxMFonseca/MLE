#pragma once

#include <optional>
#include <span>

#include "FogLight.h"
#include "GBuffer.h"
#include "LampShadows.h"
#include "LampTiles.h"
#include "RadianceCascades.h"
#include "SunShadow.h"
#include "mle/shaders/direct.h"

namespace mle {
/// The light of a day. A number that makes no sense counts as none, or it would make everything black.
[[nodiscard]] vec3f safeLight(const Color& color, f32 power);

/// Light of the sun and the sky. For the unit of all powers see lightColor().
struct Daylight {
    vec3f sun_dir{0.0F, 0.0F, 1.0F};  ///< To the sun, in any length
    Color sun_color = Color::WHITE;
    f32 sun_power = 1.0F;  ///< On something that faces the sun. When it is 0, nobody has to draw a SunShadow.
    Color sky_color = Color::WHITE;
    f32 sky_power = 0.2F;  ///< Flat ground gets all of it, and a wall half.
    Color ground_color = Color::BLACK;
    f32 ground_power = 0.0F;  ///< Light that comes back from the ground: the other half of a wall, and everything that looks down
};

/// All light of a view in one frame, for shaders that include mle/light.glsl. Copy it into the functions of passes.
///
/// auto pass = g.graphics("Water").depthRead(gbuffer.depth).color(light.lit, Keep{});
/// light.lights.sample(pass);
/// pass.run([=, this, lights = light.lights](Pass& p) { p.view(lights.view(p)); ... });
class Lights final {
  public:
    template <PassKind KIND>
    void sample(PassBuilder<KIND>& pass) const {
        if (shadow_map_) {
            pass.sample(*shadow_map_);
        }
        if (lamp_map_) {
            pass.sample(*lamp_map_);
        }
        if (around_) {
            pass.sample(around_->colors[0]).sample(around_->colors[1]).sample(around_->colors[2]);
        }
        if (air_) {
            pass.sample(air_->volume);
        }
    }
    /// For p.view(), in a pass after sample()
    [[nodiscard]] ViewData view(const Pass& p) const;
    /// Without the numbers of images
    [[nodiscard]] const ViewData& view() const { return view_; }
    /// Without it, the light from all around is the same everywhere: that of the sky and the ground.
    void setAround(const LightAround& around) { around_ = around; }
    /// Without it, fog has the light of the surface behind it.
    void setAir(const FogAir& air) { air_ = air; }

  private:
    friend class DirectLight;
    friend class Finish;
    friend class FogLight;

    ViewData view_{};
    std::optional<GraphImage> shadow_map_{};
    std::optional<GraphImage> lamp_map_{};
    std::optional<LightAround> around_{};
    std::optional<FogAir> air_{};
};

/// Turns surfaces into a picture with the light of sun, lamps and sky. One is enough for all views. Render thread.
class DirectLight final {
  public:
    struct In {
        const GBuffer& gbuffer;
        const ViewData& view;
        const Daylight& day;
        std::span<const Lamp> lamps{};
        std::optional<SunShadow> shadow{};  ///< Without one, the sun shines through everything.
        const LampShadows* lamp_shadows = nullptr;  ///< After begin() with the same lamps. Without them, the lamps do.
        bool source = false;                ///< Somebody needs Out::source.
        bool ambient = true;                ///< With the light of the sky, as if nothing was in its way. RadianceCascades have a better one.
        std::optional<LightAround> around{};  ///< Instead of the light of the sky, when some other picture knows it better. See LightAround::view_proj.
    };
    struct Out {
        // Both have the size of the G-buffer.
        /// Everything that the camera sees, not limited to 1. Where nothing was drawn, alpha is 0.
        GraphImage lit{};
        /// What lights the surroundings: the part `glow` of the emission, and the light of sun and lamps on surfaces without their reflections. Only
        /// when In::source asks for it.
        std::optional<GraphImage> source{};
        Lights lights;
    };

    // More than 4 bytes for a pixel, because R11G11B10F has steps that can be seen in the dark, and no alpha for pictures without a background.
    static constexpr auto LIT = Fmt::RGBA16F;
    static constexpr auto SOURCE = Fmt::R11G11B10F;  ///< Nobody sees it, only its average over many pixels.

    /// Between Gpu::beginFrame() and Gpu::endFrame()
    [[nodiscard]] Out draw(Graph& g, const In& in);

  private:
    ComputePipeline<DirectLightPC> pipeline_ = Pipelines::i().add<DirectLightPC>(ComputeCI{.name = "DirectLight", .shader = "mle/shaders/direct.comp"});
    LampTiles tiles_;
};
}  // namespace mle

#pragma once

#include <optional>
#include <span>

#include "Grading.h"
#include "mle/lighting/DirectLight.h"

namespace mle {
/// What the mask of Finish::outline() says with one number
struct Outline {
    Color line = Color::WHITE;   ///< Around the thing
    Color hidden = Color::ZERO;  ///< Over the parts of it that are behind something else
};

/// The way from light to the picture that somebody sees. Every function adds the passes of one step to a graph, and what nobody calls costs
/// nothing. In this order, each of them if you want it:
///
/// finish_.fog(g, light.lights, gbuffer.depth, light.lit);
/// // Water, smoke and glass, into light.lit
/// auto picture = finish_.develop(g, view, light.lit, grading);
/// finish_.outline(g, mask, outlines, 2.0F, picture);
/// picture = finish_.antialias(g, picture);
/// picture = finish_.upscale(g, picture, window);
///
/// A step of a game is a full-screen pass in between, with mle/shaders/fullscreen.vert and the format PICTURE:
///
/// g.graphics("Iris").color(picture, Keep{}).run([=, this](Pass& p) {
///     p.bind(iris_, {.radius = radius});
///     p.draw(3);
/// });
///
/// Render thread.
class Finish final {
  public:
    MLE_NO_COPY_MOVE(Finish)

    Finish() = default;
    ~Finish() = default;

    static constexpr auto PICTURE = Fmt::RGBA8_SRGB;  ///< Of everything after develop(). Shaders read and write linear colors.

    /// How large the visible part of a view should be drawn for a window of this size, before upscale(). Setting: gfx.scale
    [[nodiscard]] static vec2u innerSize(vec2u window);

    /// Draws Fog into `lit`, over everything opaque. Nothing happens when the view has none.
    void fog(Graph& g, const Lights& lights, const GraphImage& depth, const GraphImage& lit) const;
    /// Bloom, exposure, tone curve and grading. The picture has the size of the visible part of the view. It is transparent where `lit` is, and its
    /// colors are multiplied with alpha already.
    [[nodiscard]] GraphImage develop(Graph& g, const ViewData& view, const GraphImage& lit, const Grading& grading = {}) const;
    /// Lines around things, and flat colors for what is hidden. The mask has the size of the G-buffer and the format R8, and mle/outline.glsl
    /// writes it: which of the outlines, from 1 on, and whether something is in front. There can be 127. Where lines meet, the one with the higher
    /// number is on top. `width` is in pixels of the picture, up to 16, and can have a fraction.
    void outline(Graph& g, const GraphImage& mask, std::span<const Outline> outlines, f32 width, const GraphImage& picture) const;
    /// Smooth edges. Setting: gfx.antialiasing
    [[nodiscard]] GraphImage antialias(Graph& g, const GraphImage& picture) const;
    /// To the size of the window, up to twice as large, and sharper than a camera would do it. Returns a picture that has this size already.
    [[nodiscard]] GraphImage upscale(Graph& g, const GraphImage& picture, vec2u size) const;
    /// For what is behind a menu. The radius is like the one of blur() in CSS, in pixels, and can grow slowly from 0 on, which is no blur.
    [[nodiscard]] GraphImage blur(Graph& g, const GraphImage& picture, f32 radius) const;

  private:
    /// Mips of an image that is not one of them. Each is half as large as the one before it, and smoother. No pixel gives more than `limit`, if
    /// there is one.
    [[nodiscard]] GraphImage shrink(Graph& g, Literal name, const GraphImage& from, u32 mips, f32 limit, f32 exposure) const;
    /// Mixes a mip with the next smaller one. `part` is how much it takes of that.
    void grow(Graph& g, Literal name, const GraphImage& mips, u32 mip, f32 part) const;
    /// The table for a grading, or nothing for a neutral one.
    [[nodiscard]] std::optional<GraphImage> tableOf(Graph& g, const Grading& grading) const;

    /// A pipeline that draws a finished picture
    template <typename PC>
    static GraphicsPipeline<PC> fullscreen(const char* name, const char* shader, Fmt format = PICTURE, Blend blend = Blend::NONE) {
        return Pipelines::i().add<PC>(GraphicsCI{.name = name, .vert = "mle/shaders/fullscreen.vert", .frag = shader, .colors = {format}, .blend = blend});
    }
    template <typename PC>
    static ComputePipeline<PC> compute(const char* name, const char* shader) {
        return Pipelines::i().add<PC>(ComputeCI{.name = name, .shader = shader});
    }

  private:
    GraphicsPipeline<> fog_ = fullscreen<NoPush>("Fog", "mle/shaders/fog.frag", DirectLight::LIT, Blend::PREMULTIPLIED);
    ComputePipeline<MipsDownPC> down_ = compute<MipsDownPC>("Mips.Down", "mle/shaders/mips_down.comp");
    ComputePipeline<MipsUpPC> up_ = compute<MipsUpPC>("Mips.Up", "mle/shaders/mips_up.comp");
    ComputePipeline<GradingPC> grading_ = compute<GradingPC>("Grading", "mle/shaders/grading.comp");
    GraphicsPipeline<DevelopPC> develop_ = fullscreen<DevelopPC>("Develop", "mle/shaders/develop.frag");
    ComputePipeline<OutlineNearPC> outline_near_ = compute<OutlineNearPC>("Outline.Near", "mle/shaders/outline_near.comp");
    GraphicsPipeline<OutlinePC> outline_ = fullscreen<OutlinePC>("Outline", "mle/shaders/outline.frag", PICTURE, Blend::PREMULTIPLIED);
    ComputePipeline<EdgesPC> edges_ = compute<EdgesPC>("Antialias.Edges", "mle/shaders/edges.comp");
    ComputePipeline<EdgeSharesPC> edge_shares_ = compute<EdgeSharesPC>("Antialias.Shares", "mle/shaders/edge_shares.comp");
    GraphicsPipeline<AntialiasPC> antialias_ = fullscreen<AntialiasPC>("Antialias", "mle/shaders/antialias.frag");
    GraphicsPipeline<UpscalePC> upscale_ = fullscreen<UpscalePC>("Upscale", "mle/shaders/upscale.frag");
    GraphicsPipeline<SharpenPC> sharpen_ = fullscreen<SharpenPC>("Sharpen", "mle/shaders/sharpen.frag");
    GraphicsPipeline<BlurPC> blur_ = fullscreen<BlurPC>("Blur", "mle/shaders/blur.frag");
};
}  // namespace mle

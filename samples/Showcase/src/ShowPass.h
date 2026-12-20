#pragma once

#include <vector>

#include "mle/finish/Finish.h"
#include "mle/gpu/Pipelines.h"
#include "mle/scene/Scene.h"
#include "shaders/mask.h"

namespace showcase {
using namespace mle;

/// What comes over the picture of a SceneView. A value in the packet, next to it.
struct Extras {
    struct Outlined {
        ModelHnd model{};  ///< Without a skeleton
        cook::Transform place{};
    };
    std::vector<Outlined> outlined{};
    Outline outline{};
    f32 width = 0.0F;  ///< Of the lines, in pixels. 0: there are none.
    f32 blur = 0.0F;   ///< Radius in pixels
};

/// Scene draws a SceneView all by itself. A game that wants more between light and picture calls the steps, and puts its own in between, like this one:
/// lines around things, and a blur behind menus.
class ShowPass final : public GamePass {
  public:
    void add(Graph& g, const FramePacket& packet, GraphImage target) override;

  private:
    [[nodiscard]] GraphImage mask(Graph& g, Scene::Out& out);

  private:
    Scene scene_;
    Finish finish_;
    std::vector<Extras::Outlined> outlined_;  // Of this picture
    GraphicsPipeline<MaskPC> mask_ = Pipelines::i().add<MaskPC>(
        GraphicsCI{.name = "Mask", .vert = "shaders/mask.vert", .frag = "shaders/mask.frag", .colors = {Fmt::R8}, .depth = GBuffer::DEPTH});
    GraphicsPipeline<PicturePC> picture_ = Pipelines::i().add<PicturePC>(GraphicsCI{.name = "Showcase.Picture",
                                                                                    .vert = "mle/shaders/fullscreen.vert",
                                                                                    .frag = "mle/shaders/picture.frag",
                                                                                    .colors = {Fmt::BGRA8_SRGB},
                                                                                    .blend = Blend::PREMULTIPLIED});
};
}  // namespace showcase

#pragma once

#include <span>
#include <vector>

#include "Moving.h"
#include "mle/assets/AssetHnd.h"
#include "mle/lighting/GBuffer.h"
#include "mle/shaders/marks.h"
#include "mle/utils/Color.h"

namespace mle {
/// Something flat on the ground: paint, which gets light and shadow like the ground itself, or a warning, whose color nothing changes. Both are only seen
/// where the ground is, so never on somebody who stands there.
struct GroundMark {
    enum class Shape : u8 { CIRCLE, RING, SECTOR, BOX, PICTURE };

    Shape shape = Shape::CIRCLE;
    Moving<vec2f> pos{};  ///< Its middle
    f32 angle = 0.0F;     ///< Like that of a character: with 0 it looks to -y.
    /// In meters. BOX and PICTURE: width and length. The others: x is the radius, and y the inner one, which a CIRCLE does not have.
    vec2f size{1.0F};
    f32 sector = 1.5F;  ///< Of a SECTOR, from side to side
    Color color = Color::WHITE;
    /// 0 to 1: how much of it is there, from the middle to the outside, or from the back to the front. The rest of a warning is only weak.
    Moving<f32> fill{1.0F};
    TextureHnd picture{};     ///< For PICTURE, times the color. A warning only takes its shape.
    bool is_warning = false;  ///< Above everything, also light, smoke and glass
    i32 order = 0;            ///< Higher ones are above the others.
    f32 z = 0.0F;             ///< About where the ground is. Ground that is up to 10 cm higher or lower is no problem.
};

/// Draws them for Scene. Render thread.
class Marks final {
  public:
    /// For this picture
    void collect(std::span<const GroundMark> marks, f32 alpha);
    /// Into the colors of the ground, before anything else is drawn into the G-buffer
    void paint(Graph& g, const ViewData& view, const GBuffer& gbuffer, const GraphImage& ground_depth) const;
    [[nodiscard]] u32 warnings() const { return warnings_; }
    /// Into a picture of Finish::develop(). There has to be a warning.
    void warn(Graph& g, const ViewData& view, const GraphImage& depth, const GraphImage& ground_depth, const GraphImage& picture) const;

  private:
    [[nodiscard]] static GraphicsPipeline<MarksPC> pipeline(const char* name, const char* frag, Fmt format, Blend blend, bool is_warning);

  private:
    std::vector<const GroundMark*> sorted_;  // Paint first
    MarkPtr data_ = 0;
    u32 paints_ = 0;
    u32 warnings_ = 0;
    GraphicsPipeline<MarksPC> paint_;
    GraphicsPipeline<MarksPC> warning_;

  public:
    Marks();
};
}  // namespace mle

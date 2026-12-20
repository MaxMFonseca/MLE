#pragma once

#include <memory>
#include <vector>

#include "Painter.h"
#include "Painting.h"
#include "mle/assets/JobList.h"
#include "mle/gpu/Pipelines.h"
#include "mle/render/GamePass.h"
#include "mle/shaders/ui.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// Draws a Frame with one draw call, on the render thread. What is still loading leaves its place empty.
class UiPass final : public GamePass {
  public:
    /// format: of the target. The card has to convert to sRGB when it writes there.
    explicit UiPass(Fmt format = Fmt::BGRA8_SRGB);

    void add(Graph& g, const FramePacket& packet, GraphImage target) override;
    /// Without a camera nothing that is in the world is drawn.
    void draw(Graph& g, const Frame& frame, GraphImage target, const Moving<Camera>* camera = nullptr, f32 alpha = 1.0F);

  private:
    GraphicsPipeline<UiPC> pipeline_;
};

/// The part of the UI that needs a graphics card: it puts what is on the stage into packets, and has jobs make the letters. Main thread.
class Drawing final {
  public:
    MLE_NO_COPY_MOVE(Drawing)

    explicit Drawing(const Painting::CI& ci);
    ~Drawing() { jobs_.wait(); }

    [[nodiscard]] Painting& painting() { return painting_; }
    /// Something on the stage looks different, or the window has another size. pixels: in one unit
    void paint(const Stage& stage, vec2f size, f32 pixels);
    /// And what has been painted over the world for this packet
    void draw(FramePacket& packet, Painter& painter);

  private:
    void makeLetters();

  private:
    Painting::CI ci_;
    Painting painting_;
    std::shared_ptr<Image> letters_;  // The jobs have it too.
    UiPass pass_;
    assets::JobList jobs_;
};
}  // namespace mle::ui

#pragma once

#include "mle/client/Layer.h"
#include "mle/ui/UI.h"
#include "mle/utils/Stopwatch.h"
#include "mle/window/UserInputManager.h"

namespace mle::client {
/// F3 shows what the profiler has measured.
class PerfLayer : public mle::client::Layer {
  public:
    MLE_NO_COPY_MOVE(PerfLayer)

    PerfLayer() = default;
    ~PerfLayer() override = default;

    void init() override;
    void shutdown() override;

    void update(const UpdateTiming& timing) override;
    ImageRef render(const RenderTiming& timing) override;
    void renderTo(ImageRef target, const RenderTiming& timing) override;

  private:
    void toggle();
    void setText(std::string_view side, const std::string& text);

  private:
    UI ui_;

    std::atomic<bool> enabled_ = false;
    Stopwatch refresh_sw_;

    KeyListenerHnd toggle_key_listener_;
};
}  // namespace mle::client

#pragma once

#include "Place.h"
#include "mle/client/Layer.h"
#include "mle/ui/UI.h"

namespace showcase {
/// The picture of the scene that comes, and how much of it is there
class LoadingScreen final : public Layer {
  public:
    explicit LoadingScreen(SceneId next) :
        next_(next) {}

    Result start() override;
    void update(const FrameTime& time) override;
    [[nodiscard]] bool moving() const override { return true; }

  private:
    void tell() const;

  private:
    SceneId next_;
    ui::ScreenHnd screen_;
};
}  // namespace showcase

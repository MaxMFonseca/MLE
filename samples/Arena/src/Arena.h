#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Fight.h"
#include "mle/client/Layer.h"
#include "mle/game/TopDownCamera.h"
#include "mle/input/Input.h"
#include "mle/scene/Scene.h"
#include "mle/ui/UI.h"

namespace arena {
/// The only screen of the game: it brings keys, fight, picture and HUD together.
class Arena final : public Layer {
  public:
    Arena();

    Result load(Loading& loading) override;
    Result start() override;
    void simulate(const Step& step) override;
    void draw(FramePacket& packet) override;
    [[nodiscard]] bool moving() const override { return true; }
    void reload(const std::vector<std::string>& files) override;

  private:
    /// When there is a mistake in the files, everything stays as it was.
    Result readFiles();
    void begin();
    [[nodiscard]] Order order() const;
    void show(const Fighter& who, SceneView& view) const;
    void tellHud() const;

  private:
    Rules rules_;
    Room room_;
    Result files_;  // Whether there are rules and a room
    ModelHnd flame_ = Assets::i().model("world/flame.gltf");
    std::unique_ptr<Fight> fight_;
    u64 seed_;
    f64 seconds_ = 0.0;

    TopDownCamera view_;
    Moving<Camera> camera_;
    Scene scene_;
    input::ContextHnd keys_;
    ui::ScreenHnd hud_;
};
}  // namespace arena

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Host.h"
#include "Look.h"
#include "Visit.h"
#include "mle/client/Layer.h"
#include "mle/effects/Effects.h"
#include "mle/game/TopDownCamera.h"
#include "mle/input/Input.h"
#include "mle/scene/Scene.h"
#include "mle/ui/UI.h"

namespace arena {
/// The only screen of the game: it brings keys, fight, picture and HUD together. The fight always has a server. It is in here, unless somebody
/// joins that of a friend: Arena --host, and Arena --join 192.168.0.7.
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
    /// Of this program, or to the server of somebody else
    void begin();
    /// The way of one step to the server and back
    void turn(const Order& order);
    [[nodiscard]] Order order() const;
    void tellHud() const;

  private:
    std::optional<Content> content_;
    NetContent net_content_;
    std::optional<NetAddress> server_;  // Of somebody else
    std::unique_ptr<Host> host_;
    std::unique_ptr<Visit> visit_;
    Effects effects_;
    Look look_;
    u64 seed_;
    u64 seen_ = 0;  // The character that the camera follows
    f64 seconds_ = 0.0;

    TopDownCamera view_;
    Moving<Camera> camera_;
    Scene scene_;
    input::ContextHnd keys_;
    ui::ScreenHnd hud_;
};
}  // namespace arena

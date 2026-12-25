#pragma once

#include <functional>
#include <memory>
#include <optional>

#include "mle/audio/AudioEngine.h"
#include "mle/client/Client.h"
#include "mle/core/Core.h"
#include "mle/gpu/Gpu.h"
#include "mle/window/UserInputManager.h"
#include "mle/window/Window.h"

namespace mle {
/// Everything a game needs, started from top to bottom and stopped in reverse.
class Engine final {
  public:
    MLE_NO_COPY_MOVE(Engine)

    explicit Engine(const Core::CI& ci);
    ~Engine() = default;

    /// False when this computer cannot draw the game. Then nothing after Gpu has started, and Gpu::error() tells the player why.
    [[nodiscard]] bool running() const { return rest_.has_value(); }

  private:
    struct Rest {
        ServiceScope<UserInputManager> input;
        ServiceScope<AudioEngine> audio;
        ServiceScope<Client> client;
    };

    Core core_;
    ServiceScope<Window> window_;
    ServiceScope<Gpu> gpu_;
    std::optional<Rest> rest_;
};

/// Runs a game until it is closed, or tells the player why it cannot run. This is all a main() needs:
///
/// int main(int argc, char** argv) {
///     return mle::run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<MyLayer>(); });
/// }
int run(const Core::CI& ci, const std::function<std::unique_ptr<client::Layer>()>& first_layer);
}  // namespace mle

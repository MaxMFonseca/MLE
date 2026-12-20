#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"
#include "mle/client/Client.h"
#include "mle/core/Core.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Pipelines.h"
#include "mle/input/Input.h"
#include "mle/render/Renderer.h"
#include "mle/window/Window.h"

namespace mle {
enum class EngineMode : u8 {
    GAME,
    TEST,  ///< Without a window and a sound card, and drawn by the processor when there is a driver for it. Nobody calls Client::turn() and
           ///< Renderer::draw() by itself.
};

/// Everything a game needs, started from top to bottom and stopped in reverse.
class Engine final {
  public:
    MLE_NO_COPY_MOVE(Engine)

    explicit Engine(const Core::CI& ci, EngineMode mode = EngineMode::GAME);
    ~Engine() = default;

    /// False when this computer cannot show the game. Then nothing after the part that has failed has started, and error() tells the player why.
    [[nodiscard]] bool running() const { return rest_.has_value(); }
    [[nodiscard]] const std::string& error() const { return gpu_ ? Gpu::error() : Window::error(); }

  private:
    struct Rest {
        explicit Rest(EngineMode mode);

        ServiceScope<Pipelines> pipelines;
        ServiceScope<Assets> assets;
        ServiceScope<Input> input;
        ServiceScope<Audio> audio;
        ServiceScope<Renderer> renderer;
        ServiceScope<Client> client;
    };

    Core core_;
    std::optional<ServiceScope<Window>> window_;
    std::optional<ServiceScope<Gpu>> gpu_;
    std::optional<Rest> rest_;
};

/// Runs a game until it is closed, or tells the player why it cannot run. This is all a main() needs:
///
/// int main(int argc, char** argv) {
///     return mle::run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<MyLayer>(); });
/// }
int run(const Core::CI& ci, const std::function<std::unique_ptr<Layer>()>& first_layer);
}  // namespace mle

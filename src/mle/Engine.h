#pragma once

#include <functional>
#include <memory>

#include "mle/audio/AudioEngine.h"
#include "mle/client/Client.h"
#include "mle/core/Core.h"
#include "mle/renderer/Renderer.h"
#include "mle/window/UserInputManager.h"
#include "mle/window/Window.h"

namespace mle {
/// Everything a game needs, started from top to bottom and stopped in reverse.
class Engine final {
  public:
    MLE_NO_COPY_MOVE(Engine)

    explicit Engine(const Core::CI& ci) :
        core_(ci) {}
    ~Engine() = default;

  private:
    Core core_;
    ServiceScope<Window> window_;
    ServiceScope<UserInputManager> input_;
    ServiceScope<AudioEngine> audio_;
    ServiceScope<Client> client_;
    ServiceScope<Renderer> renderer_;
};

/// Runs a game until it is closed. This is all a main() needs:
///
/// int main(int argc, char** argv) {
///     return mle::run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<MyLayer>(); });
/// }
int run(const Core::CI& ci, const std::function<std::unique_ptr<client::Layer>()>& first_layer);
}  // namespace mle

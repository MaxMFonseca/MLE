#include "Engine.h"

#include <cstdlib>

namespace mle {
Engine::Engine(const Core::CI& ci) :
    core_(ci),
    window_(Window::CI{.title = ci.name}) {
    if (!Window::running()) {
        return;
    }
    gpu_.emplace(Gpu::CI{.app = ci.name});
    if (Gpu::running()) {
        rest_.emplace();
    }
}

int run(const Core::CI& ci, const std::function<std::unique_ptr<client::Layer>()>& first_layer) {
    const Engine engine{ci};
    if (!engine.running()) {
        Window::showError(ci.name, Engine::error());
        return EXIT_FAILURE;
    }
    Client::i().pushGameLayer(first_layer());
    Client::i().run();
    return EXIT_SUCCESS;
}
}  // namespace mle

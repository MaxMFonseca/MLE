#include "Engine.h"

#include <SDL3/SDL_messagebox.h>

#include <cstdlib>

namespace mle {
Engine::Engine(const Core::CI& ci) :
    core_(ci),
    gpu_(Gpu::CI{.app = ci.name}) {
    if (Gpu::running()) {
        rest_.emplace();
    }
}

int run(const Core::CI& ci, const std::function<std::unique_ptr<client::Layer>()>& first_layer) {
    const Engine engine{ci};
    if (!engine.running()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, ci.name.c_str(), Gpu::error().c_str(), Window::i().getSDLWindow());
        return EXIT_FAILURE;
    }
    Client::i().pushGameLayer(first_layer());
    Client::i().run();
    return EXIT_SUCCESS;
}
}  // namespace mle

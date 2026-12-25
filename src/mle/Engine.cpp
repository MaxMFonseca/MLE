#include "Engine.h"

#include <cstdlib>
#include <string>

#include "mle/core/Paths.h"
#include "mle/gpu/Vulkan.h"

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
    const auto fail = [&](const std::string& why) {
        Window::showError(ci.name, why);
        return EXIT_FAILURE;
    };
    if (!engine.running()) {
        return fail(Engine::error());
    }
    Client::i().pushGameLayer(first_layer());
    Client::i().run();
    if (Gpu::i().lost()) {
        return fail(fmt::format("The graphics card has stopped working, and the game cannot go on.\n{}\nDetails are in {}", DRIVER_ADVICE, Paths::i().logs()));
    }
    return EXIT_SUCCESS;
}
}  // namespace mle

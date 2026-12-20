#include "Engine.h"

#include <cstdlib>
#include <string>

#include "mle/core/Paths.h"
#include "mle/gpu/Vulkan.h"

namespace mle {
namespace {
// Pictures of tests have to be the same on every computer. Where there is no such driver, the card of the computer draws them.
constexpr const char* TEST_DRIVER = "llvmpipe";
}  // namespace

Engine::Engine(const Core::CI& ci, EngineMode mode) :
    core_(ci) {
    if (mode == EngineMode::GAME) {
        window_.emplace(Window::CI{.title = ci.name});
        if (!Window::running()) {
            return;
        }
    }
    const bool test = mode == EngineMode::TEST;
    gpu_.emplace(Gpu::CI{.app = ci.name, .headless = test, .device = test ? TEST_DRIVER : ""});
    if (Gpu::running()) {
        rest_.emplace(mode);
    }
}

Engine::Rest::Rest(EngineMode mode) :
    audio(Audio::CI{.device = mode == EngineMode::GAME}),
    renderer(Renderer::CI{.thread = mode == EngineMode::GAME}) {
}

int run(const Core::CI& ci, const std::function<std::unique_ptr<Layer>()>& first_layer) {
    const Engine engine{ci};
    const auto fail = [&](const std::string& why) {
        Window::showError(ci.name, why);
        return EXIT_FAILURE;
    };
    if (!engine.running()) {
        return fail(engine.error());
    }
    Client::i().open(first_layer());
    Client::i().run();
    if (Gpu::i().lost()) {
        return fail(fmt::format("The graphics card has stopped working, and the game cannot go on.\n{}\nDetails are in {}", DRIVER_ADVICE, Paths::i().logs()));
    }
    if (const auto& error = Client::i().error(); !error.empty()) {
        return fail(error);
    }
    return EXIT_SUCCESS;
}
}  // namespace mle

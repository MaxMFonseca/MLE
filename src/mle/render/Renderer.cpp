#include "Renderer.h"

#include <SDL3/SDL_events.h>

#include <chrono>

#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"
#include "mle/core/Threads.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Swapchain.h"
#include "mle/graph/Graph.h"
#include "mle/window/Window.h"

namespace mle {
void Renderer::init() {
    makeSurface();
    thread_ = std::thread{[this] {
        run();
        ended_.release();
    }};
}

void Renderer::shutdown() {
    stop_.release();
    while (!ended_.try_acquire_for(1ms)) {
        SDL_PumpEvents();  // On Windows, a driver that is done with a window may wait until the thread of the window answers.
    }
    thread_.join();
    Gpu::i().instance().destroySurfaceKHR(surface_.exchange(nullptr));  // One that nobody has taken
}

void Renderer::makeSurface() {
    surface_ = Window::i().createSurface(Gpu::i().instance()).value_or(nullptr);
}

void Renderer::run() {
    constexpr vec4f DARK{0.01F, 0.012F, 0.02F, 1.0F};
    threads::setCurrent(ThreadRole::RENDER, "render");
    auto& gpu = Gpu::i();
    auto* const first_surface = surface_.exchange(nullptr);
    Swapchain window{first_surface};
    if (first_surface == nullptr) {
        window.waitForSurface();
    }
    GraphCache cache;
    JobHnd surface_job;
    auto pause = 0ms;
    while (!stop_.try_acquire_for(pause)) {
        if (gpu.lost()) {
            MLE_E("{}", cache.lastWork());
            while (!stop_.try_acquire_for(100ms)) {  // The client ends the game, but first it may wait for one of these.
                Jobs::i().runLane(JobLane::RENDER);
            }
            return;
        }
        MLE_PERF_SCOPE("Frame");
        const vec2u size = Window::i().state().visibleSize();
        if (isError(window.beginFrame(size))) {
            continue;  // The card needs more time, or it is lost.
        }
        {
            Graph g{gpu.frame(), cache};
            const auto screen = g.image("Screen", {.format = Fmt::BGRA8_SRGB, .extent = size});
            g.graphics("Background").color(screen, Clear{DARK});
            g.show(screen);
            g.execute();
        }
        pause = gpu.frame().picture().image != nullptr ? 0ms : 100ms;  // Uploads arrive only while frames go on.
        if (!window.endFrame()) {
            continue;  // It is lost.
        }

        if (!window.needsSurface()) {
            continue;
        }
        const bool nobody_makes_one = surface_job.done();  // Before the look at surface_, or there could be two of them.
        if (auto* surface = surface_.exchange(nullptr); surface != nullptr) {
            window.setSurface(surface);
        } else if (nobody_makes_one) {  // The last try may have failed.
            surface_job = Jobs::i().run({.name = "Window.Surface", .lane = JobLane::MAIN}, [this] { makeSurface(); });
        }
    }
}
}  // namespace mle

#include "Renderer.h"

#include <SDL3/SDL_events.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <ranges>
#include <tuple>
#include <utility>

#include "mle/assets/Assets.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"
#include "mle/core/Threads.h"
#include "mle/gpu/Gpu.h"
#include "mle/graph/Graph.h"
#include "mle/window/Delay.h"
#include "mle/window/Window.h"

namespace mle {
const FramePacket& detail::openPacket() {
    return Renderer::i().packet();
}

void Renderer::init(const CI& ci) {
    packets_.write().number = 1;
    latency_track_ = PerfTrack::create(ThreadRole::OTHER, "input");
    if (Window::running()) {
        makeSurface();
    }
    if (ci.thread) {
        thread_ = std::thread{[this] { run(); }};
    }
}

void Renderer::resize(vec2u size) {
    MLE_CHECK(!thread_.joinable(), "the render thread uses the size");
    const bool visible = size.x > 0 && size.y > 0;
    no_window_ = {.size = visible ? size : vec2u{1}, .focused = true, .visible = visible};
}

FramePacket& Renderer::packet() {
    MLE_ASSERT_THREAD(MAIN);
    return packets_.write();
}

void Renderer::publish() {
    FramePacket& packet = this->packet();
    packet.step_length = step_length_.next(packet.time, thread_.joinable() ? Clock::now() : packet.time.at);  // A test has a time of its own.
    const u64 number = packet.number;
    const GameTime time = packet.time;
    packets_.publish();
    {
        const std::scoped_lock lock(mutex_);
    }
    wake_cv_.notify_one();

    FramePacket& next = packets_.write();
    next.begin(number + 1);
    next.time = time;
}

void Renderer::stop() {
    if (thread_.joinable()) {
        stop_ = true;
        {
            const std::scoped_lock lock(mutex_);
        }
        wake_cv_.notify_one();
        while (!ended_.try_acquire_for(1ms)) {
            if (Window::running()) {
                SDL_PumpEvents();  // On Windows, a driver that is done with a window may wait until the thread of the window answers.
            }
        }
        thread_.join();
    }
    swapchain_.reset();
    cache_.reset();
    if (auto* surface = surface_.exchange(nullptr); surface != nullptr) {  // Nobody has taken it.
        Gpu::i().instance().destroySurfaceKHR(surface);
    }
}

void Renderer::makeSurface() {
    surface_ = Window::i().createSurface(Gpu::i().instance()).value_or(nullptr);
}

void Renderer::renewSurface() {
    if (!swapchain_->needsSurface()) {
        return;
    }
    const bool nobody_makes_one = surface_job_.done();  // Before the look at surface_, or there could be two of them.
    if (auto* surface = surface_.exchange(nullptr); surface != nullptr) {
        swapchain_->setSurface(surface);
    } else if (nobody_makes_one) {
        surface_job_ = Jobs::i().run({.name = "Window.Surface", .lane = JobLane::MAIN}, [this] { makeSurface(); });
    }
}

void Renderer::run() {
    threads::setCurrent(ThreadRole::RENDER, "render");
    while (wait(draw())) {
    }
    swapchain_.reset();
    cache_.reset();
    ended_.release();
}

bool Renderer::wait(const NextPicture& next) {
    const auto until = [this](Clock::time_point time, auto wake) {
        std::unique_lock lock(mutex_);
        if (!wake_cv_.wait_until(lock, time - DELAY_PRECISION, wake)) {
            lock.unlock();
            delayUntil(time);
        }
    };
    until(next.earliest, [this] { return stop_.load(); });
    until(next.latest, [this] { return stop_ || packets_.hasNew(); });
    return !stop_;
}

Renderer::NextPicture Renderer::draw(std::optional<Clock::time_point> test_time) {
    MLE_ASSERT_THREAD(RENDER);
    MLE_PERF_SCOPE("Picture");
    if (!swapchain_) {
        auto* surface = surface_.exchange(nullptr);
        swapchain_ = std::make_unique<Swapchain>(surface);
        if (surface == nullptr && Window::running()) {
            swapchain_->waitForSurface();
        }
        cache_ = std::make_unique<GraphCache>();
    }
    const auto now = [&] { return test_time.value_or(Clock::now()); };
    const auto start = now();
    if (low_latency_.get()) {
        MLE_PERF_SCOPE("Low latency");
        std::ignore = Gpu::i().wait(last_frame_);
    }
    const bool has_frame = !lost_ && !isError(swapchain_->beginFrame(window().visibleSize()));
    if (has_frame) {
        Assets::i().beginDrawing();
    } else {
        Jobs::i().runLane(JobLane::RENDER);  // Somebody may wait for them, and there is no frame that does it.
        if (Gpu::i().lost() && !std::exchange(lost_, true)) {
            MLE_E("{}", cache_->lastWork());
        }
    }

    // After all the waiting, so nobody has a newer one. Without a frame too, because the main thread frees what older packets need.
    FramePacket& packet = packets_.read();
    current_.store(packet.number, std::memory_order_release);
    packet.alpha = clock_.alpha(packet.time, packet.step_length, now());
    std::optional<Clock::time_point> input;
    inputs_.receive(packet, [&](Clock::time_point time, u64 /*step*/) { input = std::min(time, input.value_or(time)); });

    const bool has_picture = has_frame && Gpu::i().frame().picture().image != nullptr;
    if (has_picture) {
        drawPicture(packet);
    } else {
        for (const auto& pass : packet.passes) {
            pass.pass->skip(packet);
        }
    }
    if (has_frame) {
        const auto submitted = now();  // Showing the picture can wait for the screen.
        last_frame_ = swapchain_->endFrame().value_or(GpuPoint{});
        renewSurface();
        if (input) {
            latency_track_->begin(MLE_PERF_ID("Input to graphics card"), *input);
            latency_track_->end(submitted);
        }
    }
    return nextPicture(start, packet,
                       {.uploading = Gpu::i().uploading(),
                        .no_picture = !has_picture && Window::running(),
                        .vsync = swapchain_->waitsForScreen(),
                        .low_latency = low_latency_.get(),
                        .max_fps = max_fps_.get(),
                        .max_fps_background = max_fps_background_.get()});
}

void Renderer::drawPicture(const FramePacket& packet) {
    constexpr vec4f DARK{0.01F, 0.012F, 0.02F, 1.0F};
    auto& frame = Gpu::i().frame();
    Graph g{frame, *cache_};
    const auto screen = g.image("Screen", {.format = Fmt::BGRA8_SRGB, .extent = frame.picture().image->extent()});
    g.graphics("Background").color(screen, Clear{DARK});
    for (const auto place : {PassPlace::BEFORE_UI, PassPlace::AFTER_UI}) {
        for (const auto& pass : packet.passes | std::views::filter([place](const auto& p) { return p.place == place; })) {
            pass.pass->add(g, packet, screen);
        }
    }
    g.show(screen);
    g.execute();
}

Renderer::NextPicture Renderer::nextPicture(Clock::time_point start, const FramePacket& packet, const Pace& pace) {
    constexpr f32 LOWEST_LIMIT = 10.0F;  // With less nobody could change it back.
    constexpr f32 PACKETS = 61.0F;       // Per second. No screen is exact, and one more picture than packets would be drawn twice.
    constexpr f32 WITHOUT_PICTURE = 50.0F;
    const auto after = [start](f32 fps) { return start + std::chrono::nanoseconds{as<i64>(1e9F / fps)}; };

    // Without a packet too. Somebody may wait for an upload, for memory that is free again or for a job in the lane RENDER.
    const auto idle = after(pace.uploading ? 50.0F : 10.0F);
    const auto& window = packet.window;
    if (!window.visible && packet.number > 0) {
        return {.earliest = idle, .latest = idle};
    }

    f32 limit = max<f32>();
    const auto keep = [&](u32 fps) { limit = fps > 0 ? std::min(limit, std::max(as<f32>(fps), LOWEST_LIMIT)) : limit; };
    keep(pace.max_fps);
    if (!window.focused && packet.number > 0) {
        keep(pace.max_fps_background);
    }
    if (pace.no_picture) {
        limit = std::min(limit, WITHOUT_PICTURE);
    }
    const f32 rate = window.refresh_rate;
    if (pace.vsync && pace.low_latency && rate > 0.0F) {
        // As many as the screen shows would fill the queue of the driver sooner or later, and then each picture is seen two or three later.
        limit = std::min(limit, rate - (rate * rate / 3600.0F));
    } else if (pace.vsync && rate > 0.0F && limit > rate * 0.98F) {
        // The screen sets the pace, and a second clock beside it would miss pictures. This one is for drivers that do not wait.
        limit = rate * 2.0F;
    }
    const auto earliest = after(limit);
    if (packet.moving && packet.time.rate > 0.0 && rate > PACKETS) {
        const auto picture = pace.vsync ? earliest : std::max(earliest, after(rate));
        return {.earliest = picture, .latest = packet.alpha < 1.0F ? picture : std::max(picture, idle)};
    }
    return {.earliest = earliest, .latest = std::max(earliest, idle)};
}
}  // namespace mle

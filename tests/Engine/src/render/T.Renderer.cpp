#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "../gpu/Driver.h"
#include "TestUtils.h"
#include "mle/client/Client.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/render/Renderer.h"
#include "mle/utils/Stopwatch.h"
#include "mle/window/Window.h"

namespace {
/// The renderer of the engine with another driver below it
class RendererTest : public ::testing::Test {
  protected:
    void SetUp() override {
        Renderer::i().shutdown();
        driver_ = std::make_unique<Driver>();
    }
    void TearDown() override {
        Renderer::i().shutdown();
        driver_.reset();
        Renderer::i().init();
    }

    /// Plays the main loop until ok() is true. CTest stops it when that never happens.
    template <typename F>
    static void runUntil(const F& ok) {
        while (!ok()) {
            Window::i().poll();
            Jobs::i().runLane(JobLane::MAIN);
        }
    }
    /// And the same for so many frames
    static void runFrames(u64 count) {
        const u64 end = Gpu::i().frame_number_ + count;
        runUntil([&] { return Gpu::i().frame_number_ >= end; });
    }

    std::unique_ptr<Driver> driver_;
};
}  // namespace

TEST_F(RendererTest, FramesGoOnWithoutPicturesWhileTheWindowIsHidden) {
    Renderer::i().init();
    runUntil([&] { return driver_->shown > 2; });
    SDL_HideWindow(Window::i().getSDLWindow());
    runUntil([] { return Window::i().state().visibleSize() == vec2u{}; });
    runFrames(2);  // The last one with a picture may still be on its way.
    const u32 shown = driver_->shown;
    const Stopwatch time;
    runFrames(3);
    EXPECT_GT(time.elapsedSecFloat(), 0.15F) << "Empty frames must not use all of a processor core.";
    EXPECT_EQ(driver_->shown, shown);
    SDL_ShowWindow(Window::i().getSDLWindow());
    runUntil([&] { return driver_->shown > shown + 2; });
    EXPECT_EQ(Window::i().state().visibleSize(), Window::i().state().size);
}

TEST_F(RendererTest, TheMainThreadMakesANewSurfaceEachTimeItIsLost) {
    driver_->on_acquire = [calls = 0]() mutable {
        ++calls;
        return calls == 3 || calls == 4 || calls == 7 ? vk::Result::eErrorSurfaceLostKHR : vk::Result::eSuccess;
    };
    Renderer::i().init();
    runUntil([&] { return driver_->shown > 8; });
    EXPECT_GE(driver_->modes.size(), 4U);
}

// The system can also refuse a surface, for a moment. SDL does so for a window that it does not know.
TEST_F(RendererTest, TriesAgainWhenThereIsNoSurface) {
    auto& window = Window::i().window_;
    // At the start
    auto* real = std::exchange(window, nullptr);
    ASSERT_FALSE(Window::i().createSurface(Gpu::i().instance()).has_value());
    Renderer::i().init();
    window = real;
    runUntil([&] { return driver_->shown > 2; });

    // And when a new one is needed
    Renderer::i().shutdown();
    std::atomic<bool> lost = false;
    driver_->on_acquire = [&lost, once = true]() mutable {
        if (!std::exchange(once, false)) {
            return vk::Result::eSuccess;
        }
        lost = true;
        return vk::Result::eErrorSurfaceLostKHR;
    };
    Renderer::i().init();
    while (!lost) {
        std::this_thread::yield();
    }
    window = nullptr;
    const u64 end = Gpu::i().frame_number_ + 5;
    while (Gpu::i().frame_number_ < end) {
        Jobs::i().runLane(JobLane::MAIN);
    }
    window = real;
    const u32 shown = driver_->shown;
    runUntil([&] { return driver_->shown > shown + 2; });
}

TEST_F(RendererTest, TheGameEndsWhenTheCardIsLost) {
    driver_->on_present = [this] { return driver_->shown == 3 ? vk::Result::eErrorDeviceLost : vk::Result::eSuccess; };
    Renderer::i().init();
    Client::i().pushGameLayer(std::make_unique<client::Layer>());  // It never stops by itself.
    Client::i().run();
    EXPECT_TRUE(Gpu::i().lost());
    Jobs::i().wait(Jobs::i().run({.name = "Test", .lane = JobLane::RENDER}, [] {}));  // Or a game that waits like this would never end.
    Renderer::i().shutdown();
    driver_->on_present = {};
    Gpu::i().lost_ = false;  // It was not true.
    Renderer::i().init();
    const auto lines = Logger::i().recentLines(20);
    EXPECT_TRUE(std::ranges::any_of(lines, [](const std::string& line) { return line.contains("the card has finished"); }));
}

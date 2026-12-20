#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "../WindowTest.h"
#include "Driver.h"
#include "mle/core/Console.h"
#include "mle/core/Threads.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Swapchain.h"
#include "mle/graph/Graph.h"
#include "mle/utils/RNG.h"
#include "mle/window/Window.h"

namespace {
constexpr u32 GREEN = 0xFF00FF00;  // The same in RGBA8 and BGRA8

/// A window and its pictures
class Screen final {
  public:
    MLE_NO_COPY_MOVE(Screen)
    Screen() :
        window_(SDL_CreateWindow("Test", 200, 100, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE)),
        swapchain_(std::make_unique<Swapchain>(surface())),
        cache_(std::make_unique<GraphCache>()) {}
    ~Screen() {
        close();
        SDL_DestroyWindow(window_);
    }
    /// The part of the render thread
    void close() {
        swapchain_.reset();
        cache_.reset();
    }

    /// Some desktops do not care for the wish of a program, or need a moment.
    void resize(vec2i wish) {
        SDL_SetWindowSize(window_, wish.x, wish.y);
        SDL_SyncWindow(window_);
    }
    [[nodiscard]] vec2u size() const {
        vec2i ret{};
        EXPECT_TRUE(SDL_GetWindowSizeInPixels(window_, &ret.x, &ret.y)) << SDL_GetError();
        return vec2u{ret};
    }

    /// A frame with one green picture for a window of this size. Returns the size of the picture, or 0 without one.
    vec2u frame(vec2u size) {
        auto& gpu = Gpu::i();
        check(swapchain_->beginFrame(size));
        const auto* picture = gpu.frame().picture().image;
        const vec2u ret = picture != nullptr ? picture->extent() : vec2u{};
        Graph g{gpu.frame(), *cache_};
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = size});
        g.graphics("Draw").color(image, Clear{{0, 1, 0, 1}});
        g.show(image);
        g.execute();
        if (picture != nullptr) {
            copyLastPixel(*picture);
        }
        const auto point = unwrap(swapchain_->endFrame());
        if (picture != nullptr) {
            check(gpu.wait(point, 1h));
            u32 pixel = 0;
            std::memcpy(&pixel, log_->data(), sizeof(pixel));
            EXPECT_EQ(pixel, GREEN);
        }
        if (swapchain_->needsSurface()) {
            swapchain_->setSurface(surface());
        }
        return ret;
    }
    /// Frames until a picture fits the window. CTest stops it when that never happens.
    void fit() {
        while (frame(size()) != size()) {
            SDL_PumpEvents();
        }
    }

    [[nodiscard]] Swapchain& swapchain() { return *swapchain_; }
    [[nodiscard]] SDL_Window* window() { return window_; }

  private:
    [[nodiscard]] vk::SurfaceKHR surface() const {
        VkSurfaceKHR ret = nullptr;
        EXPECT_TRUE(SDL_Vulkan_CreateSurface(window_, Gpu::i().instance(), nullptr, &ret)) << SDL_GetError();
        return ret;
    }
    void copyLastPixel(const Image& picture) {
        if (!log_) {
            log_ = unwrap(Gpu::i().create(BufferCI{.name = "Log", .size = sizeof(u32), .readback = true}));
        }
        const auto cmd = Gpu::i().frame().cmd();
        vk::ImageMemoryBarrier2 barrier{
            .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite,
            .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
            .oldLayout = vk::ImageLayout::ePresentSrcKHR,
            .newLayout = vk::ImageLayout::eTransferSrcOptimal,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image = picture.vk(),
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        };
        const vk::BufferImageCopy2 region{
            .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
            .imageOffset = {as<i32>(picture.extent().x) - 1, as<i32>(picture.extent().y) - 1, 0},
            .imageExtent = {1, 1, 1},
        };
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
        cmd.copyImageToBuffer2({
            .srcImage = picture.vk(),
            .srcImageLayout = vk::ImageLayout::eTransferSrcOptimal,
            .dstBuffer = log_->vk(),
            .regionCount = 1,
            .pRegions = &region,
        });
        std::swap(barrier.oldLayout, barrier.newLayout);
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    }

    SDL_Window* window_;
    std::unique_ptr<Swapchain> swapchain_;
    std::unique_ptr<GraphCache> cache_;
    BufferHnd log_;
};

/// Once with and once without VK_EXT_swapchain_maintenance1, because many drivers do not have it. There is no renderer, and the thread
/// of the tests plays the render thread.
class SwapchainTest : public ::testing::TestWithParam<bool> {
  protected:
    static void SetUpTestSuite() {
        core_.emplace(coreCI());
        video_.emplace(Window::CI{.title = "Test"});
        gpu_.emplace(Gpu::CI{});
        ASSERT_TRUE(Gpu::running()) << Gpu::error();
    }
    static void TearDownTestSuite() {
        gpu_.reset();
        video_.reset();
        failForMessages();
        core_.reset();
    }
    void SetUp() override {
        threads::setCurrent(ThreadRole::RENDER, "main");
        auto& has = Gpu::i().extras_.swapchain_maintenance;
        had_ = std::exchange(has, has && GetParam());
        driver_ = std::make_unique<Driver>();
    }
    void TearDown() override {
        driver_.reset();
        Gpu::i().extras_.swapchain_maintenance = had_;
        threads::setCurrent(ThreadRole::MAIN, "main");
        failForMessages();
    }

    std::unique_ptr<Driver> driver_;

  private:
    bool had_ = false;
    static inline std::optional<Core> core_;
    static inline std::optional<ServiceScope<Window>> video_;
    static inline std::optional<ServiceScope<Gpu>> gpu_;
};
INSTANTIATE_TEST_SUITE_P(Maintenance, SwapchainTest, ::testing::Bool(), [](const auto& info) { return info.param ? "With" : "Without"; });
}  // namespace

TEST_P(SwapchainTest, PicturesFitAfterEveryChangeOfTheSize) {
    constexpr usize SOME = 10;  // A real screen needs a while to let go of a picture.
    Screen screen;
    auto& swapchain = screen.swapchain();
    for (int i = 0; i < 50; ++i) {
        screen.resize({100 + (i * 37 % 300), 80 + (i * 53 % 200)});
        screen.fit();
        EXPECT_LE(swapchain.old_.size(), SOME) << "Old pictures pile up.";
    }
    const usize builds = driver_->modes.size();
    for (usize i = 0; i < 4 * SOME; ++i) {
        screen.frame(screen.size());
    }
    EXPECT_EQ(driver_->modes.size(), builds);
    EXPECT_LE(swapchain.chain_.shown.size(), SOME) << "Fences are used again.";

    // The events of the main thread can be late. Most systems know the size better, and then nobody makes new pictures.
    if (Gpu::i().card().vk.getSurfaceCapabilitiesKHR(swapchain.surface_).value.currentExtent.width != max<u32>()) {
        EXPECT_EQ(screen.frame({7, 5}), screen.size());
        EXPECT_EQ(screen.frame({7, 5}), screen.size());
        EXPECT_EQ(driver_->modes.size(), builds);
    }
}

TEST_P(SwapchainTest, FramesGoOnWhenNobodyCanSeeTheWindow) {
    Screen screen;
    screen.fit();
    const u32 shown = driver_->shown;
    const auto buffer = unwrap(Gpu::i().upload(BufferCI{.name = "Upload"}, Bytes(1000)));
    while (!buffer->ready()) {
        EXPECT_EQ(screen.frame({0, 0}), vec2u{});
    }
    EXPECT_EQ(driver_->shown, shown);
    screen.fit();
}

TEST_P(SwapchainTest, TheSettingChangesWhileItRuns) {
    using enum vk::PresentModeKHR;
    Screen screen;
    const auto possible = Gpu::i().card().vk.getSurfacePresentModesKHR(screen.swapchain().surface_).value;
    const auto low_latency = std::ranges::contains(possible, eMailbox) ? eMailbox : eFifo;
    const auto off = std::ranges::contains(possible, eImmediate) ? eImmediate : low_latency;
    for (const auto& [value, mode] : {std::pair{"on", eFifo}, std::pair{"off", off}, std::pair{"low_latency", low_latency}, std::pair{"on", eFifo}}) {
        ASSERT_EQ(Console::i().run(fmt::format("gfx.vsync {}", value)), Result::OK);
        screen.fit();
        EXPECT_EQ(driver_->modes.back(), mode) << value;
        EXPECT_EQ(screen.swapchain().waitsForScreen(), mode == eFifo) << value;
        const usize builds = driver_->modes.size();
        screen.fit();
        EXPECT_EQ(driver_->modes.size(), builds);
    }
}

// The software driver is always content. Others are not.
TEST_P(SwapchainTest, TheWindowComesBackWhateverTheDriverSays) {
    using enum vk::Result;
    for (const u64 seed : {1, 2, 3}) {
        Screen screen;
        RNG rng{seed};
        const auto any = [&rng](std::vector<vk::Result> answers) {
            return [&rng, answers = std::move(answers)] { return rng.rngu(0, 3) != 0 ? eSuccess : answers[rng.rngu(0, answers.size() - 1)]; };
        };
        driver_->on_ask = any({eErrorOutOfDateKHR});
        driver_->on_acquire = any({eSuboptimalKHR, eErrorOutOfDateKHR, eTimeout, eErrorSurfaceLostKHR, eErrorOutOfHostMemory});
        driver_->on_present = any({eSuboptimalKHR, eErrorOutOfDateKHR, eErrorSurfaceLostKHR, eErrorOutOfHostMemory});
        u32 pictures = 0;
        for (u32 i = 0; i < 100; ++i) {
            pictures += screen.frame(screen.size()).x > 0 ? 1 : 0;
        }
        EXPECT_GT(pictures, 30U) << seed;
        EXPECT_LT(pictures, 100U) << seed;
        driver_->on_ask = {};
        driver_->on_acquire = {};
        driver_->on_present = {};
        screen.fit();
        while (!screen.swapchain().old_.empty()) {  // They do not stay forever.
            screen.frame(screen.size());
        }
    }
}

TEST_P(SwapchainTest, RunsWhileAnotherThreadPullsAtTheWindow) {
    threads::setCurrent(ThreadRole::MAIN, "main");
    for (u32 round = 0; round < 3; ++round) {
        Screen screen;
        std::atomic<u64> size = 0;
        std::atomic<bool> stop = false;
        std::atomic<u32> pictures = 0;
        std::thread render{[&] {
            threads::setCurrent(ThreadRole::RENDER, "render");
            while (!stop) {
                const u64 now = size;
                pictures += screen.frame({as<u32>(now >> 32U), as<u32>(now)}).x > 0 ? 1 : 0;
            }
            screen.close();
        }};
        const auto wait = [&] {
            for (const u32 before = pictures; pictures <= before + 1;) {
                SDL_PumpEvents();
            }
        };
        for (int i = 0; i < 50; ++i) {
            screen.resize({100 + (i * 37 % 300), 80 + (i * 53 % 200)});
            if (i % 10 == 5) {
                size = 0;
                SDL_HideWindow(screen.window());
                SDL_ShowWindow(screen.window());
            }
            const vec2u now = screen.size();
            size = (u64{now.x} << 32U) | now.y;
            if (i % 10 == 9) {
                wait();
            }
        }
        wait();
        stop = true;
        render.join();
    }
    threads::setCurrent(ThreadRole::RENDER, "main");
}

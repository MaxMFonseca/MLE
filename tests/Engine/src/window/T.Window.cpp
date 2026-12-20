#include <string_view>
#include <tuple>

#include "../WindowTest.h"
#include "mle/gpu/Gpu.h"
#include "mle/window/Window.h"

namespace {
/// These run on whatever display there is. Without a window manager, for example, nothing can cover the display.
class OpenWindow : public WindowTest {};
}  // namespace

TEST_F(OpenWindow, IsAsTheSystemHasAgreedTo) {
    const auto before = Window::i().settings();
    for (const auto mode : {WindowMode::BORDERLESS, WindowMode::WINDOWED}) {
        const Result res = Window::i().apply({.mode = mode});
        const auto now = Window::i().settings();
        EXPECT_EQ(now.mode, isError(res) ? before.mode : mode);
        if (now.mode == WindowMode::WINDOWED) {
            EXPECT_EQ(Window::i().state().size, vec2u{now.size});
        }
    }
    std::ignore = Window::i().apply(before);
    EXPECT_EQ(Window::i().settings().mode, before.mode);
    EXPECT_EQ(Window::i().settings().size, before.size);
}

TEST_F(OpenWindow, KeepsItsSizeWhileItIsMinimized) {
    if (std::string_view{SDL_GetCurrentVideoDriver()} == "wayland") {
        GTEST_SKIP() << "only the player can bring the window back there";
    }
    const auto before = Window::i().settings();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED}), Result::OK);  // Windows only lets the player bring back the others.
    const vec2u size = Window::i().state().size;

    SDL_MinimizeWindow(Window::i().getSDLWindow());
    SDL_SyncWindow(Window::i().getSDLWindow());
    Window::i().poll();
    EXPECT_EQ(Window::i().state().size, size);
    EXPECT_FALSE(Window::i().state().minimized && Window::i().state().visible);

    SDL_RestoreWindow(Window::i().getSDLWindow());
    SDL_SyncWindow(Window::i().getSDLWindow());
    Window::i().poll();
    EXPECT_FALSE(Window::i().state().minimized);
    EXPECT_EQ(Window::i().state().size, size);
    std::ignore = Window::i().apply(before);
}

TEST_F(OpenWindow, HasASurfaceForVulkan) {
    const auto surface_r = Window::i().createSurface(Gpu::i().instance());
    ASSERT_TRUE(surface_r.has_value());
    Gpu::i().instance().destroySurfaceKHR(*surface_r);
}

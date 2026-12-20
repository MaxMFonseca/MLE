#pragma once

#include <array>
#include <vector>

#include "Image.h"
#include "PictureFlow.h"
#include "Types.h"

namespace mle {
/// The setting gfx.vsync
enum class VSync : u8 {
    ON,           ///< As many pictures as the screen shows, and each one is shown whole.
    OFF,          ///< Drawing never waits for the screen. It can show parts of two pictures.
    LOW_LATENCY,  ///< Drawing never waits either, and the screen shows the newest whole picture. Like ON when the card cannot do it.
};

/// The pictures of a window. It begins and ends the frames, and Graph::show() draws into them. Render thread.
///
/// Swapchain window{surface};
/// check(window.beginFrame(size));
/// Graph g{gpu.frame(), cache};
/// ...
/// g.show(image);
/// g.execute();
/// const auto point_r = window.endFrame();
///
/// When nobody can see the window, or the driver has no picture yet, GpuFrame::picture() is empty and all of this still works. Such a frame
/// waits for nothing, and ten of them per second are enough.
class Swapchain final {
  public:
    MLE_NO_COPY_MOVE(Swapchain)

    /// From Window::createSurface(), and belongs to the swapchain then. Without one there is no window: the picture is an image of our own,
    /// which tests can read back.
    explicit Swapchain(vk::SurfaceKHR surface = {});
    /// Waits until nothing uses the pictures any more.
    ~Swapchain();

    /// Gpu::beginFrame() with a picture. Size of the window in pixels, or 0 when nobody can see it.
    Result beginFrame(vec2u size);
    /// Gpu::endFrame(), and shows the picture as soon as it is done. A frame with a picture must have shown something.
    Expected<GpuPoint> endFrame();

    /// The screen sets the pace: beginFrame() waits until it has let go of an older picture. Some drivers do not do what this says.
    [[nodiscard]] bool waitsForScreen() const { return waits_for_screen_; }

    /// The system has taken the surface away. That can happen when screens change. There are no pictures until there is a new one, which only
    /// the main thread can make.
    [[nodiscard]] bool needsSurface() const { return surface_lost_; }
    void setSurface(vk::SurfaceKHR surface);
    /// For a window whose surface could not be made yet. needsSurface() is true until it has one.
    void waitForSurface() { surface_lost_ = true; }

    /// Without a window: what the last frame has shown, for readback()
    [[nodiscard]] const Image* picture() const { return own_.get(); }

  private:
    /// The pictures of one size, and what belongs to them
    struct Chain {
        vk::SwapchainKHR vk{};
        std::vector<ImageHnd> images{};
        std::vector<vk::Semaphore> drawn{};  // One per image. When we get an image again, the screen has let go of its semaphore too.
        std::vector<vk::Fence> shown{};      // Each tells that the screen has let go of what one frame needed. Only with swapchain_maintenance
    };

    // For flow_
    PictureAnswer build();
    PictureAnswer acquire();
    PictureAnswer present();
    PictureAnswer toAnswer(vk::Result res);

    /// currentExtent is the size that new pictures would get, and 0 when there can be none.
    vk::SurfaceCapabilitiesKHR ask();
    /// One of chain_ that nobody uses any more, or a new one
    vk::Fence takeFence();
    /// Destroys the old pictures that nobody uses any more, or all of them.
    void dropOld(bool everything);

  private:
    vk::SurfaceKHR surface_;
    bool surface_lost_ = false;
    PictureFlow flow_;
    vec2u size_{};    // Of the window
    vec2u extent_{};  // Of the pictures. The two are different for a moment while somebody pulls at the window.
    VSync vsync_{};
    bool waits_for_screen_ = false;

    Chain chain_;
    std::vector<Chain> old_;
    u32 index_ = 0;                                       // The picture of the open frame
    std::array<vk::Semaphore, FRAMES_IN_FLIGHT> free_{};  // The screen has let go of it, and the frame can draw.

    ImageHnd own_;  // The picture without a window
};
}  // namespace mle

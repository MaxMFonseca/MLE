#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <semaphore>
#include <thread>

#include "FramePacket.h"
#include "PacketQueue.h"
#include "PictureClock.h"
#include "mle/core/CVar.h"
#include "mle/core/Jobs.h"
#include "mle/core/Profiler.h"
#include "mle/core/Service.h"
#include "mle/gpu/Swapchain.h"
#include "mle/gpu/Types.h"
#include "mle/gpu/Vulkan.h"
#include "mle/graph/Cache.h"
#include "mle/utils/containers/Latest.h"
#include "mle/window/Window.h"

namespace mle {
/// Draws the packets of the main thread, on a thread of its own. When it is too slow for all of them it takes the newest.
class Renderer final {
    MLE_SERVICE(Renderer)

  public:
    using Clock = GameClock::Clock;

    struct CreateInfo {
        bool thread = true;  ///< False: nothing is drawn until somebody with the role RENDER calls draw(). For tests.
    };
    using CI = CreateInfo;

    void init(const CI& ci);
    void shutdown() { stop(); }

    // Main thread

    /// The next packet, with its number and the time of the one before. Its window is from an older one.
    [[nodiscard]] FramePacket& packet();
    /// Hands it over.
    void publish();
    /// The number of the packet that is drawn now. Nobody uses those before it any more.
    [[nodiscard]] u64 current() const { return current_.load(std::memory_order_acquire); }
    /// The player did something at this time, and the next packet knows of it. The profiler shows how long it takes from here to the graphics card.
    void addInput(Clock::time_point time) { inputs_.send(time); }
    /// The window, or what there is instead of one.
    [[nodiscard]] Window::State window() const { return Window::running() ? Window::i().state() : no_window_; }
    /// Without a window: the pictures get this size from now on. At first it is 0, and there are none. Not while the thread runs.
    void resize(vec2u size);
    /// Without a window: the last picture, for readback(). Null when there was none. Not while the thread runs.
    [[nodiscard]] const Image* picture() const { return swapchain_ ? swapchain_->picture() : nullptr; }
    /// Finishes the picture and ends the thread. After that nobody uses a packet any more.
    void stop();

    // Render thread

    /// The time of the next picture.
    struct NextPicture {
        Clock::time_point earliest;  ///< Even if there is a new packet before.
        Clock::time_point latest;    ///< Even if there is none until then.
    };
    /// One frame with the newest packet, and when the next one should come. A test can say what time it is.
    NextPicture draw(std::optional<Clock::time_point> test_time = {});

    struct Pace {
        bool uploading = false;   ///< Uploads only arrive when frames go on.
        bool no_picture = false;  ///< The system has given none, so nothing sets the pace.
        bool vsync = false;       ///< Showing a picture waits for the screen.
        bool low_latency = false;
        u32 max_fps = 0;
        u32 max_fps_background = 0;
    };
    /// After the picture that began at `start` and shows this packet.
    [[nodiscard]] static NextPicture nextPicture(Clock::time_point start, const FramePacket& packet, const Pace& pace);

  private:
    void run();
    /// Main thread. It arrives in the next frame.
    void makeSurface();
    /// After a frame: the system can take the surface away, and only the main thread can make another one.
    void renewSurface();
    /// Sleeps until the next picture. False when the thread has to end.
    bool wait(const NextPicture& next);
    /// Everything that is seen, only when there is a picture of the window.
    void drawPicture(const FramePacket& packet);

  private:
    CVar<u32> max_fps_{"gfx.max_fps", 0, "Most pictures per second, at least 10. 0 is no limit", {.saved = true, .max = 1000}};
    CVar<u32> max_fps_background_{"gfx.max_fps_background", 30, "The same while another window has the focus", {.saved = true, .max = 1000}};
    CVar<bool> low_latency_{
        "gfx.low_latency",
        false,
        "Begins a picture when the last one is done, and shows a few less than the screen can. So none of them has to wait, and input is seen earlier",
        {.saved = true}};

    Window::State no_window_;
    Latest<FramePacket> packets_;
    StepLength step_length_;
    std::atomic<u64> current_ = 0;
    PacketQueue<Clock::time_point> inputs_;

    // Render thread
    std::unique_ptr<Swapchain> swapchain_;
    std::unique_ptr<GraphCache> cache_;
    JobHnd surface_job_;  // Makes a new surface.
    bool lost_ = false;   // The log has it already.
    PictureClock clock_;
    GpuPoint last_frame_;
    std::shared_ptr<PerfTrack> latency_track_;

    std::mutex mutex_;  // So that nobody falls asleep right after it has looked
    std::condition_variable wake_cv_;
    std::atomic<bool> stop_ = false;
    std::binary_semaphore ended_{0};
    std::atomic<VkSurfaceKHR> surface_ = nullptr;  // On its way from the main thread to the render thread
    std::thread thread_;
};
}  // namespace mle

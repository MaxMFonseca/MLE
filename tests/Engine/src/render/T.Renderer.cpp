#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <semaphore>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../WindowTest.h"
#include "../gpu/Driver.h"
#include "mle/assets/Assets.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"
#include "mle/graph/Graph.h"
#include "mle/render/GamePass.h"
#include "mle/render/PacketQueue.h"
#include "mle/render/Renderer.h"

/// The render thread and its packets, without the main loop.

namespace {
using Clock = Renderer::Clock;

class RendererTest : public ::testing::Test {
  protected:
    Core core_{coreCI()};
    std::optional<ServiceScope<Gpu>> gpu_;
    std::optional<ServiceScope<Assets>> assets_;
    std::optional<ServiceScope<Renderer>> renderer_;

    void TearDown() override {
        for (const auto* line : {"gfx.max_fps 0", "gfx.max_fps_background 30", "gfx.low_latency 0"}) {
            set(line);  // Before they are saved for the next program
        }
        renderer_.reset();
        assets_.reset();
        gpu_.reset();
        failForMessages();
    }

    /// Without a thread the test calls draw().
    void start(bool thread, Validation validation = Validation::AUTO) {
        gpu_.emplace(Gpu::CI{.headless = true, .validation = validation});
        ASSERT_TRUE(Gpu::running()) << Gpu::error();
        assets_.emplace();
        renderer_.emplace(Renderer::CI{.thread = thread});
    }
    static void set(std::string_view line) { std::ignore = Console::i().run(line); }

    /// The next one, of a window that has the focus. Nothing moves in it.
    static FramePacket& packet() {
        auto& ret = Renderer::i().packet();
        ret.time = {.step = ret.number, .rate = 60.0, .at = NOW};
        ret.window = {.focused = true, .visible = true};
        return ret;
    }
    static Renderer::NextPicture draw(Clock::time_point now = NOW) {
        threads::setCurrent(ThreadRole::RENDER, "main");
        const auto ret = Renderer::i().draw(now);
        threads::setCurrent(ThreadRole::MAIN, "main");
        return ret;
    }

    static constexpr Clock::time_point NOW{1h};
};

/// Calls look(packet) on the render thread after each picture, until it returns true.
class Looker final {
  public:
    MLE_NO_COPY_MOVE(Looker)
    explicit Looker(std::function<bool(const FramePacket&)> look) :
        look_(std::move(look)) {
        next();
    }
    /// It has returned true.
    ~Looker() { MLE_CHECK(done_.try_acquire_for(100s), "the render thread sleeps"); }

  private:
    void next() {
        Jobs::i().run({.name = "Look", .lane = JobLane::RENDER}, [this] {
            const auto& packets = Renderer::i().packets_;
            look_(packets.buffers_.at(packets.front_)) ? done_.release() : next();
        });
    }

    std::function<bool(const FramePacket&)> look_;
    std::binary_semaphore done_{0};
};

/// The card does nothing of what comes after this.
class Brake final {
  public:
    MLE_NO_COPY_MOVE(Brake)
    Brake() {
        const vk::SemaphoreTypeCreateInfo type{.semaphoreType = vk::SemaphoreType::eTimeline};
        semaphore_ = unwrap(Gpu::i().device().createSemaphore({.pNext = &type}));
        const vk::SemaphoreSubmitInfo wait{.semaphore = semaphore_, .value = 1, .stageMask = vk::PipelineStageFlagBits2::eAllCommands};
        for (const auto queue : {QueueId::GRAPHICS, Gpu::i().uploadQueue()}) {
            std::ignore = unwrap(Gpu::i().queue(queue).submit({.wait = {&wait, 1}}));
        }
    }
    ~Brake() {
        Gpu::i().retire([device = Gpu::i().device(), semaphore = semaphore_] { device.destroySemaphore(semaphore); });
    }
    void release() const { check(Gpu::i().device().signalSemaphore({.semaphore = semaphore_, .value = 1})); }

  private:
    vk::Semaphore semaphore_;
};

/// All of it is the number of the packet.
struct Things {
    const u64* owned = nullptr;  // By the layer
    std::vector<u64> numbers;
};

/// Tells what it was asked to draw. Until then the picture is red.
class WatchedPass final : public GamePass {
  public:
    explicit WatchedPass(const Buffer* waits_for = nullptr) :
        waits_for_(waits_for) {}

    void add(Graph& g, const FramePacket& /*packet*/, GraphImage target) override {
        g.graphics("Watched").color(target, Clear{{1, 0, 0, 1}});
        size = (u64{target.extent().x} << 32U) | target.extent().y;
        has_all = waits_for_ == nullptr || waits_for_->ready();
        ++pictures;
    }

    std::atomic<u64> size = 0;
    std::atomic<bool> has_all = false;
    std::atomic<u32> pictures = 0;

  private:
    const Buffer* waits_for_;
};

/// Its load() is a job that needs the main thread, the render thread and an upload, and then it is shown.
class LoadedLayer final : public Layer {
  public:
    explicit LoadedLayer(std::function<void()> loaded) :
        loaded_(std::move(loaded)) {}

    Result load(Loading& loading) override {
        const auto buffer_r = Gpu::i().upload(BufferCI{.name = "Loaded"}, Bytes(100));
        const auto draw = Jobs::i().run({.name = "Draw", .lane = JobLane::RENDER}, [] {});
        while (!loading.cancelled() && (!buffer_r || !(*buffer_r)->ready() || !draw.done())) {
            std::this_thread::yield();
        }
        Jobs::i().wait(draw);
        loaded_();
        return loading.cancelled() ? Result::CANCELLED : Result::OK;
    }

  private:
    std::function<void()> loaded_;
};

/// Uses the card and the render thread until nobody wants it any more.
class BusyLayer final : public Layer {
  public:
    BusyLayer(std::atomic<bool>& started, bool& ended) :
        started_(started),
        ended_(ended) {}

    Result load(Loading& loading) override {
        started_ = true;
        while (!loading.cancelled()) {
            std::ignore = Gpu::i().upload(BufferCI{.name = "Busy"}, Bytes(100));
            Jobs::i().wait(Jobs::i().run({.name = "Draw", .lane = JobLane::RENDER}, [] {}));
        }
        ended_ = true;
        return Result::CANCELLED;
    }

  private:
    std::atomic<bool>& started_;
    bool& ended_;
};

/// The whole engine, with another driver below the renderer. The test says what it answers, and then calls start().
class WindowRenderer : public ::testing::Test {
  protected:
    void SetUp() override {
        gpu_.emplace(Gpu::CI{});
        ASSERT_TRUE(Gpu::running()) << Gpu::error();
        driver_ = std::make_unique<Driver>();
    }
    void TearDown() override {
        rest_.reset();
        driver_.reset();
        gpu_.reset();
        failForMessages();
    }
    void start() { rest_.emplace(EngineMode::GAME); }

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

    /// A layer still loads, and gets the answers it waits for until the end.
    void loseCard(std::function<vk::Result()>& answer) {
        std::atomic<bool> started = false;
        answer = [&] { return driver_->shown >= 3 && started ? vk::Result::eErrorDeviceLost : vk::Result::eSuccess; };
        start();
        bool ended = false;
        Client::i().open(std::make_unique<BusyLayer>(started, ended));
        Client::i().run();
        EXPECT_TRUE(Gpu::i().lost());
        rest_.reset();
        EXPECT_TRUE(ended);
        const auto lines = Logger::i().recentLines(20);
        EXPECT_TRUE(std::ranges::any_of(lines, [](const std::string& line) { return line.contains("the card has finished"); }));
    }

    Core core_{coreCI()};
    ServiceScope<Window> window_{Window::CI{.title = "Test"}};
    std::optional<ServiceScope<Gpu>> gpu_;
    std::unique_ptr<Driver> driver_;
    std::optional<Engine::Rest> rest_;
};
}  // namespace

/// The main thread frees what it has shown as soon as the render thread is further. At first it waits for some pictures, and then for none.
TEST_F(RendererTest, TenThousandPacketsArriveWholeAndTheQueueLosesNothing) {
    constexpr u64 COUNT = 10'000;
    start(true);
    PacketQueue<u64> queue;
    std::vector<u64> received;
    std::deque<std::unique_ptr<u64>> owned;
    {
        const Looker looker{[&, newest = u64{0}](const FramePacket& packet) mutable {
            EXPECT_GE(packet.number, std::exchange(newest, packet.number));
            if (const auto* things = packet.find<Things>(); things != nullptr) {
                EXPECT_EQ(*things->owned, packet.number);
                EXPECT_EQ(things->numbers, std::vector(packet.number % 50, packet.number));
            }
            queue.receive(packet, [&](u64 number, u64 /*step*/) { received.push_back(number); });
            return packet.number == COUNT;
        }};
        for (u64 number = 1; number <= COUNT; ++number) {
            queue.send(number);
            auto& things = packet().reuse<Things>();
            things.owned = owned.emplace_back(std::make_unique<u64>(number)).get();
            things.numbers.assign(number % 50, number);
            Renderer::i().publish();
            while (number < COUNT / 4 && number % 3 == 0 && Renderer::i().current() < number) {
                std::this_thread::yield();
            }
            while (*owned.front() < Renderer::i().current()) {
                *owned.front() = 0;
                owned.pop_front();
            }
        }
    }
    ASSERT_EQ(received.size(), COUNT);
    for (u64 i = 0; i < COUNT; ++i) {
        ASSERT_EQ(received[i], i + 1);
    }
}

/// Nothing moves, so there are no new packets, and a minimized window has no picture. Who loads something still gets it.
TEST_F(RendererTest, UploadsArriveWhenNothingHappens) {
    start(true);
    for (const bool visible : {true, false}) {
        packet().window.visible = visible;
        Renderer::i().publish();
        const Looker drawn{[&](const FramePacket& packet) { return packet.window.visible == visible; }};
        for (int i = 0; i < 3; ++i) {
            const auto buffer = unwrap(Gpu::i().upload(BufferCI{.name = "Late"}, Bytes(100)));
            const Looker arrived{[&](const FramePacket&) { return buffer->ready(); }};
        }
    }
}

/// There is one packet, and the picture with the late thing in it comes without another one.
TEST_F(RendererTest, AMenuShowsWhatArrivesAlthoughNothingMoves) {
    start(false);
    auto& renderer = Renderer::i();
    renderer.resize({64, 64});
    const Brake brake;
    const auto buffer = unwrap(Gpu::i().upload(BufferCI{.name = "Late"}, Bytes(100)));
    WatchedPass pass{buffer.get()};
    packet().draw(pass, PassPlace::BEFORE_UI);
    renderer.publish();
    draw();
    EXPECT_EQ(pass.pictures, 1U);
    EXPECT_FALSE(pass.has_all);
    renderer.thread_ = std::thread{[&] { renderer.run(); }};
    brake.release();
    {
        const Looker looker{[&](const FramePacket&) { return pass.has_all.load(); }};
    }
    renderer.stop();
}

/// And they still run when there is no frame, because somebody may wait for them.
TEST_F(RendererTest, JobsOfTheRenderThreadCanUseTheFrame) {
    start(false);
    u64 number = 0;
    Jobs::i().run({.name = "Draw", .lane = JobLane::RENDER}, [&] { number = Gpu::i().frame().number(); });
    draw();
    EXPECT_GT(number, 0U);

    Gpu::i().lost_ = true;
    bool ran = false;
    Jobs::i().run({.name = "Draw", .lane = JobLane::RENDER}, [&] { ran = true; });
    draw();
    EXPECT_TRUE(ran);
    Gpu::i().lost_ = false;  // It was not true.
}

TEST_F(RendererTest, FramesGoOnFasterUntilAllUploadsAreThere) {
    start(false);
    const Brake brake;
    const auto buffer = unwrap(Gpu::i().upload(BufferCI{.name = "Slow"}, Bytes(100)));
    packet();
    Renderer::i().publish();
    EXPECT_EQ(draw().latest, NOW + 20ms);
    brake.release();
    check(Gpu::i().waitUploads().error_or(Result::OK));
    EXPECT_EQ(draw().latest, NOW + 100ms);
    EXPECT_TRUE(buffer->ready());
}

TEST_F(RendererTest, KeepsTheSettingsOfThePlayer) {
    start(false);
    for (const auto& [line, focused, next] :
         {std::tuple{"gfx.max_fps 50", true, 20ms}, {"gfx.max_fps_background 20", false, 50ms}, {"gfx.max_fps_background 0", false, 20ms}}) {
        set(line);
        packet().window.focused = focused;
        Renderer::i().publish();
        EXPECT_EQ(draw().earliest, NOW + next) << line;
    }
}

TEST_F(RendererTest, SleepsUntilItIsNeeded) {
    start(false);
    auto& renderer = Renderer::i();
    bool goes_on = false;
    const auto wait = [&](const Renderer::NextPicture& next) { renderer.thread_ = std::thread{[&, next] { goes_on = renderer.wait(next); }}; };
    const auto never = Clock::now() + 10s;

    wait({.earliest = {}, .latest = never});
    std::this_thread::sleep_for(5ms);  // So that it sleeps when the packet comes.
    renderer.publish();
    renderer.thread_.join();
    EXPECT_TRUE(goes_on);

    // The limit counts although there is a packet.
    const auto soon = Clock::now() + 5ms;
    wait({.earliest = soon, .latest = never});
    renderer.thread_.join();
    EXPECT_GE(Clock::now(), soon);
    EXPECT_TRUE(goes_on);

    renderer.thread_ = std::thread{[&] {
        goes_on = renderer.wait({.earliest = never, .latest = never});
        renderer.ended_.release();
    }};
    std::this_thread::sleep_for(5ms);
    renderer.stop();
    EXPECT_FALSE(goes_on);
    EXPECT_LT(Clock::now(), never - 1s) << "Nobody has woken it up";
}

TEST_F(RendererTest, WithLowLatencyAPictureWaitsForTheLastOneAndHasTheNewestPacket) {
    start(false);
    set("gfx.low_latency 1");
    const Brake brake;
    packet();
    Renderer::i().publish();
    draw();

    std::binary_semaphore drawn{0};
    bool released = false;
    std::thread main_thread{[&] {
        threads::setCurrent(ThreadRole::MAIN, "other");
        EXPECT_FALSE(drawn.try_acquire_for(50ms)) << "It has not waited";
        packet();
        Renderer::i().publish();
        released = true;
        brake.release();
    }};
    draw();
    drawn.release();
    main_thread.join();
    EXPECT_TRUE(released);
    EXPECT_EQ(Renderer::i().current(), 2U);
}

TEST_F(RendererTest, MeasuresFromTheOldestInputUntilThePictureIsSubmitted) {
    start(false);
    const auto measured = [] {
        Profiler::i().collect();
        return Profiler::i().history("input", "Input to graphics card");
    };
    Renderer::i().addInput(NOW + 5ms);
    Renderer::i().addInput(NOW + 2ms);
    Renderer::i().publish();
    Renderer::i().addInput(NOW + 10ms);
    Renderer::i().publish();  // The one before is skipped.
    Renderer::i().addInput(NOW + 11ms);
    draw(NOW + 30ms);
    draw(NOW + 40ms);
    EXPECT_EQ(measured(), std::vector{28.0F});
    Renderer::i().publish();
    draw(NOW + 50ms);
    EXPECT_EQ(measured(), (std::vector{28.0F, 39.0F}));
}

TEST_F(RendererTest, NeedsNoMemoryForAPicture) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only debug builds count";
    }
    start(false, Validation::OFF);  // The validation layer needs a lot.
    set("gfx.low_latency 1");       // Otherwise it depends on the card how many frames are on their way.
    Renderer::i().resize({64, 64});
    WatchedPass pass;
    PacketQueue<u64> queue;
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            queue.send(1);
            Renderer::i().addInput(NOW);
            packet().reuse<Things>().numbers.assign(100, 1);
            Renderer::i().packet().draw(pass, PassPlace::BEFORE_UI);
            Renderer::i().publish();
            threads::setCurrent(ThreadRole::RENDER, "main");
            queue.receive(Renderer::i().packets_.read(), [](u64, u64) {});
            draw();
        }
    };
    frames(20);
    const u32 before = threadAllocations();
    frames(100);
    EXPECT_EQ(threadAllocations(), before);
    EXPECT_EQ(pass.pictures, 120U);
}

TEST_F(WindowRenderer, FramesGoOnWithoutPicturesWhileTheWindowIsHidden) {
    start();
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

/// The system says that the window can be seen, but gives no pictures of it.
TEST_F(WindowRenderer, FramesWithoutPicturesAreRare) {
    driver_->on_acquire = [] { return vk::Result::eNotReady; };
    start();
    const auto run_frames = [](u64 count) {
        const u64 end = Gpu::i().frame_number_ + count;
        runUntil([&] {
            auto& packet = Renderer::i().packet();
            packet.window = {.refresh_rate = 240.0F, .focused = true, .visible = true};
            Renderer::i().publish();
            return Gpu::i().frame_number_ >= end;
        });
    };
    run_frames(3);
    const Stopwatch time;
    run_frames(10);
    EXPECT_GT(time.elapsedSecFloat(), 0.15F) << "They must not use all of a processor core.";
}

/// Without a window manager nothing covers the display, and then the size is the only thing that changes.
TEST_F(WindowRenderer, PicturesFollowTheWindow) {
    class Drawn final : public Layer {
      public:
        explicit Drawn(std::shared_ptr<WatchedPass> pass) :
            pass_(std::move(pass)) {}
        void draw(FramePacket& packet) override { packet.draw(*pass_, PassPlace::AFTER_UI); }

      private:
        std::shared_ptr<WatchedPass> pass_;
    };
    const auto pass = std::make_shared<WatchedPass>();
    start();
    Client::i().open(std::make_unique<Drawn>(pass));
    const auto before = Window::i().settings();
    const auto fits = [&] {
        const u32 pictures = pass->pictures + 2;
        const u32 shown = driver_->shown + 2;
        runUntil([&] {
            Client::i().turn(Client::Clock::now());
            const vec2u size = Window::i().state().size;
            return pass->pictures >= pictures && driver_->shown >= shown && pass->size == ((u64{size.x} << 32U) | size.y);
        });
    };
    for (const vec2i size : {vec2i{400, 300}, vec2i{640, 200}, vec2i{100, 500}}) {
        ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = size}), Result::OK);
        fits();
        std::ignore = Window::i().apply({.mode = WindowMode::BORDERLESS});
        fits();
    }
    std::ignore = Window::i().apply(before);
    fits();
}

TEST_F(WindowRenderer, ALayerLoadsWhileNobodySeesTheWindow) {
    start();
    SDL_HideWindow(Window::i().getSDLWindow());
    runUntil([] { return !Window::i().state().visible; });
    std::atomic<bool> loaded = false;
    Client::i().open(std::make_unique<LoadedLayer>([&] {
        loaded = true;
        Client::i().requestStop();
    }));
    Client::i().run();
    EXPECT_TRUE(loaded);
    SDL_ShowWindow(Window::i().getSDLWindow());
}

TEST_F(WindowRenderer, TheMainThreadMakesANewSurfaceEachTimeItIsLost) {
    driver_->on_acquire = [calls = 0]() mutable {
        ++calls;
        return calls == 3 || calls == 4 || calls == 7 ? vk::Result::eErrorSurfaceLostKHR : vk::Result::eSuccess;
    };
    start();
    runUntil([&] { return driver_->shown > 8; });
    EXPECT_GE(driver_->modes.size(), 4U);
}

// The system can also refuse a surface, for a moment. SDL does so for a window that it does not know.
TEST_F(WindowRenderer, TriesAgainWhenThereIsNoSurfaceAtTheStart) {
    auto* window = std::exchange(Window::i().window_, nullptr);
    ASSERT_FALSE(Window::i().createSurface(Gpu::i().instance()).has_value());
    start();
    Window::i().window_ = window;
    runUntil([&] { return driver_->shown > 2; });
}

TEST_F(WindowRenderer, TriesAgainWhenTheSystemHasNoNewSurfaceYet) {
    driver_->on_acquire = [calls = 0]() mutable { return ++calls == 3 ? vk::Result::eErrorSurfaceLostKHR : vk::Result::eSuccess; };
    start();
    const auto asked = [] {
        const std::scoped_lock lock(Jobs::i().mutex_);
        return !Jobs::i().lanes_[0].empty();
    };
    for (int i = 0; i < 3; ++i) {
        while (!asked()) {
            std::this_thread::yield();
        }
        auto* window = std::exchange(Window::i().window_, nullptr);
        Jobs::i().runLane(JobLane::MAIN);
        Window::i().window_ = window;
    }
    const u32 shown = driver_->shown;
    runUntil([&] { return driver_->shown > shown + 2; });
}

TEST_F(WindowRenderer, TheGameEndsWhenTheCardIsLostWhileItDraws) {
    loseCard(driver_->on_present);
}

/// The frame has begun, and never ends.
TEST_F(WindowRenderer, TheGameEndsWhenTheCardIsLostAtTheStartOfAFrame) {
    loseCard(driver_->on_acquire);
}

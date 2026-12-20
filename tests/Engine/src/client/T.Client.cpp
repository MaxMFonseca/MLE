#include <SDL3/SDL_events.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

#include "../WindowTest.h"
#include "mle/assets/Assets.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/core/Mods.h"
#include "mle/core/Profiler.h"

/// The main loop as it runs on the computer of a player: in real time, with a window and a render thread.

namespace {
struct Seen {
    int starts = 0;
    int stops = 0;
    int updates = 0;
    int questions = 0;
    bool updated_after_stop = false;
};

void closeWindow() {
    SDL_Event event{.type = SDL_EVENT_QUIT};
    SDL_PushEvent(&event);
}

/// Stops the game itself in the fifth update.
class StoppingLayer final : public Layer {
  public:
    explicit StoppingLayer(Seen& seen) :
        seen_(seen) {}

    Result start() override {
        ++seen_.starts;
        return Result::OK;
    }
    void stop() override { ++seen_.stops; }

    void update(const FrameTime& /*time*/) override {
        seen_.updated_after_stop |= seen_.starts == seen_.stops;
        if (++seen_.updates == 5) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
        }
    }

  private:
    Seen& seen_;
};

/// The player wants to close the window until it says yes.
class ClosedLayer final : public Layer {
  public:
    ClosedLayer(Seen& seen, int refusals) :
        seen_(seen),
        refusals_(refusals) {}

    void update(const FrameTime& /*time*/) override {
        ++seen_.updates;
        if (seen_.questions <= refusals_) {
            closeWindow();
        }
    }

    bool mayClose() override { return ++seen_.questions > refusals_; }

  private:
    Seen& seen_;
    int refusals_;
};

/// Presses a key until the profiler has measured how long that takes.
class PressingLayer final : public Layer {
  public:
    explicit PressingLayer(std::vector<f32>& measured) :
        measured_(measured) {}

    void update(const FrameTime& /*time*/) override {
        measured_ = Profiler::i().history("input", "Input to graphics card");
        if (++updates_ == 1'000 || !measured_.empty()) {
            Client::i().requestStop();
        }
        SDL_Event event{.type = SDL_EVENT_KEY_DOWN};
        SDL_PushEvent(&event);
    }

  private:
    std::vector<f32>& measured_;
    int updates_ = 0;
};

/// Looks who destroys it, and when.
class DrawnLayer final : public Layer {
  public:
    explicit DrawnLayer(bool& is_right) :
        is_right_(is_right) {}
    ~DrawnLayer() override { is_right_ = threads::currentRole() == ThreadRole::MAIN && Renderer::i().current() > last_packet_; }

    void draw(FramePacket& packet) override {
        last_packet_ = packet.number;
        Client::i().requestStop();
    }

  private:
    bool& is_right_;
    u64 last_packet_ = 0;
};

/// Its load() closes the window, and only ends when it is cancelled.
class EndlessLayer final : public Layer {
  public:
    explicit EndlessLayer(bool& has_ended) :
        has_ended_(has_ended) {}

    Result load(Loading& loading) override {
        closeWindow();
        while (!loading.cancelled()) {
            std::this_thread::yield();
        }
        has_ended_ = true;
        return Result::CANCELLED;
    }

  private:
    bool& has_ended_;
};

/// 20 jobs use everything that a job can use, until nobody wants them any more. Meanwhile somebody closes the window.
class BusyLayer final : public Layer {
  public:
    explicit BusyLayer(std::atomic<int>& ended) :
        ended_(ended) {}

    Result load(Loading& loading) override {
        const auto work = [&] {
            do {
                EXPECT_GT(Window::i().state().size.x, 0U);
                EXPECT_TRUE(Gpu::i().upload(BufferCI{.name = "Busy"}, Bytes(1024)).has_value());
                std::ignore = Jobs::i().run({.name = "Draw", .lane = JobLane::RENDER}, [] { EXPECT_FALSE(Gpu::i().lost()); });
                Jobs::i().wait(Jobs::i().run({.name = "Play", .lane = JobLane::MAIN}, [] { Audio::i().play("busy"); }));
            } while (!loading.cancelled());
            ++ended_;
        };
        std::vector<JobHnd> jobs(20);
        for (JobHnd& job : jobs) {
            job = Jobs::i().run({.name = "Busy", .prio = JobPrio::BACKGROUND}, work);
        }
        closeWindow();
        Jobs::i().wait(Jobs::i().run({.name = "All", .prio = JobPrio::BACKGROUND, .after = jobs}, [] {}));
        return Result::OK;
    }

  private:
    std::atomic<int>& ended_;
};

class RunningClient : public WindowTest {
  protected:
    static void run(std::unique_ptr<Layer> layer) {
        Client::i().open(std::move(layer));
        Client::i().run();
    }
};
}  // namespace

TEST_F(RunningClient, RunsAGameUntilItStopsAndThenAnotherOne) {
    Seen seen;
    for (int i = 1; i <= 2; ++i) {
        run(std::make_unique<StoppingLayer>(seen));
        EXPECT_EQ(seen.updates, 5);
        EXPECT_EQ(seen.starts, i);
        EXPECT_EQ(seen.stops, i - 1) << "It could go on";
        closeLayers();
        EXPECT_EQ(seen.stops, i);
        seen.updates = 0;
        EXPECT_FALSE(seen.updated_after_stop);
    }
}

TEST_F(RunningClient, ThePlayerClosesTheWindow) {
    Seen seen;
    run(std::make_unique<ClosedLayer>(seen, 0));
    EXPECT_EQ(seen.questions, 1);
}

TEST_F(RunningClient, ALayerMayRefuseToClose) {
    Seen seen;
    run(std::make_unique<ClosedLayer>(seen, 3));
    EXPECT_EQ(seen.questions, 4);
    EXPECT_GE(seen.updates, 4);
}

TEST_F(RunningClient, ALayerIsDestroyedAfterItsLastPicture) {
    for (int i = 0; i < 10; ++i) {
        bool is_right = false;
        run(std::make_unique<DrawnLayer>(is_right));
        closeLayers();
        EXPECT_TRUE(is_right);
    }
}

TEST_F(RunningClient, MeasuresHowLongAPressTakesToThePicture) {
    std::vector<f32> measured;
    run(std::make_unique<PressingLayer>(measured));
    ASSERT_FALSE(measured.empty());
    EXPECT_GT(measured.front(), 0.0F);
    EXPECT_LT(measured.front(), 10'000.0F);
}

TEST_F(RunningClient, AGameThatWasStoppedBeforeItRunsEndsAtOnce) {
    Seen seen;
    Client::i().requestStop();
    run(std::make_unique<ClosedLayer>(seen, 0));
    EXPECT_EQ(seen.updates, 0);
}

/// On a fast screen there are turns without a step, and their packets know nothing of the key.
TEST_F(RunningClient, MeasuresFromThePressToThePictureThatKnowsOfIt) {
    auto now = Client::Clock::now();
    Client::i().open(std::make_unique<Layer>());
    do {
        Client::i().turn(now += 17ms);
    } while (Client::i().loading() != nullptr);
    Client::i().turn(now += 17ms);
    SDL_Event event{.type = SDL_EVENT_KEY_DOWN};
    SDL_PushEvent(&event);
    Client::i().turn(now += 1ms);
    EXPECT_TRUE(Client::i().input_.has_value());
    Client::i().turn(now += 17ms);
    EXPECT_FALSE(Client::i().input_.has_value());
}

/// These need an end of the engine.
TEST(EngineEnd, ClosingTheWindowEndsWhatLoads) {
    bool has_ended = false;
    {
        const Engine engine{coreCI()};
        ASSERT_TRUE(engine.running()) << engine.error();
        Client::i().open(std::make_unique<EndlessLayer>(has_ended));
        Client::i().run();
    }
    EXPECT_TRUE(has_ended);
}

/// The player closes the game during a loading screen.
TEST(EngineEnd, ALayerMayHaveAssetsThatStillLoad) {
    class ZoneLayer final : public Layer {
      public:
        Result load(Loading& loading) override {
            const std::vector<std::string> names(50, "mle/materials/standard");
            zone_ = Assets::i().group(names);
            loading.wait(zone_);
            closeWindow();
            return Result::OK;
        }

      private:
        AssetGroup zone_;
    };
    const Engine engine{coreCI()};
    ASSERT_TRUE(engine.running()) << engine.error();
    Client::i().open(std::make_unique<ZoneLayer>());
    Client::i().run();
}

TEST(EngineEnd, WaitsForJobsThatUseEverything) {
    std::atomic<int> ended = 0;
    {
        const Engine engine{coreCI()};
        ASSERT_TRUE(engine.running()) << engine.error();
        Client::i().open(std::make_unique<BusyLayer>(ended));
        Client::i().run();
        EXPECT_NE(Client::i().loading(), nullptr);
    }
    EXPECT_EQ(ended, 20);
}

/// While the game runs, the render thread does the job.
TEST(EngineEnd, ADestructorMayWaitForAJobOfTheRenderThread) {
    class WaitingLayer final : public Layer {
      public:
        ~WaitingLayer() override {
            Jobs::i().wait(Jobs::i().run({.lane = JobLane::RENDER}, [] {}));
        }
        void simulate(const Step& /*step*/) override { Client::i().requestStop(); }
    };
    const Engine engine{coreCI()};
    ASSERT_TRUE(engine.running()) << engine.error();
    Client::i().open(std::make_unique<WaitingLayer>());
    Client::i().run();
}

/// All workers are busy until the end has begun.
TEST(EngineEnd, ThePlayerMayBeFasterThanThePipelineCache) {
    const Core core{coreCI()};
    const ServiceScope<Gpu> gpu{Gpu::CI{.headless = true}};
    ASSERT_TRUE(Gpu::running()) << Gpu::error();
    for (usize i = 0; i < Jobs::i().worker_count_; ++i) {
        Jobs::i().run({.prio = JobPrio::FRAME}, [] {
            for (bool is_over = false; !is_over; std::this_thread::yield()) {
                const std::scoped_lock lock(Jobs::i().mutex_);
                is_over = Jobs::i().stop_;
            }
        });
    }
    const Engine::Rest rest{EngineMode::TEST};
    EXPECT_FALSE(Pipelines::i().load_cache_.done());
}

/// It is the first thing of a game that runs, and no layer has started before it.
TEST(EngineEnd, TheFirstLoadingScreenHasATableForItsScripts) {
    class Screen final : public Layer {
        Result start() override {
            Client::i().getGameLayerTable()["progress"] = 1;
            EXPECT_TRUE(Client::i().lua().run("return G.progress")->is<int>());
            return Result::OK;
        }
    };
    const Engine engine{coreCI(), EngineMode::TEST};
    ASSERT_TRUE(engine.running()) << engine.error();
    Client::i().open(std::make_unique<Layer>(), {.loading = std::make_unique<Screen>()});
    Client::i().turn(Client::Clock::time_point{1s});
}

TEST(EngineEnd, AGameWithoutAFirstLayerSaysWhy) {
    class BrokenLayer final : public Layer {
        Result load(Loading& loading) override {
            loading.step("Forest", 0.5F);
            return Result::NOT_FOUND;
        }
    };
    const Engine engine{coreCI()};
    ASSERT_TRUE(engine.running()) << engine.error();
    Client::i().open(std::make_unique<BrokenLayer>());
    Client::i().run();
    EXPECT_EQ(Client::i().error(), "Loading failed at \"Forest\": NOT_FOUND");
}

TEST(EngineEnd, StartsFiveTimesInOneProgram) {
    for (int i = 0; i < 5; ++i) {
        for (const auto mode : {EngineMode::GAME, EngineMode::TEST}) {
            const Engine engine{coreCI(), mode};
            ASSERT_TRUE(engine.running()) << engine.error();
            Client::i().open(std::make_unique<Layer>());
            for (int j = 0; j < 3; ++j) {
                Client::i().turn(Client::Clock::now());
            }
        }
    }
}

/// Most of what a mod can break comes with the first layer, and that can load for longer.
TEST(EngineEnd, AStartWithModsHasWorkedTenSecondsAfterTheFirstLayer) {
    std::atomic<bool> may_end = false;
    class SlowLayer final : public Layer {
      public:
        explicit SlowLayer(const std::atomic<bool>& may_end) :
            may_end_(may_end) {}
        Result load(Loading& loading) override {
            while (!may_end_ && !loading.cancelled()) {
                std::this_thread::yield();
            }
            return Result::OK;
        }

      private:
        const std::atomic<bool>& may_end_;
    };
    const Engine engine{coreCI(), EngineMode::TEST};
    ASSERT_TRUE(engine.running()) << engine.error();
    const auto marker = testDir() / "running_mod.txt";
    auto& mods = Mods::i();
    mods.marker_ = marker;
    mods.marker_file_.open(marker);
    auto& client = Client::i();
    const auto start = Client::Clock::now();
    client.open(std::make_unique<SlowLayer>(may_end));
    client.turn(start);
    client.turn(start + 11s);
    EXPECT_TRUE(std::filesystem::exists(marker)) << "It still loads";
    may_end = true;
    do {
        client.turn(start + 20s);
    } while (client.loading() != nullptr);
    client.turn(start + 21s);
    client.turn(start + 30s);
    EXPECT_TRUE(std::filesystem::exists(marker));
    client.turn(start + 32s);
    EXPECT_FALSE(std::filesystem::exists(marker));
}

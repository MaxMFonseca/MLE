#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "GameClock.h"
#include "Layer.h"
#include "Layers.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Profiler.h"
#include "mle/core/Service.h"
#include "mle/core/Threads.h"
#include "mle/lua/Lua.h"
#include "mle/ui/UI.h"

namespace mle {
/// The main loop, its layers and Lua. Main thread only.
class Client final {
    MLE_SERVICE(Client)

  public:
    using Clock = GameClock::Clock;

    struct OpenOptions {
        std::unique_ptr<Layer> loading;  ///< Covers everything until the new one has started. Without it the layers before go on until then.
    };

    void init();
    /// Stops the layers, then the jobs and the render thread. All services are still there for them.
    void shutdown();

    /// Runs the game until somebody stops it.
    void run();
    /// One turn of the main loop at this time. run() does it 60 times per second or more often, and a test as it likes.
    void turn(Clock::time_point now);
    /// Ends the game without asking anybody. A player who closes the window can be stopped by Layer::mayClose(). Any thread.
    void requestStop();
    /// Why the first layer could not be shown. Then the game stops by itself.
    [[nodiscard]] const std::string& error() const { return layers_.error(); }

    // Layers. All of these can be called at any time, also by a layer about itself. It happens at the end of the turn.

    /// Loads this layer. When it is ready, it takes the place of all others, and has a clock with normal speed. When it cannot load, the others go on.
    /// When it cannot start, the lowest of them starts once more, and the ones on top of it are gone. A second call before it is ready replaces it.
    ///
    /// Client::i().open(std::make_unique<World>(save), {.loading = std::make_unique<LoadingScreen>()});
    void open(std::unique_ptr<Layer> layer, OpenOptions options = {}) {
        MLE_ASSERT_THREAD(MAIN);
        layers_.open(std::move(layer), std::move(options.loading));
    }
    /// Lays this one on top of the others. It should be small, because its load() runs on the main thread. While there is a loading screen it lies on that
    /// and goes with it. Before the first layer has started there is nothing below it, and it is not shown.
    void push(std::unique_ptr<Layer> layer) {
        MLE_ASSERT_THREAD(MAIN);
        layers_.push(std::move(layer));
    }
    /// Takes away what push() has shown.
    void close(const Layer& layer) {
        MLE_ASSERT_THREAD(MAIN);
        layers_.close(layer);
    }
    /// How far the layer is that loads now. nullptr when there is none.
    [[nodiscard]] const Loading* loading() const {
        MLE_ASSERT_THREAD(MAIN);
        return layers_.loading();
    }

    /// Speed and pause of the game.
    [[nodiscard]] GameClock& clock() {
        MLE_ASSERT_THREAD(MAIN);
        return clock_;
    }

    [[nodiscard]] Lua& lua() {
        MLE_ASSERT_THREAD(MAIN);
        return lua_;
    }
    /// C in Lua: what the engine has for scripts.
    [[nodiscard]] sol::table& getCTable() { return client_table_; }
    /// G in Lua: what the game has for scripts. Each layer that open() shows gets a new one before start().
    [[nodiscard]] sol::table& getGameLayerTable() { return game_layer_table_; }

    /// When the turn after the one that began at `start` begins, and from when on an event can bring it forward.
    struct NextTurn {
        Clock::time_point earliest;
        Clock::time_point latest;
    };
    [[nodiscard]] static NextTurn nextTurn(Clock::time_point start, bool moving, f32 refresh_rate, std::optional<Clock::time_point> next_step);

  private:
    void wait(Clock::time_point start);
    void handleEvents();
    void simulate(f32 dt);
    void draw();
    /// Tells everybody which files have changed.
    void reloadFiles();
    /// For a new screen.
    void beginLayer();
    /// Says which files have made a value in the data, for example for "why weapon.cinder_bow.damage".
    void printHistory(const ConArgs& args);

  private:
    std::atomic<bool> stop_requested_ = false;

    Lua lua_;
    sol::table client_table_;
    sol::table game_layer_table_;
    std::optional<ServiceScope<UI>> ui_;

    GameClock clock_;
    std::optional<Clock::time_point> first_turn_;
    Clock::duration running_time_{};
    std::optional<Clock::duration> first_layer_;  // The running time when it was there
    std::optional<Clock::time_point> last_turn_;  // Of the same layer
    std::optional<Clock::time_point> input_;      // The oldest that no action knows of yet
    Layers layers_{[this] { beginLayer(); }};     // After Lua, because layers have tables of it.

    std::shared_ptr<PerfTrack> dropped_track_;
    std::unique_ptr<ConCmd> stop_cmd_;
    std::unique_ptr<ConCmd> lua_cmd_;
    std::unique_ptr<ConCmd> why_cmd_;
    CVar<u32> gc_budget_us_{"lua.gc_budget_us", 300, "Microseconds per update to free memory of Lua", {.max = 10'000}};
};
}  // namespace mle

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "Layer.h"
#include "SimulationClock.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Service.h"
#include "mle/lua/Lua.h"
#include "mle/ui/UI.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/Utils.h"

namespace mle {
class Client final {
    MLE_SERVICE(Client)
  public:
    void init();
    void shutdown();

    /// Runs until requestStop(), then shuts the layer down.
    void run();
    /// Ends the game without asking anybody. A player who closes the window can be stopped by Layer::mayClose().
    void requestStop();

    void pushGameLayer(std::unique_ptr<client::Layer> layer) { next_game_layer_ = std::move(layer); }

    [[nodiscard]] const auto& getRunningStopwatch() const { return running_sw_; }

    auto& lua() { return lua_; }
    auto& getCTable() { return client_table_; }
    auto& getGameLayerTable() { return game_layer_table_; }

    void addShutdownCallback(std::move_only_function<void()> cb) { shutdown_callbacks_.emplace_back(std::move(cb)); }

  private:
    void update(const client::UpdateTiming& timing);
    /// Tells everybody which files have changed.
    void reloadFiles();
    /// Says which files have made a value in the data, for example for "why weapon.cinder_bow.damage".
    void printHistory(const ConArgs& args);
    void checkNextGameLayer();
    void shutdownLayer();

  private:
    std::atomic<bool> stop_requested_ = false;

    Lua lua_;
    sol::table client_table_;
    sol::table game_layer_table_;
    std::optional<ServiceScope<UI>> ui_;

    std::unique_ptr<client::Layer> game_layer_;
    std::unique_ptr<client::Layer> next_game_layer_;

    Stopwatch running_sw_{};
    client::SimulationClock simulation_clock_{};

    std::unique_ptr<ConCmd> stop_cmd_;
    std::unique_ptr<ConCmd> lua_cmd_;
    std::unique_ptr<ConCmd> why_cmd_;
    CVar<u32> gc_budget_us_{"lua.gc_budget_us", 300, "Microseconds per update to free memory of Lua", {.max = 10'000}};

    std::vector<std::move_only_function<void()>> shutdown_callbacks_;
};
}  // namespace mle

#include "Client.h"

#include <chrono>

#include "mle/audio/AudioEngine.h"
#include "mle/client/layers/PerfLayer.h"
#include "mle/client/layers/TerminalLayer.h"
#include "mle/core/Assert.h"
#include "mle/core/Console.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"
#include "mle/renderer/Image.h"
#include "mle/renderer/Renderer.h"
#include "mle/ui/LuaUTGUI.h"
#include "mle/utils/Color.h"
#include "mle/utils/ECS.h"
#include "mle/utils/Stopwatch.h"
#include "mle/window/TextBox.h"
#include "mle/window/Window.h"

namespace mle {
void Client::init() {
    MLE_I("MLE Client initializing...");

    MLE_I("Lua init");
    lua_.init();

    MLE_D("Tailwind colors.");
    color_cache_.add(lua_.require("mle/tailwind_colors").as<sol::table>());
    if (const auto icolor_r = lua_.tryRequire("i/colors"); icolor_r.has_value()) {
        MLE_D("Adding i/colors to color cache");
        color_cache_.add(icolor_r.value().as<sol::table>());
    }

    MLE_D("Creating client table in Lua");
    client_table_ = lua_.createTable("C");
    client_table_["stop"] = []() {
        MLE_I("Client stop requested from Lua");
        Client::i().requestStop();
    };

    AudioEngine::addLuaBinding();
    lua::makeUTGUI(lua_);
    ui::system::LuaElementOps::init(lua_);

    // FIXME: color cache should handle this table
    MLE_D("Creating colors table");
    auto colors_table = lua_.createTable("Colors");
    color_cache_.fillTable(colors_table);
    MLE_T(colors_table);

    window_close_el_ = Window::i().getED().makeListener<window::ev::Close>([this](const auto&) { requestStop(); });
    stop_cmd_ = std::make_unique<ConCmd>("stop", "Ends the game", [this](const ConArgs&) { requestStop(); });

    MLE_I("MLE Client initialized successfully.");
}

void Client::shutdown() {
    MLE_I("MLE Client shut down after {:.1f}s", running_sw_.elapsedSecFloat());
}

void Client::addPerfLayer() {
    MLE_I("Adding PerfLayer");
    addDebugLayer("perf", std::make_unique<client::PerfLayer>());
}

void Client::addTerminalLayer() {
    MLE_I("Adding TerminalLayer");
    addDebugLayer("terminal", std::make_unique<client::TerminalLayer>());
}

void Client::run() {
    MLE_I("MLE Client starting main loop...");

    using namespace std::chrono_literals;

    constexpr std::uint32_t MAX_CATCH_UP = 5;
    constexpr auto SLEEP_GUARD = 200'000ns;

    running_sw_.reset();

    simulation_clock_.start(client::SimulationClock::Clock::now());

    if (!next_game_layer_) {
        MLE_W("No initial game layer set! Pushing empty layer.");
        pushGameLayer(std::make_unique<client::Layer>());
    }

    addPerfLayer();
    addTerminalLayer();

    while (!stop_requested_.load(std::memory_order_relaxed)) {
        client_table_["time"] = running_sw_.elapsedSecFloat();

        const auto now = client::SimulationClock::Clock::now();
        simulation_clock_.runDueUpdates(now, MAX_CATCH_UP, [this](const client::UpdateTiming& timing) { update(timing); });

        const auto sleep_time = simulation_clock_.nextScheduledTime() - client::SimulationClock::Clock::now();
        if (sleep_time > SLEEP_GUARD) {
            std::this_thread::sleep_for(sleep_time - SLEEP_GUARD);
        }
    }

    shutdownLayers();
}

void Client::update(const client::UpdateTiming& timing) {
    Profiler::i().collect();
    MLE_PERF_SCOPE("Update");

    checkNextGameLayer();
    Console::i().dispatchChanges();
    Console::i().runCommandLine();
    Jobs::i().runLane(JobLane::MAIN);

    Window::i().poolEvents();
    UserInputManager::i().update();

    {
        MLE_PERF_SCOPE("Game layer");
        game_layer_->update(timing);
    }

    {
        MLE_PERF_SCOPE("Debug layers");
        for (auto& [_, dl] : debug_layers_) {
            dl->update(timing);
        }

        if (!debug_layers_to_remove_.empty()) {
            std::scoped_lock lock(debug_layers_render_mutex_);
            for (const auto& name : debug_layers_to_remove_) {
                auto it = debug_layers_.find(name);
                if (it != debug_layers_.end()) {
                    MLE_I("Removing debug layer '{}'", name);
                    it->second->shutdown();
                    debug_layers_.erase(it);
                }
            }
            debug_layers_to_remove_.clear();
        }
    }

    UserInputManager::i().lateUpdate();
}

void Client::shutdownLayers() {
    MLE_I("Shutting down the layers");
    Renderer::i().stop();

    std::scoped_lock lock(game_layer_render_mutex_, debug_layers_render_mutex_);
    if (game_layer_) {
        game_layer_->shutdown();
        game_layer_.reset();
    }
    next_game_layer_.reset();
    game_layer_table_ = sol::nil;

    for (auto& [_, dl] : debug_layers_) {
        dl->shutdown();
    }
    debug_layers_.clear();
    debug_layers_to_remove_.clear();

    for (auto& cb : shutdown_callbacks_) {
        cb();
    }
    shutdown_callbacks_.clear();
}

void Client::requestStop() {
    MLE_I("Client Stop requested!");
    stop_requested_.store(true, std::memory_order_relaxed);
}

void Client::checkNextGameLayer() {
    if (next_game_layer_) {
        MLE_I("Switching game layer");
        Renderer::i().frameRenderer().pause();
        Renderer::i().commandManager().waitDeviceIdle();

        {
            std::scoped_lock lock(game_layer_render_mutex_);

            if (game_layer_) {
                MLE_I("Shutting down current game layer");
                game_layer_->shutdown();
                game_layer_table_ = sol::nil;
                game_layer_.reset();
            }

            MLE_I("Switching to new game layer");
            game_layer_ = std::move(next_game_layer_);
            game_layer_table_ = lua_.createTable("G");

            auto window_table = lua_.createTable();
            window_table["getCursorPos"] = []() { return UserInputManager::i().getCursorPos().value_or(vec2f{0, 0}); };
            game_layer_table_["window"] = window_table;

            game_layer_->init();
        }

        Renderer::i().frameRenderer().resume();
    }
}

ImageRef Client::render() {
    const auto timing = getRenderTiming();
    ImageRef game_layer_img = nullptr;

    {
        std::scoped_lock lock(game_layer_render_mutex_);
        if (!game_layer_) {
            return nullptr;
        }
        game_layer_img = game_layer_->render(timing);
    }

    if (!game_layer_img) {
        return nullptr;
    }

    if (!debug_layers_.empty()) {
        std::scoped_lock lock(debug_layers_render_mutex_);
        for (auto& [_, dl] : debug_layers_) {
            dl->renderTo(game_layer_img, timing);
        }
    }

    return game_layer_img;
}

void Client::addDebugLayer(const std::string& name, std::unique_ptr<client::Layer> layer) {
    std::scoped_lock lock(debug_layers_render_mutex_);
    auto [it, inserted] = debug_layers_.emplace(name, std::move(layer));
    if (inserted) {
        it->second->init();
    }
};

void Client::removeDebugLayer(const std::string& name) {
    debug_layers_to_remove_.insert(name);
};
}  // namespace mle

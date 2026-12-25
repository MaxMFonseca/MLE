#include "Client.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <thread>

#include "mle/audio/Audio.h"
#include "mle/audio/LuaAudio.h"
#include "mle/core/Console.h"
#include "mle/core/Files.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Mods.h"
#include "mle/core/Profiler.h"
#include "mle/core/Words.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Pipelines.h"
#include "mle/input/Input.h"
#include "mle/input/LuaInput.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/window/Window.h"

namespace mle {
void Client::init() {
    MLE_I("Starting the client");

    lua_.init();

    client_table_ = lua_.createTable();
    client_table_["stop"] = lua_CFunction{[](lua_State* L) -> int {
        if (Lua::of(L).isLoading()) {  // With this in a file of a mod, nobody could start the game any more.
            return luaL_error(L, "a file cannot stop the game while it is loading. For a button, use C.stop without ()");
        }
        Client::i().requestStop();
        return 0;
    }};
    client_table_.raw_set("version", Mods::i().gameVersion());
    lua_.setGlobal("C", client_table_);

    Input::i().setLua(&lua_);
    std::ignore = Input::i().load("mle/input");
    input::addToLua(lua_, client_table_);

    Audio::i().setLua(&lua_);
    audio::addToLua(lua_, client_table_);

    stop_cmd_ = std::make_unique<ConCmd>("stop", "Ends the game", [this](const ConArgs&) { requestStop(); });
    lua_cmd_ = std::make_unique<ConCmd>("lua", "Runs Lua code and prints its value", [this](const ConArgs& args) {
        lua_.clearErrors();  // Otherwise the same mistake gets no answer the second time.
        if (const auto value_r = lua_.run(args.text()); value_r.has_value()) {
            MLE_I("{}", *value_r);
        }
    });
    why_cmd_ = std::make_unique<ConCmd>("why", "Says which files have made a value: why weapon.cinder_bow.damage",
                                        [this](const ConArgs& args) { printHistory(args); });
    ui_.emplace(UI::CI{.lua = &lua_});
}

void Client::printHistory(const ConArgs& args) {
    const auto words = split(args.text(), ' ', false);  // Not args.str(), because a path may have quotes: weapon["my-bow"].damage
    const std::string path{words.empty() ? "" : words[0]};
    const std::string module{words.size() > 1 ? words[1] : Words::DATA_MODULE};
    // Lua would look for a file again and again that C++ has asked for.
    if (const auto file = fmt::format("{}{}", module, Words::LUA); !Files::i().has(file)) {
        MLE_E("{}", Files::i().whyMissing(file));
        return;
    }
    if (!lua_.require(module)) {
        return;
    }
    const auto changes = lua_.history(module, {path})[path];
    for (const auto& change : changes) {
        MLE_I("{}: {}", lua_.whereIs(path, change.file), change.text);
    }
    if (changes.empty()) {
        MLE_I("there is no \"{}\" in {}{}", path, module, Words::LUA);
    }
}

void Client::shutdown() {
    ui_.reset();
    Audio::i().setLua(nullptr);
    Input::i().setLua(nullptr);
    MLE_I("The client ran for {:.1f}s", running_sw_.elapsedSecFloat());
}

void Client::run() {
    using namespace std::chrono_literals;
    using Clock = client::SimulationClock::Clock;

    constexpr u32 MAX_CATCH_UP = 5;
    constexpr auto SLEEP_GUARD = 200'000ns;

    if (!next_game_layer_) {
        MLE_W("The game has no first layer, an empty one is used");
        pushGameLayer(std::make_unique<client::Layer>());
    }

    stop_requested_ = false;
    running_sw_.reset();
    simulation_clock_.start(Clock::now());

    while (!stop_requested_) {
        client_table_.raw_set("time", running_sw_.elapsedSecFloat());  // A script may have changed this table, and none of its code runs here.
        simulation_clock_.runDueUpdates(Clock::now(), MAX_CATCH_UP, [this](const client::UpdateTiming& timing) { update(timing); });

        const auto sleep_time = simulation_clock_.nextScheduledTime() - Clock::now();
        if (sleep_time > SLEEP_GUARD) {
            std::this_thread::sleep_for(sleep_time - SLEEP_GUARD);
        }
    }

    shutdownLayer();
}

void Client::requestStop() {
    MLE_I("The game was asked to stop");
    stop_requested_ = true;
}

void Client::update(const client::UpdateTiming& timing) {
    Profiler::i().collect();
    MLE_PERF_SCOPE("Update");

    if (Gpu::i().lost()) {
        requestStop();  // Nothing can be drawn any more. mle::run() tells the player.
    }
    checkNextGameLayer();
    Console::i().dispatchChanges();
    Console::i().runCommandLine();
    Jobs::i().runLane(JobLane::MAIN);

    Window::i().poll();
    if (Window::i().takeCloseRequest() && game_layer_->mayClose()) {
        requestStop();
    }
    Input::i().begin();
    Input::i().update(timing.fixed_dt);
    {
        MLE_PERF_SCOPE("Game layer");
        game_layer_->update(timing);
    }
    Audio::i().setInBackground(!Window::i().state().focused);
    Audio::i().update(timing.fixed_dt);
    Input::i().end();

    reloadFiles();
    const auto window = Window::i().state();
    UI::i().resize(window.size, window.scale);
    UI::i().update(timing.fixed_dt);
    lua_.collectGarbage(std::chrono::microseconds{gc_budget_us_.get()});
}

void Client::reloadFiles() {
    constexpr f32 START_SECONDS = 10.0F;  // Whatever a mod breaks at the start, it does so before.
    if (running_sw_.elapsedSecFloat() > START_SECONDS) {
        Mods::i().startHasWorked();
    }

    auto files = Files::i().takeChanged();
    if (files.empty()) {
        return;
    }
    Mods::i().check(files);
    Pipelines::i().reload(files);
    // Whoever has read data.lua wants to know that it has run again, although only weapons/bow.lua is new.
    std::ranges::copy(lua_.reload(files), std::back_inserter(files));
    Input::i().reload(files);
    Audio::i().reload(files);
    game_layer_->reload(files);
    UI::i().runAll();
}

void Client::checkNextGameLayer() {
    if (!next_game_layer_) {
        return;
    }
    MLE_I("Switching the game layer");
    if (game_layer_) {
        game_layer_->shutdown();
    }
    game_layer_ = std::move(next_game_layer_);

    game_layer_table_ = lua_.createTable();
    lua_.setGlobal("G", game_layer_table_);

    game_layer_->init();
}

void Client::shutdownLayer() {
    if (game_layer_) {
        game_layer_->shutdown();
        game_layer_.reset();
    }
    next_game_layer_.reset();
    game_layer_table_ = sol::nil;

    for (auto& cb : shutdown_callbacks_) {
        cb();
    }
    shutdown_callbacks_.clear();
}
}  // namespace mle

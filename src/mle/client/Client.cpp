#include "Client.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <chrono>
#include <iterator>

#include "mle/assets/Assets.h"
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
#include "mle/render/Renderer.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/window/Delay.h"
#include "mle/window/LuaWindow.h"
#include "mle/window/Window.h"

namespace mle {
void Client::init() {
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
    window::addToLua(lua_, client_table_);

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
    dropped_track_ = PerfTrack::create(ThreadRole::OTHER, "game clock");
    beginLayer();  // The first loading screen starts before the first layer.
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
    layers_.end();
    // Their jobs may use every service until here, and the packets what the layers own.
    Jobs::i().stop();
    Renderer::i().stop();
    layers_.clear();

    ui_.reset();
    Audio::i().setLua(nullptr);
    Input::i().setLua(nullptr);
}

void Client::requestStop() {
    if (!stop_requested_.exchange(true)) {
        MLE_I("The game was asked to stop");
    }
}

void Client::run() {
    while (!stop_requested_) {
        const auto start = Clock::now();
        turn(start);
        wait(start);
    }
    stop_requested_ = false;
}

void Client::turn(Clock::time_point now) {
    MLE_ASSERT_THREAD(MAIN);
    constexpr f32 LONGEST = 0.25F;
    using Seconds = std::chrono::duration<f32>;

    Profiler::i().collect();
    MLE_PERF_SCOPE("Update");
    const f32 dt = last_turn_ ? std::clamp(Seconds{now - *last_turn_}.count(), 0.0F, LONGEST) : GameClock::STEP_SECONDS;
    last_turn_ = now;
    first_turn_ = first_turn_.value_or(now);
    running_time_ = now - *first_turn_;
    client_table_.raw_set("time", std::chrono::duration<f64>{running_time_}.count());  // A script may have changed this table, and none of its code runs here.
    if (const i64 dropped = clock_.advance(now); dropped > 0) {
        dropped_track_->begin(MLE_PERF_ID("Dropped steps"), now - dropped * std::chrono::nanoseconds{1s} / GameClock::STEPS_PER_SECOND);
        dropped_track_->end(now);
    }

    if (Gpu::i().lost()) {
        requestStop();  // Nothing can be drawn any more. mle::run() tells the player.
    }
    handleEvents();
    Assets::i().beginFrame();
    Jobs::i().runLane(JobLane::MAIN);
    Console::i().dispatchChanges();
    Console::i().runCommandLine();
    reloadFiles();

    simulate(dt);
    {
        MLE_PERF_SCOPE("Layer.Update");
        layers_.update({.dt = dt});
    }
    const auto window = Renderer::i().window();
    UI::i().resize(window.size, window.scale);
    UI::i().update(dt);
    Audio::i().update(dt);
    draw();
    {
        MLE_PERF_SCOPE("Layer.Change");
        layers_.change(Renderer::i().current());
    }
    if (!error().empty()) {
        requestStop();
    }
    lua_.collectGarbage(std::chrono::microseconds{gc_budget_us_.get()});
}

/// What the terminal and the UI leave becomes actions in simulate().
void Client::handleEvents() {
    if (Window::running()) {
        SDL_PumpEvents();
        if (SDL_Event first; SDL_PeepEvents(&first, 1, SDL_PEEKEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP) == 1) {
            const auto age = as<i64>(SDL_GetTicksNS()) - as<i64>(first.common.timestamp);  // Some systems are a moment ahead.
            input_ = input_.value_or(Clock::now() - std::chrono::nanoseconds{std::max<i64>(age, 0)});
        }
        Window::i().poll();
        if (Window::i().takeCloseRequest() && layers_.mayClose()) {
            requestStop();
        }
        Audio::i().setInBackground(!Window::i().state().focused);
    }
    Input::i().begin();
    UI::i().handle(Input::i().events());
}

void Client::simulate(f32 dt) {
    clock_.hold(layers_.pauseGame());
    // A step always has its own Input::update(), or a recording would not fit. While the game stands still, menus need one too.
    u32 steps = 0;
    // A replay has the events of one step in each turn. And what a step has asked for comes before the next one, or it would come later than in a replay.
    while (!(steps > 0 && (Input::i().replaying() || layers_.changing())) && clock_.next()) {
        MLE_PERF_SCOPE("Layer.Simulate");
        Renderer::i().packet().time = clock_.time();
        Input::i().update(GameClock::STEP_SECONDS);
        layers_.simulate();
        ++steps;
    }
    if (steps == 0 && clock_.stands()) {
        Input::i().update(dt);
    }
    if (input_ && (steps > 0 || clock_.stands())) {
        Renderer::i().addInput(*input_);
        input_.reset();
    }
    Input::i().end();
}

void Client::draw() {
    MLE_PERF_SCOPE("Layer.Draw");
    auto& packet = Renderer::i().packet();
    packet.time = clock_.time();
    packet.window = Renderer::i().window();
    layers_.draw(packet);
    UI::i().draw(packet);
    Renderer::i().publish();
}

Client::NextTurn Client::nextTurn(Clock::time_point start, bool moving, f32 refresh_rate, std::optional<Clock::time_point> next_step) {
    constexpr f32 SLOWEST = 60.0F;
    constexpr f32 FASTEST = 240.0F;
    const auto length = [](f32 rate) { return std::chrono::nanoseconds{as<i64>(1e9F / rate)}; };
    const auto picture = start + length(std::clamp(refresh_rate, SLOWEST, FASTEST));

    auto latest = moving ? picture : start + length(SLOWEST);
    latest = std::min(latest, next_step.value_or(latest));  // A step that comes late is seen, because everything that moves is uneven then.
    return {.earliest = std::min(latest, picture), .latest = latest};
}

void Client::wait(Clock::time_point start) {
    const auto [earliest, latest] =
        nextTurn(start, layers_.moving() || UI::i().moving(), Window::running() ? Window::i().state().refresh_rate : 0.0F, clock_.nextStep());
    delayUntil(earliest);
    // This one only knows milliseconds, and it can be late by one.
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(latest - Clock::now()).count() - 1;
    if (ms > 0 && Window::running() && SDL_WaitEventTimeout(nullptr, as<i32>(ms))) {
        return;
    }
    delayUntil(latest);
}

void Client::reloadFiles() {
    constexpr auto START = 10s;  // Whatever a mod breaks at the start, it does so before.
    if (!first_layer_ && layers_.any()) {
        first_layer_ = running_time_;
    }
    if (first_layer_ && running_time_ - *first_layer_ > START) {
        Mods::i().startHasWorked();
    }

    auto files = Files::i().takeChanged();
    if (files.empty()) {
        return;
    }
    Mods::i().check(files);
    Pipelines::i().reload(files);
    Assets::i().reload(files);
    // Whoever has read data.lua wants to know that it has run again, although only weapons/bow.lua is new.
    std::ranges::copy(lua_.reload(files), std::back_inserter(files));
    Input::i().reload(files);
    Audio::i().reload(files);
    layers_.reload(files);
    UI::i().runAll();
}

void Client::beginLayer() {
    clock_.restart();
    last_turn_.reset();
    game_layer_table_ = lua_.createTable();
    lua_.setGlobal("G", game_layer_table_);
}
}  // namespace mle

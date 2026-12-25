#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "../lua/LuaTest.h"
#include "SourceOf.h"
#include "mle/core/Console.h"
#include "mle/core/Threads.h"
#include "mle/input/Input.h"

using input::Context;
using input::ContextHnd;
using input::Event;
using input::EventType;
using input::KeyModFlagBits;
using input::KeyModFlags;
using input::Source;

/// An Input whose actions are in a Lua file of the test. The test is the player.
class ActionsTest : public LuaTest {
  protected:
    static constexpr f32 DT = 1.0F / 60.0F;

    static void SetUpTestSuite() { threads::setCurrent(ThreadRole::MAIN, "main"); }
    void SetUp() override {
        LuaTest::SetUp();
        Input::i().setLua(&lua_);
    }
    void TearDown() override {
        input_.reset();
        Console::i().reset();  // After its last CVar, because the console remembers what was changed.
    }

    /// Loads one more file: load("return { game = { dash = 'space' } }"). The first one is input_1.lua.
    void load(std::string_view code, Result expected = Result::OK) {
        const auto module = fmt::format("input_{}", ++files_);
        write(module, code);
        EXPECT_EQ(Input::i().load(module), expected) << code;
    }

    static void push(EventType type, std::string_view source, KeyModFlags mods = {}) {
        Input::i().push({.type = type, .mods = mods, .source = sourceOf(source)});
    }
    /// Modifiers count when the event is one of a key.
    static void press(std::string_view source, KeyModFlags mods = {}) { push(EventType::PRESS, source, mods); }
    static void release(std::string_view source, KeyModFlags mods = {}) { push(EventType::RELEASE, source, mods); }
    static void tap(std::string_view source, KeyModFlags mods = {}) {
        press(source, mods);
        release(source, mods);
    }
    static void axis(std::string_view source, vec2f value) { Input::i().push({.type = EventType::AXIS, .source = sourceOf(source), .value = value}); }
    static void loseFocus() { Input::i().push({.type = EventType::RELEASE}); }

    static void update(f32 dt = DT) {
        Input::i().begin();
        Input::i().update(dt);
    }
    /// The same, but somebody takes all events first.
    static void updateConsumed() {
        Input::i().begin();
        for (Event& event : Input::i().events()) {
            event.consumed = true;
        }
        Input::i().update(DT);
    }

    /// A + for each press, a - for each release, and a = when it is down: a tap is "+-", and "=" is held since earlier.
    static std::string of(std::string_view name) {
        const auto& action = Input::i().action(name);
        return std::string(action.presses, '+') + std::string(action.releases, '-') + (action.down ? "=" : "");
    }
    static f32 value(std::string_view name) { return Input::i().action(name).value; }
    static vec2f axis(std::string_view name) { return Input::i().action(name).axis; }

    std::optional<ServiceScope<Input>> input_{std::in_place};

  private:
    int files_ = 0;
};

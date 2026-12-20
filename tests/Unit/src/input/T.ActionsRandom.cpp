#include <algorithm>
#include <array>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ActionsTest.h"

using input::ActionType;

namespace {
struct Definition {
    std::string_view name;
    ActionType type;
    std::string_view text;
};
/// Actions whose bindings get into each other's way.
constexpr std::array DEFINITIONS = {
    Definition{"engine.terminal", ActionType::BUTTON, "ctrl+space"},
    Definition{"game.move", ActionType::AXIS2, "w a s d, pad:lstick"},
    Definition{"game.look", ActionType::AXIS2, "mouse"},
    Definition{"game.turn", ActionType::AXIS, "a d, shift+wheel, pad:lt pad:rt"},
    Definition{"game.dash", ActionType::BUTTON, "space, pad:a, ctrl+w"},
    Definition{"game.crouch", ActionType::BUTTON, "s"},
    Definition{"game.fire", ActionType::BUTTON, "mouse_left, pad:rt"},
    Definition{"game.next", ActionType::BUTTON, "wheel_up"},
    Definition{"hud.use", ActionType::BUTTON, "space, w"},
    Definition{"hud.scroll", ActionType::AXIS, "wheel"},
    Definition{"hud.chat", ActionType::BUTTON, "shift+space, mouse_left"},
    Definition{"menu.up", ActionType::BUTTON, "w, pad:lstick_up"},
    Definition{"menu.down", ActionType::BUTTON, "s, wheel_down"},
    Definition{"menu.pick", ActionType::BUTTON, "ctrl+a, a, pad:a"},
    Definition{"menu.look", ActionType::AXIS2, "pad:lstick, w a s d"},
};
std::string_view contextOf(std::string_view action) {
    return action.substr(0, action.find('.'));
}

std::string luaFile() {
    std::map<std::string_view, std::string> contexts;
    for (const auto& [name, type, text] : DEFINITIONS) {
        const auto key = std::array{"[1]", "axis", "axis2"}.at(as<usize>(type));
        contexts[contextOf(name)] += fmt::format("{} = {{ {} = \"{}\" }}, ", name.substr(name.find('.') + 1), key, text);
    }
    std::string ret = "return {\n";
    for (const auto& [context, actions] : contexts) {
        ret += fmt::format("    {} = {{ {} }},\n", context, actions);
    }
    return ret + "}\n";
}

class ActionsRandomTest : public ActionsTest {
  protected:
    void SetUp() override {
        ActionsTest::SetUp();
        load(luaFile());
    }

    i32 random(i32 min, i32 max) { return std::uniform_int_distribution{min, max}(rng_); }
    template <typename T, usize N>
    T pick(const std::array<T, N>& from) {
        return from.at(as<usize>(random(0, N - 1)));
    }

    /// Something that the player can do now.
    Event randomEvent() {
        const auto far = [this](i32 min, i32 max) { return as<f32>(random(min, max)) / 10.0F; };  // Never quite to the end, so no two are equally strong.
        switch (random(0, 11)) {
            case 0:
                fingers_.clear();
                return {.type = EventType::RELEASE};  // The window has lost the focus.
            case 1:
                return {.type = EventType::AXIS, .source = Source::PAD_LSTICK, .value = {far(-6, 6), far(-6, 6)}};
            case 2:
                return {.type = EventType::AXIS, .source = pick(std::array{Source::PAD_LT, Source::PAD_RT}), .value = {far(0, 9), 0.0F}};
            case 3:
                return {.type = EventType::AXIS, .source = Source::WHEEL, .value = {pick(std::array{1.0F, -1.0F, 2.0F}), 0.0F}};
            case 4:
                return {.type = EventType::CURSOR, .inside = true, .source = Source::MOUSE, .value = {as<f32>(random(-3, 3)), as<f32>(random(-3, 3))}};
            default:
                break;
        }
        const auto name = pick(std::array<std::string_view, 9>{"w", "a", "s", "d", "space", "mouse_left", "pad:a", "left_ctrl", "left_shift"});
        const bool down = fingers_.insert(name).second;
        if (!down) {
            fingers_.erase(name);
        }
        Event ret{.type = down ? EventType::PRESS : EventType::RELEASE, .source = sourceOf(name)};
        ret.mods.set(KeyModFlagBits::CTRL, fingers_.contains("left_ctrl"));
        ret.mods.set(KeyModFlagBits::SHIFT, fingers_.contains("left_shift"));
        return ret;
    }

    std::mt19937 rng_{11};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.

  private:
    std::set<std::string_view> fingers_;
};
}  // namespace

TEST_F(ActionsRandomTest, ItDoesNotMatterHowTheEventsAreSplitIntoUpdates) {
    std::vector<Event> events(300);
    std::ranges::generate(events, [this] { return randomEvent(); });
    const auto game = Input::i().pushContext("game");
    const auto hud = Input::i().pushContext("hud");

    std::map<std::string_view, std::pair<u32, u32>> first;
    for (int split = 0; split < 100; ++split) {
        loseFocus();
        for (const auto stick : {"pad:lstick", "pad:lt", "pad:rt"}) {
            axis(stick, vec2f{});  // From the round before
        }
        update();
        update();
        std::map<std::string_view, std::pair<u32, u32>> counts;
        const auto count = [&] {
            update();
            for (const auto& [name, type, text] : DEFINITIONS) {
                counts[name].first += Input::i().action(name).presses;
                counts[name].second += Input::i().action(name).releases;
            }
        };
        const i32 longest = random(1, 60);
        for (i32 left = 0; const Event& event : events) {
            if (left-- == 0) {
                count();
                left = random(0, longest);
            }
            if (random(0, 9) == 0) {
                Input::i().begin();  // A turn without an update
            }
            Input::i().push(event);
        }
        count();
        if (split == 0) {
            first = counts;
            EXPECT_GT(first["game.crouch"].first, 10U);
        }
        ASSERT_EQ(counts, first) << split;
    }
}

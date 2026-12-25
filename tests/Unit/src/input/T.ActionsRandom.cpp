#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <random>
#include <ranges>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ActionsTest.h"

using input::ActionType;
using input::Binding;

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
/// What the player changes them to: buttons, axes and pairs of axes.
constexpr std::array<std::array<std::string_view, 8>, 3> OTHERS = {{
    {"space", "w, s", "ctrl+w, shift+w, w", "none", "pad:a, pad:lstick_down", "mouse_left, shift+mouse_left", "wheel_up, wheel_down", "pad:lt, left_shift"},
    {"a d", "wheel", "pad:lt", "none", "ctrl+pad:lt pad:rt, w s", "shift+a d, wheel", "pad:rt, pad:lt pad:rt", "wheel, a d"},
    {"w a s d", "pad:lstick", "none", "mouse", "pad:lstick_up a pad:lstick_down d", "ctrl+w a s d, pad:lstick", "shift+pad:lstick, mouse, w a s d", "s d w a"},
}};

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

/// The rules once more, as slow and simple as possible: a list of all that is held or moves, and everything else is looked up in it.
class Model final {
  public:
    struct Action {
        ActionType type{};
        std::vector<Binding> bindings;
        u32 presses = 0;
        u32 releases = 0;
        bool down = false;
        vec2f value{};
        bool lost = false;  // Its context or its binding, while it was down
    };
    std::map<std::string_view, Action> actions;
    std::vector<std::pair<std::string_view, Context>> stack;  // The last one is on top.

    Model() {
        for (const auto& [name, type, text] : DEFINITIONS) {
            actions[name] = {.type = type, .bindings = input::parseBindings(text, type).value()};
        }
    }

    void rebind(std::string_view name, std::string_view text) {
        Action& action = actions.at(name);
        action.bindings = input::parseBindings(text, action.type).value();
        letGo(name);
    }
    /// After the stack is another one
    void contextsChanged() {
        for (const auto& [name, _] : actions) {
            if (layerOf(contextOf(name)) == 0) {
                letGo(name);
            }
        }
    }

    void begin() {
        moved_.clear();
        for (auto& [_, a] : actions) {
            a.presses = 0;
            a.releases = std::exchange(a.lost, false) ? 1 : 0;
        }
    }

    void take(const Event& event) {
        mods_ = event.mods;
        if (event.type == EventType::PRESS) {
            press(event.source, event.consumed);
        } else if (event.type == EventType::RELEASE) {
            release(event.source);
        } else if (event.type == EventType::TEXT) {
            // The test writes this before and after the window loses the focus. What was pushed then has to go back before it counts again.
            at_loss_.insert(pushed_.begin(), pushed_.end());
            stuck_.insert(at_loss_.begin(), at_loss_.end());
            at_loss_ = event.text == "before" ? stuck_ : std::set<Source>{};
        } else if (event.type == EventType::CURSOR) {
            turn({.source = Source::MOUSE, .mods = mods_, .amount = {event.value.x, -event.value.y}}, event.consumed);
        } else if (event.source == Source::WHEEL) {
            turn({.source = Source::WHEEL, .mods = mods_, .amount = event.value}, event.consumed);
            for (i32 i = as<i32>(std::abs(event.value.x)); i > 0; --i) {
                const Source button = event.value.x > 0.0F ? Source::WHEEL_UP : Source::WHEEL_DOWN;
                press(button, event.consumed);
                release(button);
            }
        } else {
            positions_[event.source] = event.consumed ? vec2f{} : event.value;
            for (const auto& [stick, button, towards] : std::initializer_list<std::tuple<Source, Source, vec2f>>{
                     {Source::PAD_LSTICK, Source::PAD_LSTICK_UP, {0, 1}},
                     {Source::PAD_LSTICK, Source::PAD_LSTICK_DOWN, {0, -1}},
                     {Source::PAD_LSTICK, Source::PAD_LSTICK_LEFT, {-1, 0}},
                     {Source::PAD_LSTICK, Source::PAD_LSTICK_RIGHT, {1, 0}},
                     {Source::PAD_LT, Source::PAD_LT, {1, 0}},
                     {Source::PAD_RT, Source::PAD_RT, {1, 0}},
                 }) {
                const f32 amount = stick == event.source ? glm::dot(event.value, towards) : 0.45F;
                if (amount > 0.5F && !stuck_.contains(button) && pushed_.insert(button).second) {
                    press(button, event.consumed);
                } else if (amount < 0.4F) {
                    stuck_.erase(button);
                    if (pushed_.erase(button) > 0) {
                        release(button);
                    }
                }
            }
        }
    }

    void end() {
        for (const auto& [source, amount] : positions_) {
            moved_.push_back({.source = source, .mods = mods_, .amount = amount});
        }
        // An axis gets what is held now, but a button keeps what it has.
        for (Finger& f : moved_) {
            const auto it = std::ranges::find_if(fingers_, [&f](const Finger& other) { return other.source == f.source && !other.pressed.empty(); });
            f.group = it != fingers_.end() ? it->group : winner(f.source, f.mods);
        }
        for (Finger& f : fingers_) {
            f.group = f.pressed.empty() ? winner(f.source, f.mods) : f.group;
        }
        for (auto& [name, a] : actions) {
            a.value = vec2f{a.type == ActionType::BUTTON && a.down ? 1.0F : 0.0F, 0.0F};
            for (const Binding& b : a.type == ActionType::BUTTON ? std::vector<Binding>{} : a.bindings) {
                vec2f sum{};
                for (const Finger& f : fingers_) {
                    sum += !input::hasPosition(f.source) && isFor(name, b, f) ? directionOf(a.type, b, f.source) : vec2f{};
                }
                for (const Finger& f : moved_) {
                    sum += isFor(name, b, f) ? amountOf(a.type, b, f) : vec2f{};
                }
                const f32 length = glm::length(sum);
                const bool has_end = b.sources[0] != Source::WHEEL && b.sources[0] != Source::MOUSE;
                sum = has_end && length > 1.0F ? sum / length : sum;
                a.value = glm::length(sum) > glm::length(a.value) ? sum : a.value;
            }
        }
    }

  private:
    using Group = std::pair<std::string_view, int>;  // Context and number of modifiers
    struct Finger {
        Source source;
        KeyModFlags mods;
        vec2f amount{};
        Group group{};                         // Who has it
        std::set<std::string_view> pressed{};  // Buttons that have it since it went down
    };

    /// Higher is further up. 0 is not active.
    [[nodiscard]] usize layerOf(std::string_view context) const {
        const auto above = std::ranges::find(stack | std::views::reverse, context, &std::pair<std::string_view, Context>::first).base();
        const bool is_covered = std::any_of(above, stack.end(), [](const auto& item) { return item.second == Context::EXCLUSIVE; });
        return context == "engine" ? 100 : is_covered ? 0 : as<usize>(above - stack.begin());
    }

    [[nodiscard]] Group winner(Source source, KeyModFlags mods) const {
        std::pair<usize, int> best{};
        Group ret;
        for (const auto& [name, a] : actions) {
            for (const Binding& b : a.bindings) {
                const std::pair score{layerOf(contextOf(name)), std::popcount(b.mods.get()) + 1};
                if (score.first > 0 && b.uses(source) && mods.all(b.mods) && score > best) {
                    best = score;
                    ret = {contextOf(name), score.second - 1};
                }
            }
        }
        return ret;
    }

    static bool isFor(std::string_view name, const Binding& b, const Finger& f) {
        return f.group == Group{contextOf(name), std::popcount(b.mods.get())} && f.mods.all(b.mods) && std::ranges::contains(b.sources, f.source);
    }

    static vec2f directionOf(ActionType type, const Binding& b, Source source) {
        const auto place = as<usize>(std::ranges::find(b.sources, source) - b.sources.begin());
        return type == ActionType::AXIS2 ? std::array{vec2f{0, 1}, vec2f{-1, 0}, vec2f{0, -1}, vec2f{1, 0}}.at(place) : vec2f{place == 0 ? -1 : 1, 0};
    }
    static vec2f amountOf(ActionType type, const Binding& b, const Finger& f) {
        const f32 length = glm::length(f.amount);
        const vec2f v = !input::hasPosition(f.source) ? f.amount : length <= 0.2F ? vec2f{} : f.amount / length * (length - 0.2F) / 0.8F;
        return b.sources[1] == Source::NONE ? v : v.x * directionOf(type, b, f.source);
    }

    void press(Source source, bool consumed) {
        if (consumed) {
            return;
        }
        Finger finger{.source = source, .mods = mods_, .group = winner(source, mods_)};
        for (const auto& [name, a] : actions) {
            if (a.type == ActionType::BUTTON && std::ranges::any_of(a.bindings, [&](const Binding& b) { return isFor(name, b, finger); })) {
                finger.pressed.insert(name);
            }
        }
        fingers_.push_back(std::move(finger));
        count();
    }
    void release(Source source) {
        std::erase_if(fingers_, [source](const Finger& f) { return f.source == source; });
        count();
    }
    void turn(Finger finger, bool consumed) {
        if (!consumed) {
            moved_.push_back(std::move(finger));
        }
    }
    void letGo(std::string_view name) {
        Action& a = actions.at(name);
        a.lost = std::exchange(a.down, false) || a.lost;
        for (Finger& f : fingers_) {
            f.pressed.erase(name);
        }
    }
    [[nodiscard]] bool isPressed(std::string_view name) const {
        return std::ranges::any_of(fingers_, [name](const Finger& f) { return f.pressed.contains(name); });
    }
    void count() {
        for (auto& [name, a] : actions) {
            const bool down = isPressed(name);
            a.presses += down && !a.down ? 1 : 0;
            a.releases += a.down && !down ? 1 : 0;
            a.down = down;
        }
    }

  private:
    std::vector<Finger> fingers_;
    std::vector<Finger> moved_;          // In this update
    std::map<Source, vec2f> positions_;  // Of sticks and triggers
    std::set<Source> pushed_;            // Directions of sticks, and triggers
    std::set<Source> stuck_;             // Those that do not count, because they were pushed when the focus was lost
    std::set<Source> at_loss_;
    KeyModFlags mods_;
};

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

TEST_F(ActionsRandomTest, TheRulesHoldForAnyInput) {
    Model model;
    std::vector<ContextHnd> contexts;
    std::map<std::string_view, u32> presses;
    std::map<std::string_view, u32> releases;

    for (int i = 0; i < 4'200; ++i) {  // More than 10,000 events
        SCOPED_TRACE(i);
        // The game
        if (random(0, 7) == 0 && contexts.size() < 5) {
            const auto name = pick(std::array<std::string_view, 4>{"game", "game", "hud", "menu"});
            const auto kind = random(0, 2) == 0 ? Context::EXCLUSIVE : Context::SHARED;
            contexts.push_back(Input::i().pushContext(name, kind));
            model.stack.emplace_back(name, kind);
            model.contextsChanged();
        } else if (random(0, 7) == 0 && !contexts.empty()) {
            const auto n = random(0, as<i32>(contexts.size()) - 1);
            contexts.erase(contexts.begin() + n);
            model.stack.erase(model.stack.begin() + n);
            model.contextsChanged();
        } else if (random(0, 20) == 0) {
            const Definition& def = pick(DEFINITIONS);
            const auto text = pick(OTHERS.at(as<usize>(def.type)));
            ASSERT_EQ(Console::i().run(fmt::format("input.{} {}", def.name, text)), Result::OK);
            model.rebind(def.name, text);
        }
        for (const auto& [name, action] : model.actions) {
            ASSERT_EQ(Input::i().action(name).down, action.down) << name;
        }

        // The player
        for (i32 n = random(0, 5); n > 0; --n) {
            const Event event = randomEvent();
            const bool loses_focus = event.source == Source::NONE;
            for (const Event& e : {Event{.type = EventType::TEXT, .text = "before"}, event, Event{.type = EventType::TEXT, .text = "after"}}) {
                if (loses_focus || e.type != EventType::TEXT) {
                    Input::i().push(e);
                }
            }
        }
        Input::i().begin();
        model.begin();
        for (Event& event : Input::i().events()) {
            event.consumed = random(0, 7) == 0;
            model.take(event);
        }
        model.end();
        Input::i().update(DT);

        for (const auto& [name, expected] : model.actions) {
            const auto& action = Input::i().action(name);
            const vec2f value = expected.type == ActionType::AXIS2 ? action.axis : vec2f{action.value, 0.0F};
            ASSERT_EQ(action.presses, expected.presses) << name;
            ASSERT_EQ(action.releases, expected.releases) << name;
            ASSERT_EQ(action.down, expected.down) << name;
            ASSERT_LT(glm::distance(value, expected.value), 0.0001F) << fmt::format("{}: {} and not {}", name, value, expected.value);
            presses[name] += action.presses;
            releases[name] += action.releases;
            ASSERT_EQ(presses[name], releases[name] + (action.down ? 1 : 0)) << name;
        }
    }
    // It was worth something.
    for (const auto& [name, action] : model.actions) {
        EXPECT_TRUE(action.type != ActionType::BUTTON || presses[name] > 50) << name << " " << presses[name];
    }
}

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

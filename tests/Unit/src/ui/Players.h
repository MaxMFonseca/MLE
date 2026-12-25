#pragma once

#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/ui/Pointing.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

/// A screen of the game, and what is clicked before anything else
struct Page {
    std::string_view module;
    const char* data = "";    // Of the folder data
    const char* clicks = "";  // Elements, one after the other
};
constexpr auto PAGES = std::to_array<Page>({
    {.module = "ui/main_menu"},
    {.module = "ui/main_menu", .clicks = "settings"},
    {.module = "ui/main_menu", .clicks = "settings controls"},
    {.module = "ui/game/hud", .data = "hud"},
    {.module = "ui/game/skill_choice", .data = "choice"},
    {.module = "test/dialogue"},
    {.module = "test/character", .data = "character"},
    {.module = "test/relics", .data = "relics"},
    {.module = "test/relics", .data = "relics", .clicks = "!g1"},  // With the right button
    {.module = "test/tree", .data = "tree"},
    {.module = "test/collection", .data = "collection"},
    {.module = "test/players"},
});

constexpr std::string_view LARGEST = "test/tree";

/// Players who press anything with everything they have, and rules that hold whatever they do.
class PlayersTest : public GameUITest {
  protected:
    void SetUp() override {
        GameUITest::SetUp();
        // Everything at once: handlers of all kinds that count, and data that they change
        write("test/players.lua", R"(local function add(name, n) return function() live[name] = live[name] + (n or 1) end end
local row = ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ open = false }
	return {
		name = "row " .. o.item.id, width = 200, height = 40, dir = "row", exit = { opacity = 0, time = 0.1 }, glide = 0.1, transition = 0.05, hover = { border = 1 },
		on_hover = function(inside) live.hovers = live.hovers + (inside and 1 or -1) end, on_click = function() self.open = not self.open end,
		on_right_click = function() live.items = table.where(live.items, function(item) return item.id ~= o.item.id end) end,
		tooltip = function() return { text = o.item.id .. " " .. live.count } end,
		{ width = 30, height = 30, on_slide = function(part, done) live.slides = live.slides + (done and 0 or 1) if done then live.dones = live.dones + 1 end end },
		self.open and { at = "below", width = 100, height = 50, modal = true, on_outside = function() self.open = false end, on_back = function() self.open = false end,
			{ width = 50, height = 20, on_click = function() self.open = false live.items = { o.item } end } },
	}
end)
return ui.component(function()
	local drag = live.drag
	return {
		modal = live.modal and "black/50", width = 900, height = 600, dir = "row", gap = 10, on_back = function() live.modal = not live.modal end, on_action = { ["ui.sort"] = add("count") },
		{ name = "list", width = 220, height = 300, scroll = "y", ui.each(live.items, row) },
		{ name = "places", columns = 3, width = 200, on_drop = function(item, place) live.place = place end, accepts = function(item, place) return place ~= 5 end,
			ui.each({ 1, 2, 3, 4, 5, 6 }, function(i) return { width = 50, height = 50, drop = i, background = drag and drag.over == i and "red500",
				live.place == i and { at = "fill", drag = "thing", on_right_click = add("count") } } end) },
		{ width = 200, height = 300, gap = 5,
			{ name = "field", width = "rest", height = 30, field = live.text, max_lines = live.count % 3 + 1, on_change = function(text) if #text < 30 then live.text = text end end },
			{ name = "more", width = 100, height = 30, text = "more", on_click = function()
				local items = { { id = live.count } } for i, item in ipairs(live.items) do items[i + 1] = item end
				live.count = live.count + 1 live.items = #items < 12 and items or {}
			end },
			{ name = "map", width = "rest", height = "rest", scroll = "free", zoom = { 0.5, 2 }, ui.each({ 1, 2, 3 }, function(i) return { at = { i * 100, i * 70 }, width = 60, height = 60, on_click = add("count"), view = "some" } end) },
			live.count % 4 == 0 and { name = "typed", text = "some letters", typed = 50, on_typed = add("typed"), loop = { opacity = 0 } },
		},
	}
end)
)");
        write("input.lua",
              "return { game = { dash = \"space, pad:a\", shoot = \"mouse_left, pad:rt\", skill_1 = \"q, pad:x\", skill_2 = \"e, pad:y\", use = \"f, pad:b\" "
              "}, ui = { sort = \"r, pad:l3\" } }");
    }

    void open(const Page& page) {
        startGame();
        game_ = Input::i().pushContext("game");
        eval(
            "live.hovers = 0 live.slides = 0 live.dones = 0 live.count = 0 live.items = { { id = \"a\" }, { id = \"b\" } } live.place = 1 live.text = \"\" "
            "live.modal = true live.typed = 0");
        data(page.data);
        test_->open(std::string{page.module});
        for (const auto click : split(page.clicks, ' ', false)) {
            click.starts_with('!') ? test_->rightClick(click.substr(1)) : test_->click(click);
        }
        test_->wait(0.5F);
        EXPECT_EQ(messages(), "");
    }
    void TearDown() override {
        game_.reset();
        GameUITest::TearDown();
    }

    /// Something that a player does, and a turn of the main loop
    void doSomething() {
        const auto one = [&](auto... list) { return std::array{list...}[random_() % sizeof...(list)]; };
        const auto number = [&](f32 from, f32 to) { return std::uniform_real_distribution<f32>{from, to}(random_); };
        const auto tap = [&](std::string_view key) {
            const auto source = input::sourceFrom(key).value_or(input::Source::NONE);
            const auto held = std::ranges::find(held_, source);
            if (held != held_.end() || random_() % 2 == 0) {  // Lets it go, now or later
                if (held == held_.end()) {
                    push({.type = input::EventType::PRESS, .source = source, .value = {1.0F, 0.0F}});
                } else {
                    held_.erase(held);
                }
                push({.type = input::EventType::RELEASE, .source = source});
            } else {
                push({.type = input::EventType::PRESS, .source = source, .value = {one(1.0F, 2.0F), 0.0F}});
                held_.push_back(source);
            }
        };
        switch (random_() % 12) {
            case 0:
            case 1:
            case 2: {
                vec2f place{number(-50.0F, UI::i().screen().x + 50.0F), number(-50.0F, UI::i().screen().y + 50.0F)};
                if (const u32 n = random_() % UI::i().tree_.size(); random_() % 4 != 0) {
                    place = UI::i().tree_[n].box.middle() + vec2f{number(-10.0F, 10.0F), number(-10.0F, 10.0F)};
                }
                place *= UI::i().pixels();
                push({.type = input::EventType::CURSOR,
                      .inside = random_() % 20 != 0,
                      .source = input::Source::MOUSE,
                      .cursor = place,
                      .value = place - Input::i().cursor().pos});
                break;
            }
            case 3:
            case 4:
                tap("mouse_left");
                break;
            case 5:
                tap(one("mouse_right", "mouse_middle"));
                break;
            case 6:
                push({.type = input::EventType::AXIS,
                      .source = one(input::Source::WHEEL, input::Source::WHEEL_X),
                      .value = {one(-1.0F, 1.0F, 0.3F, -7.0F), 0.0F}});
                break;
            case 7:
            case 8:
                tap(one("pad:up", "pad:down", "pad:left", "pad:right", "up", "down", "left", "right"));
                break;
            case 9:
                tap(one("pad:a", "pad:b", "pad:x", "pad:lb", "pad:rb", "pad:l3", "enter", "escape", "page_up", "page_down", "tab", "i"));
                break;
            case 10:
                push({.type = input::EventType::AXIS,
                      .source = one(input::Source::PAD_RSTICK, input::Source::PAD_LSTICK),
                      .value = {number(-1.0F, 1.0F), one(0.0F, 1.0F, -1.0F)}});
                push({.type = input::EventType::AXIS, .source = one(input::Source::PAD_LT, input::Source::PAD_RT), .value = {one(0.0F, 1.0F), 0.0F}});
                break;
            default:
                if (random_() % 5 == 0) {
                    push({.type = input::EventType::RELEASE});
                    held_.clear();
                } else {
                    push({.type = input::EventType::TEXT, .text = one("a", "b", "é", " ")});
                }
        }
        if (random_() % 3 != 0) {
            turn(one(0.001F, 1.0F / 240.0F, 1.0F / 60.0F, 1.0F / 60.0F, 0.1F, 0.5F));
        }
    }

    /// What is always true after a turn
    void check() {
        const auto& ui = UI::i();
        const auto& pointing = *ui.pointing_;
        const u32 top = pointing.modal();
        const ui::Id pointed = pointing.pointed();
        const bool is_dragging = pointing.dragging_.isActive();
        if (ui.tree_.needsPainting() && !ui.stage_.isMoving()) {
            return;  // A handler has just changed something.
        }
        if (pointing.uses_keys_ && top != ui::NONE && !is_dragging) {
            const bool has_control = pointing.directions_.firstIn(top) != ui::NONE;
            ASSERT_EQ(ui.tree_.has(pointed), has_control) << "something is always chosen";
        }
        if (ui.tree_.has(pointed) && top != ui::NONE) {
            ASSERT_TRUE(ui.tree_.isInside(pointed.node, top)) << "only what is in the newest page gets input";
        }
        ASSERT_EQ(top != ui::NONE, pointing.context_.has_value()) << "the keys belong to the UI exactly as long as something modal is open";
        if (top != ui::NONE) {
            ASSERT_FALSE(Input::i().action("game.dash").pressed() || Input::i().action("game.shoot").pressed());
        }
        ASSERT_EQ(eval("live.drag ~= false"), is_dragging ? "true" : "false");
    }

    /// Lets everything go, and looks whether something is left.
    void end() {
        push({.type = input::EventType::RELEASE});
        for (const auto source : {input::Source::PAD_LT, input::Source::PAD_RT, input::Source::PAD_LSTICK, input::Source::PAD_RSTICK}) {
            push({.type = input::EventType::AXIS, .source = source});
        }
        held_.clear();
        turn();
        turn();
        EXPECT_EQ(eval("live.drag"), "false");
        EXPECT_FALSE(UI::i().pointing_->isPulling());
        push({.type = input::EventType::CURSOR, .inside = false, .source = input::Source::MOUSE, .value = {100.0F, 100.0F}});
        turn();
        turn();
        EXPECT_EQ(test_->pointed(), "");
        EXPECT_EQ(eval("live.hovers"), "0") << "every on_hover(true) has its false";
        EXPECT_EQ(messages(), "");
    }

    void play(const Page& page, u32 seed, int count) {
        SCOPED_TRACE(fmt::format("{} {}, seed {}", page.module, page.clicks, seed));
        random_.seed(seed);
        open(page);
        for (int i = 0; i < count && !HasFailure(); ++i) {
            SCOPED_TRACE(i);
            doSomething();
            check();
            EXPECT_EQ(messages(), "");
        }
        end();
    }

    /// All controls that are not in another one, by what the four directions lead to from there
    void reachEverything(const Page& page) {
        SCOPED_TRACE(fmt::format("{} {}", page.module, page.clicks));
        open(page);
        if (page.module == "test/collection") {  // Not all 500, that takes too long.
            test_->click("filter");
            test_->type("golden wolf");
            test_->press("escape");
        }
        if (UI::i().pointing_->modal() == ui::NONE) {
            return;
        }
        auto& pointing = *UI::i().pointing_;
        const auto& tree = UI::i().tree_;
        const u32 top = pointing.modal();
        std::vector<u32> controls;
        const auto collect = [&](const auto& self, u32 parent) -> void {
            for (u32 n = tree[parent].first; n != ui::NONE; n = tree[n].next) {
                pointing.directions_.isControl(n) ? controls.push_back(n) : self(self, n);
            }
        };
        collect(collect, top);
        std::map<u32, std::vector<u32>> ways;
        for (const u32 from : controls) {
            for (const auto* key : {"pad:up", "pad:down", "pad:left", "pad:right"}) {
                pointing.useKeys(true);
                pointing.last_step_ = {};
                pointing.go(from);
                UI::i().scrolling_.update(1.0F);
                turn();
                press(key);
                release(key);
                turn();
                turn(0.2F);
                const ui::Id to = pointing.pointed();
                ASSERT_TRUE(tree.has(to));
                ways[from].push_back(to.node);
                ASSERT_FALSE(isHidden(to.node)) << nameOf(to.node) << " is chosen and cannot be seen";
            }
        }
        for (const u32 from : controls) {
            std::vector<u32> found{from};
            for (usize i = 0; i < found.size(); ++i) {
                for (const u32 to : ways[found[i]]) {
                    if (!std::ranges::contains(found, to)) {
                        found.push_back(to);
                    }
                }
            }
            for (const u32 to : controls) {
                ASSERT_TRUE(std::ranges::contains(found, to)) << nameOf(to) << " cannot be reached from " << nameOf(from);
            }
        }
    }
    static std::string nameOf(u32 n) { return UI::i().core_->call<std::string>("path", n).value_or(""); }
    static bool isHidden(u32 n) {
        for (const auto* const part : UI::i().stage_.parts()) {
            if (const auto* const found = part->find(n); found != nullptr) {
                return !found->seen.contains(found->box.middle());
            }
        }
        return true;
    }

    std::mt19937 random_{0};  // NOLINT(bugprone-random-generator-seed) Every test begins with its own number.
    std::vector<input::Source> held_;
    input::ContextHnd game_;
};

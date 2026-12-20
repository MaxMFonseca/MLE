#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/ui/Keys.h"
#include "mle/ui/Spec.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
using ui::At;
using ui::Size;
using ui::Spec;

class KeysTest : public UITest {
  protected:
    void SetUp() override {
        write("icons/gold.png", png(64, 64));
        write("icons/broken.png", "this is no picture");
    }

    /// A page with these elements, each in a line of its own, from line 2 on
    static std::string pageWith(const std::vector<std::string>& elements) {
        std::string code = "return ui.component(function() return { modal = true, name = \"page\",\n";
        for (const auto& element : elements) {
            code += element + ",\n";
        }
        return code + "} end)\n";
    }

    /// Opens it, and returns what is said about it.
    std::string messagesOf(const std::vector<std::string>& elements) {
        screen(pageWith(elements));
        return takeMessages();
    }

    /// What is known of an element with these keys
    Spec read(const std::string& keys) {
        EXPECT_EQ(messagesOf({fmt::format("{{ name = \"x\", {} }}", keys)}), "") << keys;
        return UI::i().tree_[TestUI::find("x")].spec;
    }
};

struct WrongValue {
    std::string_view key;
    std::string_view value;
    std::string_view expected;  // Nothing when every value is right
};
constexpr std::string_view SIDES = "a number or { x = , y = , left = , top = , right = , bottom = }";
constexpr std::string_view COLOR = R"(a colour like "slate800", "slate800/75" or "#1E293B")";
constexpr std::string_view LOOK = R"(a table like { background = "slate600" })";
constexpr std::string_view SIZE = R"(a number, "50%", "rest" or "fit")";

constexpr auto WRONG = std::to_array<WrongValue>({
    {"name", "{}", "a text"},
    {"style", "5", "a table with keys of an element"},
    {"text", "{}", "a text or a number"},
    {"image", "5", "the name of a file"},
    {"image_fit", "\"fill\"", R"("stretch", "contain" or "cover")"},
    {"crop", "{ 1, 2, 3 }", "{ x, y, width, height } in pixels of the picture"},
    {"flip", "\"z\"", R"("", "x", "y" or "xy")"},
    {"slice", "\"5\"", SIDES},
    {"line", "{ 1, 2, 3 }", "4 or 8 numbers"},
    {"thickness", "\"5\"", "a number"},
    {"view", "{}", "a name"},
    {"view_data", "{}", ""},
    {"field", "{}", "a text or a number"},

    {"at", "\"middle\"",
     R"(one of the nine words like "top_left", "fill", "above", "below", "left_of", "right_of", "cursor", { x, y } or a place in the world { x, y, z })"},
    {"cell", "{ 1 }", "{ column, row } or { column, row, columns, rows }, whole numbers from 1"},
    {"width", "\"wide\"", SIZE},
    {"height", "{}", SIZE},
    {"min_width", "\"50%\"", "a number"},
    {"max_width", "\"50%\"", "a number"},
    {"min_height", "\"50%\"", "a number"},
    {"max_height", "\"50%\"", "a number"},
    {"aspect", "0", "a number above 0"},

    {"dir", "\"rows\"", R"("column" or "row")"},
    {"wrap", "1", "true or false"},
    {"columns", "1.5", "a whole number from 1"},
    {"gap", "\"5\"", "a number"},
    {"align", "\"middle\"", R"("top_left", "top", "top_right", "left", "center", "right", "bottom_left", "bottom" or "bottom_right")"},
    {"padding", "\"5\"", SIDES},
    {"scroll", "\"z\"", R"("x", "y" or "free")"},
    {"scroll_reset", "{}", ""},
    {"zoom", "{ 2, 1 }", "{ min, max }, both above 0"},

    {"font", "5", "the name of a file"},
    {"font_size", "-1", "a number above 0"},
    {"bold", "\"yes\"", "true or false"},
    {"max_lines", "0", "a whole number from 1"},
    {"typed", "\"fast\"", "a number"},

    {"background", "\"slate850\"", "a colour or { top = , bottom = }"},
    {"color", "\"slate850\"", COLOR},
    {"tint", "5", COLOR},
    {"border", "\"5\"", "a number"},
    {"border_color", "{}", COLOR},
    {"radius", "\"5\"", "a number"},
    {"shadow", "\"5\"", "a number"},
    {"outline", "\"5\"", "a number"},
    {"outline_color", "\"slate800/200\"", COLOR},
    {"opacity", "\"5\"", "a number"},
    {"scale", "\"5\"", "a number"},
    {"x", "\"50%\"", "a number"},
    {"y", "0/0", "a number"},
    {"filled", "math.huge", "a number"},
    {"filled_from", "\"middle\"", R"("left", "right", "top", "bottom" or "clock")"},

    {"hover", "5", LOOK},
    {"pressed", "\"red500\"", LOOK},
    {"transition", "\"5\"", "a number"},
    {"glide", "\"5\"", "a number"},
    {"enter", "5", LOOK},
    {"exit", "5", LOOK},
    {"flash", "5", LOOK},
    {"loop", "5", LOOK},

    {"on_click", "\"play\"", "a function"},
    {"on_right_click", "true", "a function"},
    {"on_hover", "5", "a function"},
    {"on_slide", "5", "a function"},
    {"on_change", "5", "a function"},
    {"on_action", "5", R"({ ["ui.next_tab"] = function })"},
    {"on_back", "5", "a function"},
    {"on_outside", "5", "a function"},
    {"on_typed", "5", "a function"},
    {"tooltip", "{}", "a text, or a function that returns an element"},
    {"drag", "{}", ""},
    {"grab", "{ 1 }", "{ x, y }"},
    {"drop", "{}", ""},
    {"accepts", "5", "a function"},
    {"on_drop", "5", "a function"},
    {"modal", "5", R"(true or a colour like "black/50")"},
    {"first", "1", "true or false"},
    {"disabled", "1", "true or false"},
});

std::string describe(std::string_view value) {
    return std::string{value == "{}" || value.starts_with("{ ") ? "a table" : value == "0/0" ? "nan" : value == "math.huge" ? "inf" : value};
}
}  // namespace

TEST_F(KeysTest, EveryKeyTellsAboutAWrongValue) {
    std::set<std::string> tried;
    for (usize begin = 0; begin < WRONG.size(); begin += 10) {
        std::vector<std::string> elements;
        std::string expected;
        for (usize i = begin; i < std::min(begin + 10, WRONG.size()); ++i) {
            const auto& [key, value, text] = WRONG[i];
            tried.emplace(key);
            elements.push_back(key == "name" ? "{ name = {} }" : fmt::format("{{ name = \"e{}\", {} = {} }}", i, key, value));
            if (!text.empty()) {
                expected += fmt::format("test/page.lua:{}: test/page > page{}: \"{}\" expects {}, not {}\n", i - begin + 2,
                                        key == "name" ? "" : fmt::format(" > e{}", i), key, text, describe(value));
            }
        }
        EXPECT_EQ(messagesOf(elements), expected);
        for (usize i = begin; i < std::min(begin + 10, WRONG.size()); ++i) {
            if (WRONG[i].key != "name" && !WRONG[i].expected.empty()) {
                EXPECT_EQ(UI::i().tree_[TestUI::find(fmt::format("e{}", i))].spec, Spec{}) << WRONG[i].key << " counts";
            }
        }
    }
    const auto names = ui::Keys::names();
    EXPECT_EQ(tried, (std::set<std::string>{names.begin(), names.end()})) << "a new key needs a line in WRONG";
}

TEST_F(KeysTest, FalseIsTheSameAsNotGiven) {
    std::vector<std::string> elements;
    for (const auto& name : ui::Keys::names()) {
        elements.push_back(name == "name" ? "{ name = false }" : fmt::format("{{ name = \"{}\", {} = false }}", name, name));
    }
    screen(pageWith(elements));
    EXPECT_EQ(messages(), "");
    for (const auto& name : ui::Keys::names()) {
        if (name != "name") {
            EXPECT_EQ(UI::i().tree_[TestUI::find(name)].spec, Spec{}) << name;
        }
    }
}

TEST_F(KeysTest, Sizes) {
    using enum Size::Kind;
    const auto spec = read("width = 12.5, height = \"33.5%\"");
    EXPECT_EQ(spec.place.size[0], (Size{12.5F, UNITS}));
    EXPECT_EQ(spec.place.size[1], (Size{0.335F, SHARE}));
    EXPECT_EQ(read("width = \"rest\"").place.size[0], (Size{0.0F, REST}));
    EXPECT_EQ(read("width = \"fit\"").place.size[0], Size{});
    // Computed ones can be a bit too long, and never too large for the layout.
    EXPECT_EQ(read("width = 1 / 3 * 100 .. \"%\"").place.size[0], (Size{as<f32>(1.0 / 3.0), SHARE}));
    EXPECT_EQ(read("width = 1e300").place.size[0], (Size{ui::MAX_LENGTH, UNITS}));
}

TEST_F(KeysTest, Colors) {
    constexpr u32 SLATE_800 = 0xFF3B291EU;
    EXPECT_EQ(read("color = \"#1E293B\"").look.color, SLATE_800);
    EXPECT_EQ(read("color = \"#1E293BCC\"").look.color, 0xCC3B291EU);
    EXPECT_EQ(read("color = \"slate800\"").look.color, SLATE_800);
    EXPECT_EQ(read("color = \"black/50\"").look.color, 0x80000000U);
    EXPECT_EQ(read("color = Colors.slate800").look.color, SLATE_800);
    EXPECT_EQ(read("background = \"white\"").look.background, (std::array{ui::WHITE, ui::WHITE, ui::WHITE, ui::WHITE}));
    EXPECT_EQ(read("background = { top = \"white\", bottom = \"black\" }").look.background, (std::array{ui::WHITE, ui::WHITE, ui::BLACK, ui::BLACK}));
    EXPECT_EQ(read("background = { left = \"white\", top_right = \"black\" }").look.background, (std::array<u32, 4>{ui::WHITE, ui::BLACK, ui::WHITE, 0}));
}

TEST_F(KeysTest, Sides) {
    EXPECT_EQ(read("padding = 5").place.padding, (ui::Sides{.start = {5, 5}, .end = {5, 5}}));
    EXPECT_EQ(read("padding = { x = 5, top = 2 }").place.padding, (ui::Sides{.start = {5, 2}, .end = {5, 0}}));
    EXPECT_EQ(read("padding = { x = 5, y = 1, left = 2, bottom = 3 }").place.padding, (ui::Sides{.start = {2, 1}, .end = {5, 3}}));
}

TEST_F(KeysTest, WhereAnElementIs) {
    EXPECT_EQ(read("at = \"bottom_right\"").place.at, At::BOTTOM_RIGHT);
    const auto point = read("at = { \"50%\", 40 }").place;
    EXPECT_EQ(point.at, At::POINT);
    EXPECT_EQ(point.point, (std::array{Size{0.5F, Size::Kind::SHARE}, Size{40.0F, Size::Kind::UNITS}}));
    EXPECT_EQ(read("at = { 1, 2, 3 }").place.world, (vec3f{1, 2, 3}));
    EXPECT_EQ(read("").place.at, At::FLOW);
    EXPECT_EQ(read("modal = true").place.at, At::CENTER);
    EXPECT_EQ(read("modal = true, at = \"left\"").place.at, At::LEFT);
    EXPECT_EQ(read("line = { 0, 0, 5, 5 }").place.at, At::TOP_LEFT);
    EXPECT_EQ(read("dir = \"row\"").place.align, At::LEFT);
    EXPECT_EQ(read("dir = \"row\", align = \"top\"").place.align, At::TOP);
    EXPECT_EQ(read("dir = \"column\"").place.align, At::TOP_LEFT);
}

TEST_F(KeysTest, LooksOfStates) {
    using enum ui::Change::When;
    const auto spec = read(R"(loop = { x = 5 }, hover = { background = "white", y = 2 }, flash = { on = false, opacity = 0.5, time = 3 })");
    ASSERT_EQ(spec.changes.size(), 3U);
    EXPECT_EQ(spec.changes[0].when, HOVER);
    EXPECT_EQ(spec.changes[0].look.given, ui::LookKeyFlagBits::BACKGROUND | ui::LookKeyFlagBits::Y);
    EXPECT_EQ(spec.changes[0].look.shift.y, 2.0F);
    EXPECT_EQ(spec.changes[1].when, FLASH);
    EXPECT_EQ(spec.changes[1].time, 3.0F);
    EXPECT_NE(spec.changes[1].on, 0U);
    EXPECT_EQ(spec.changes[2].when, LOOP);
    EXPECT_EQ(spec.changes[2].time, 0.2F);
    EXPECT_NE(read("flash = { on = 1, x = 5 }").changes[0].on, read("flash = { on = 2, x = 5 }").changes[0].on);
}

TEST_F(KeysTest, AnotherValueCountsAsAnotherOne) {
    const auto hash = [&](const std::string& value) { return read("scroll_reset = " + value).scroll_reset; };
    EXPECT_EQ(hash("5"), hash("5"));
    EXPECT_NE(hash("5"), hash("6"));
    EXPECT_NE(hash("5"), hash("\"5\""));
    EXPECT_EQ(hash("{ a = 1, 2 }"), hash("{ 2, a = 1 }"));
    EXPECT_NE(hash("{ a = 1 }"), hash("{ b = 1 }"));
    EXPECT_EQ(hash("0/0"), hash("0/0"));
}

TEST_F(KeysTest, WhatDoesNotGoTogether) {
    EXPECT_EQ(messagesOf({
                  R"({ name = "a", columns = 2, wrap = true })",
                  R"({ name = "b", zoom = { 1, 2 }, scroll = "y" })",
                  R"({ name = "c", cell = { 1, 1 } })",
                  R"({ name = "d", columns = 2, { name = "e", cell = { 1, 1 }, at = "left" } })",
                  R"({ name = "f", line = { 0, 0, 1, 1 }, border = 2 })",
                  R"({ name = "g", on_slide = print, drag = 1 })",
                  R"({ name = "h", field = "a", text = "b" })",
                  R"({ name = "i", flash = { opacity = 0 } })",
                  R"({ name = "j", style = { { text = "a" } } })",
                  R"({ name = "k", text = "a", { width = 5 } })",
                  R"({ name = "l", image = "icons/glod.png" })",
                  R"({ name = "m", image = "icons/broken.png", tint = "red500" })",
                  R"({ name = "n", font = "icons/gold.png" })",
                  R"({ name = "o", at = { 1, 2, 3 }, modal = "black/50" })",
              }),
              R"(test/page.lua:2: test/page > page > a: "columns" makes a grid, it cannot be together with "dir" or "wrap"
test/page.lua:3: test/page > page > b: "zoom" needs scroll = "free"
test/page.lua:5: test/page > page > d > e: "cell" cannot be together with "at"
test/page.lua:6: test/page > page > f: "line" cannot be together with "border", its width is "thickness"
test/page.lua:7: test/page > page > g: "on_slide" cannot be together with "drag"
test/page.lua:8: test/page > page > h: "field" cannot be together with "text"
test/page.lua:9: test/page > page > i: "flash" needs "on"
test/page.lua:10: test/page > page > j: a style has no children
test/page.lua:12: test/page > page > l: there is no file "icons/glod.png", did you mean "icons/gold.png"?
test/page.lua:13: test/page > page > m: "icons/broken.png" is no picture
test/page.lua:14: test/page > page > n: "icons/gold.png" is no font
test/page.lua:15: test/page > page > o: "modal" cannot be together with a place in the world
test/page.lua:11: test/page > page > k: "text" cannot be together with children in the flow, they lie on each other. Put the text into a child of its own
test/page.lua:4: test/page > page > c: "cell" needs a parent with "columns"
)");
}

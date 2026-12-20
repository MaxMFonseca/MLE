#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/ui/Field.h"
#include "mle/ui/Painting.h"
#include "mle/ui/UI.h"

namespace {
/// The font "test" has letters that are half as wide as they are high, in lines of 1.2 times their size.
class PaintingTest : public UITest {
  protected:
    void page(std::string_view elements) {
        screen(fmt::format(R"(return ui.component(function() return {{ at = "fill", font = "test", {} }} end))", elements));
    }
    const std::vector<UiQuad>& paint(f32 pixels = 1.0F) {
        if (!painting_ || test_.get() != painted_) {
            painted_ = test_.get();
            painting_ = std::make_unique<ui::Painting>(ui::Painting::CI{.tree = &UI::i().tree_, .fonts = &UI::i().fonts_, .images = &UI::i().images_});
            painting_->setColors({.ring = 0xFF0000FFU, .scroll_bar = 0xFF00FF00U});
        }
        painting_->paint(UI::i().stage_.parts(), vec2f{1920, 1080} * pixels, pixels);
        return painting_->frame_.quads;
    }
    static std::string kinds(const std::vector<UiQuad>& quads) {
        std::string ret;
        for (const auto& quad : quads) {
            ret += std::string_view{"BPSLC"}.at(quad.kind);
        }
        return ret;
    }
    /// The middle of what is seen of a letter of the font "test": its box is 3/8 wide and 3/4 high.
    static vec2f middle(const UiQuad& quad) { return (vec2f{quad.rect} + vec2f{quad.rect.z, quad.rect.w}) * 0.5F; }

    std::unique_ptr<ui::Painting> painting_;

  private:
    const TestUI* painted_ = nullptr;
};
constexpr f32 NEAR = 0.01F;
}  // namespace

// What lies side by side has no gap and no overlap at any size, and even the thinnest line can be seen.
TEST_F(PaintingTest, BoxesBeginAndEndAtWholePixels) {
    std::string row;
    for (int i = 0; i < 40; ++i) {
        row += fmt::format("{{ width = {}, height = 10.3, background = \"red500\" }}, ", 0.3 + (i % 7) * 1.37);
    }
    page(fmt::format("dir = \"row\", align = \"top_left\", {}", row));
    for (const f32 pixels : {0.67F, 1.0F, 1.13F, 1.5F, 2.0F}) {
        const auto& quads = paint(pixels);
        ASSERT_EQ(quads.size(), 40U);
        f32 end = 0.0F;
        for (const auto& quad : quads) {
            EXPECT_EQ(quad.rect, glm::round(quad.rect));
            EXPECT_GE(quad.rect.z - quad.rect.x, 1.0F);
            EXPECT_EQ(quad.rect.w, std::round(10.3F * pixels));
            EXPECT_GE(quad.rect.x, end - 1.0F);
            EXPECT_LE(quad.rect.x, end) << "a gap";
            end = quad.rect.z;
        }
    }
}

TEST_F(PaintingTest, WhatLiesOnWhat) {
    write("icon.png", png(20, 10));
    page(
        R"({ width = 200, height = 100, text = "ab", image = "icon.png", background = "slate500", border = 1.4, border_color = "white", radius = 8, shadow = 12,
opacity = 0.5, tint = "red500", { at = "center", width = 10, height = 10, background = { top = "black", bottom = "white" }, border = 0.2 } })");
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "SBPBLLB");
    EXPECT_EQ(quads[0].soft, 12.0F);
    EXPECT_EQ(quads[0].rect, (vec4f{0, 0, 200, 100}));
    EXPECT_EQ(quads[1].border, 0.0F);
    EXPECT_EQ(quads[3].border, 1.0F);
    EXPECT_EQ(quads[3].colors, vec4u{0U}) << "Only the border";
    EXPECT_EQ(quads[3].border_color, ui::WHITE);
    for (usize i = 0; i < 4; ++i) {
        EXPECT_EQ(quads[i].radius, 8.0F);
        EXPECT_EQ(quads[i].opacity, 0.5F);
    }
    EXPECT_EQ(painting_->images().size(), 1U);
    EXPECT_EQ(quads[6].colors, (vec4u{ui::BLACK, ui::BLACK, ui::WHITE, ui::WHITE}));
    EXPECT_EQ(quads[6].border, 1.0F) << "At least a pixel";
    EXPECT_EQ(quads[6].opacity, 0.5F);

    page(R"({ width = 10, height = 10 }, { width = 0, height = 10, background = "red500" }, { width = 10, height = 10, opacity = 0, background = "red500" })");
    EXPECT_EQ(paint().size(), 0U) << "Nothing is seen of them.";
}

TEST_F(PaintingTest, LettersStandInTheirLines) {
    page(
        R"({ width = 200, height = 100, text = "a b\ncde", align = "bottom_right", padding = { right = 10 }, font_size = 40, outline = 100, outline_color = "red500" })");
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "LLLLLLLLLL") << "A space is nothing. The outlines lie below all letters.";
    // Two lines of 48, with their feet 40 below their upper edges. The box of a letter ends there, and goes from 1/16 to 7/16 of its size.
    const f32 top = 100.0F - 96.0F;
    const auto expect = [&](usize i, f32 left, f32 line) {
        EXPECT_LT(glm::distance(middle(quads[i]), {left + 10.0F, top + (line * 48.0F) + 40.0F - 15.0F}), NEAR) << i;
    };
    for (const usize i : {0U, 5U}) {
        expect(i + 0, 130, 0);
        expect(i + 1, 170, 0);
        expect(i + 2, 130, 1);
        expect(i + 4, 170, 1);
    }
    EXPECT_EQ(quads[5].border, 0.0F);
    EXPECT_NE(quads[0].colors.x, quads[5].colors.x);
    EXPECT_LT(std::abs(quads[0].border - (40.0F / 6.0F)), NEAR) << "More than a sixth does not fit into the distance field.";
    EXPECT_LT(std::abs(quads[0].soft - (40.0F / ui::Fonts::FIELD_SIZE)), 1e-5F);
    const auto a = painting_->letters().takeNew();
    EXPECT_EQ(a.size(), 5U) << "Each one is made once.";

    EXPECT_LT(glm::distance(middle(paint(2.0F)[0]), 2.0F * vec2f{140, top + 25.0F}), NEAR);
    EXPECT_EQ(painting_->letters().takeNew().size(), 0U) << "One picture for all sizes";
}

TEST_F(PaintingTest, EverythingInALargerElementIsLarger) {
    page(
        R"({ at = "center", width = 100, height = 100, scale = 2, text = "a", padding = 10, align = "top_left", font_size = 20, border = 2, radius = 5, shadow = 6 },
{ name = "small", width = 45, height = 30, max_lines = 1, text = "abcde", font_size = 20 })");
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "SBLLLLLL");
    EXPECT_EQ(quads[0].soft, 12.0F);
    EXPECT_EQ(quads[1].border, 4.0F);
    EXPECT_EQ(quads[1].radius, 10.0F);
    EXPECT_FLOAT_EQ(quads[2].soft, 40.0F / ui::Fonts::FIELD_SIZE);
    EXPECT_LT(glm::distance(middle(quads[2]), vec2f{quads[1].rect} + 20.0F + vec2f{10, 40 - 15}), 0.51F);
    // The other text got smaller to fit.
    const f32 shrink = UI::i().tree_[TestUI::find("small")].text.shrink();
    EXPECT_LT(shrink, 0.95F);
    EXPECT_FLOAT_EQ(quads[3].soft, 20.0F * shrink / ui::Fonts::FIELD_SIZE);
    EXPECT_LE(quads[7].rect.z - (as<f32>(ui::Fonts::FIELD_ROOM) * quads[7].soft), 45.0F);
}

TEST_F(PaintingTest, OnlyWhatCanBeSeenIsPainted) {
    page(R"({ at = "top_left", x = -110, width = 100, height = 100, background = "red500", shadow = 20 },
{ at = "top_left", x = -130, y = 200, width = 100, height = 100, background = "red500", shadow = 20, text = "abc" })");
    EXPECT_EQ(kinds(paint()), "S") << "The shadow of the first one";
}

TEST_F(PaintingTest, SmallThingsInTexts) {
    page(R"({ text = "a\u{AD}b", font_size = 40 })");
    EXPECT_EQ(kinds(paint()), "LL") << "Nobody sees a hyphen that no line needs.";
    page(R"({ text = "a\n\nb", font_size = 40, max_lines = 2 })");
    EXPECT_EQ(kinds(paint()), "LL") << "The dots, although the last line is empty";
    page(
        R"({ at = "top_left", width = 100, height = 100, border = 10, border_color = "white", { at = "fill", align = "center", text = "a", font_size = 40 } })");
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "BL");
    EXPECT_LT(std::abs(middle(quads[1]).x - 50.0F), NEAR) << "In the middle of what the border leaves";
}

TEST_F(PaintingTest, MarksInTexts) {
    write("icon.png", png(8, 8));
    page(R"({ text = "<red500>a</>b<icon.png><key:ui.accept>", color = "#00FF00", font_size = 40 })");
    const auto& quads = paint();
    const std::string all = kinds(quads);
    ASSERT_TRUE(all.starts_with("LLPBL")) << all;
    EXPECT_NE(quads[0].colors.x, quads[1].colors.x);
    EXPECT_EQ(quads[1].colors.x, 0xFF00FF00U);
    EXPECT_EQ(quads[2].rect, (vec4f{40, 4, 80, 44})) << "As large as the letters, in the middle of the line";
    EXPECT_EQ(quads[2].colors.x, ui::WHITE);
    const f32 letters = as<f32>(quads.size() - 4) * 20.0F;
    EXPECT_EQ(quads[3].rect, (vec4f{84, 0, 84 + 24 + letters, 48})) << "The frame of the key";
    EXPECT_EQ(quads[3].border_color, 0xFF00FF00U);

    page(R"({ text = "<icon.png><key:ui.accept>", font_size = 40, background = "red500", image = "icon.png", filled = 0.5, border = 3, radius = 9 })");
    ASSERT_TRUE(kinds(paint()).starts_with("BPBPBL"));
    EXPECT_EQ(quads[3].filled, 1.0F) << "Only the element is filled up to there.";
    EXPECT_EQ(quads[3].border, 0.0F);
    EXPECT_EQ(quads[4].colors, vec4u{0U});
    EXPECT_EQ(quads[4].border, 1.0F);
}

TEST_F(PaintingTest, TextsThatAreNotThereYetOrTooLong) {
    page(R"({ text = live.text or "", typed = 10 }, { name = "long", text = "abcdefgh ijk", width = 60, max_lines = 1 })");
    const auto count = [&] { return std::ranges::count_if(paint(), [](const auto& quad) { return quad.rect.y < 10.0F; }); };
    UI::i().set("text", "abcdef");
    test_->wait(0.35F);
    EXPECT_GT(count(), 1);
    EXPECT_LT(count(), 5);
    test_->wait(5.0F);
    EXPECT_EQ(count(), 6);
    const auto& quads = paint();
    const auto& last = quads.back();
    EXPECT_GT(quads.size(), 7U);
    EXPECT_LE(middle(last).x, 60.0F);
    const auto places = UI::i().tree_[TestUI::find("long")].text.lines();
    ASSERT_EQ(places.size(), 1U);
    EXPECT_EQ(places[0].tail, ui::Text::DOTS);
    EXPECT_EQ(quads.size(), 6 + places[0].end - places[0].begin + 1) << "With the dots at the end";
}

TEST_F(PaintingTest, PicturesFitIntoTheirBoxes) {
    write("wide.png", png(40, 20));
    const auto one = [&](std::string_view keys, usize count = 1) {
        page(fmt::format(R"({{ width = 100, height = 100, image = "wide.png", {} }})", keys));
        const auto quads = paint();
        EXPECT_EQ(quads.size(), count) << keys;
        return quads.empty() ? UiQuad{} : quads[0];
    };
    EXPECT_EQ(one("").rect, (vec4f{0, 0, 100, 100}));
    EXPECT_EQ(one("").uv, (vec4f{0, 0, 1, 1}));
    EXPECT_EQ(one("image_fit = \"contain\"").rect, (vec4f{0, 25, 100, 75}));
    EXPECT_EQ(one("image_fit = \"cover\"").rect, (vec4f{0, 0, 100, 100}));
    EXPECT_EQ(one("image_fit = \"cover\"").uv, (vec4f{0.25F, 0, 0.75F, 1}));
    EXPECT_EQ(one("crop = { 10, 5, 20, 10 }").uv, (vec4f{0.25F, 0.25F, 0.75F, 0.75F}));
    EXPECT_EQ(one("flip = \"x\"").uv, (vec4f{1, 0, 0, 1}));
    EXPECT_EQ(one("crop = { 10, 5, 20, 10 }, flip = \"y\"").uv, (vec4f{0.25F, 0.75F, 0.75F, 0.25F}));

    // The corners keep their size, and everything belongs to one box.
    one("slice = { left = 10, right = 4, y = 5 }, radius = 6, filled = 0.5", 9);
    const auto& quads = paint();
    EXPECT_EQ(quads[0].rect, (vec4f{0, 0, 10, 5}));
    EXPECT_EQ(quads[0].uv, (vec4f{0, 0, 0.25F, 0.25F}));
    EXPECT_EQ(quads[8].rect, (vec4f{96, 95, 100, 100}));
    EXPECT_EQ(quads[8].uv, (vec4f{0.9F, 0.75F, 1, 1}));
    for (const auto& quad : quads) {
        EXPECT_EQ(quad.shape, (vec4f{0, 0, 100, 100}));
        EXPECT_EQ(quad.filled, 0.5F);
    }
    one("slice = { left = 10, right = 4, y = 5 }, flip = \"x\"", 9);
    EXPECT_EQ(paint()[0].rect, (vec4f{0, 0, 4, 5}));
    EXPECT_EQ(paint()[0].uv, (vec4f{1, 0, 0.9F, 0.25F}));
    one("slice = 200", 9);
    for (const auto& quad : paint()) {
        EXPECT_LE(quad.rect.x, quad.rect.z);
        EXPECT_LE(quad.rect.y, quad.rect.w);
    }

    page(R"({ width = 100, height = 100, image = "nobody.png" })");
    EXPECT_EQ(paint().size(), 0U);
}

TEST_F(PaintingTest, AreasCutOffWhatIsInThem) {
    page(R"({ width = 100, height = 50, scroll = "y", radius = 10, { height = 30, width = 100, background = "red500" },
{ width = 100, height = 40, scroll = "x", { width = 300, height = 40, background = "blue500" } }, { height = 200, width = 10, background = "white" } })");
    const auto& quads = paint(2.0F);
    ASSERT_EQ(quads.size(), 3U) << "Two boxes and a bar. The other box and the bar of the inner area are below what is seen.";
    ASSERT_EQ(painting_->frame_.clips.size(), 3U);
    EXPECT_EQ(quads[0].clip, 1U);
    EXPECT_EQ(painting_->frame_.clips[1].shape, (vec4f{0, 0, 200, 100}));
    EXPECT_EQ(painting_->frame_.clips[1].radius, 20.0F);
    const u32 inner = quads[1].clip;
    EXPECT_EQ(inner, 2U);
    EXPECT_EQ(painting_->frame_.clips[inner].seen, (vec4f{0, 60, 200, 100})) << "The outer one cuts it off too.";
    EXPECT_EQ(painting_->frame_.clips[inner].shape, (vec4f{0, 60, 200, 140}));
    EXPECT_EQ(quads.back().clip, 0U);
    EXPECT_EQ(quads.back().colors.x, 0xFF00FF00U) << "The bar has the color of the theme.";
    EXPECT_EQ(quads.back().rect.z, 200.0F) << "At the right edge";
}

TEST_F(PaintingTest, AnAreaThatIsScrolledOutOfViewIsGone) {
    page(R"({ at = "top_left", width = 100, height = 50, scroll = "y", { height = 60, width = 100, background = "red500" },
{ width = 100, height = 40, scroll = "y", { width = 100, height = 40, background = "blue500" } } })");
    EXPECT_EQ(kinds(paint()), "BB") << "The red one and the bar";
}

TEST_F(PaintingTest, ATextMovesInItsOwnArea) {
    page(R"({ name = "a", at = "top_left", width = 100, height = 50, scroll = "y", text = "aaaa bbbb cccc dddd eeee", font_size = 20 })");
    const UiQuad before = paint().at(0);
    ASSERT_EQ(before.kind, UI_LETTER);
    EXPECT_EQ(painting_->frame_.clips[before.clip].seen, (vec4f{0, 0, 100, 50}));
    ui::Node& node = UI::i().tree_[TestUI::find("a")];
    EXPECT_EQ(node.scrollEnd().y, 22.0F);
    node.scrolled.y = 20.0F;
    EXPECT_EQ(paint().at(0).rect, before.rect - (vec4f{0, 20, 0, 20}));
}

TEST_F(PaintingTest, WhatLeavesIsSeenUntilItIsGone) {
    page(R"(not live.gone and { width = 50, height = 50, background = "red500", text = "a", exit = { opacity = 0, time = 1 } })");
    UI::i().set("gone", true);
    test_->wait(0.5F);
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "BL");
    EXPECT_GT(quads[0].opacity, 0.1F);
    EXPECT_LT(quads[1].opacity, 0.9F);
    test_->wait(1.0F);
    EXPECT_EQ(paint().size(), 0U);
}

// Each part of the stage counts its areas from 1.
TEST_F(PaintingTest, AreasOfSeveralScreens) {
    page(R"({ at = "top_left", width = 100, height = 50, scroll = "y", { height = 30, width = 100, background = "red500" } },
{ modal = true, width = 200, height = 60, scroll = "y", { height = 40, width = 200, background = "blue500" } })");
    const auto& quads = paint();
    ASSERT_EQ(quads.size(), 2U);
    EXPECT_EQ(painting_->frame_.clips[quads[0].clip].shape, (vec4f{0, 0, 100, 50}));
    const vec4f& area = painting_->frame_.clips[quads[1].clip].shape;
    EXPECT_EQ((vec2f{area.z - area.x, area.w - area.y}), (vec2f{200, 60}));
}

TEST_F(PaintingTest, LettersLieBesideEachOtherUntilThereIsNoRoom) {
    screen("return ui.component(function() return {} end)");
    ui::Letters letters;
    std::vector<vec4f> places;
    for (char32 code = 'A'; code < 5'000; ++code) {
        const auto letter = UI::i().fonts_.letter(UI::i().fonts_.find("mle/fonts/Inter-Regular.ttf"), false, code);
        const auto* const place = letter.missing ? nullptr : letters.find(UI::i().fonts_, letter.face, letter.glyph);
        if (place != nullptr && !std::ranges::contains(places, place->uv)) {
            places.push_back(place->uv);
        }
    }
    ASSERT_EQ(places.size(), letters.takeNew().size());
    EXPECT_GT(places.size(), 500U);
    for (usize i = 0; i < places.size(); ++i) {
        const vec4f& a = places[i];
        ASSERT_TRUE(a.x >= 0.0F && a.y >= 0.0F && a.z <= 1.0F && a.w <= 1.0F);
        for (usize k = 0; k < i; ++k) {
            const vec4f& b = places[k];
            ASSERT_TRUE(a.x >= b.z || b.x >= a.z || a.y >= b.w || b.y >= a.w) << i << " lies on " << k;
        }
    }
    const u16 bold = UI::i().fonts_.letter(UI::i().fonts_.find("mle/fonts/Inter-Regular.ttf"), true, 'A').face;
    u32 found = 0;
    for (u32 glyph = 0; glyph < 2'900; ++glyph) {
        found += letters.find(UI::i().fonts_, bold, glyph) != nullptr ? 1 : 0;
    }
    EXPECT_GT(found, 100U);
    EXPECT_LT(found, 2'000U) << "It is full, and that is no crash.";
}

TEST_F(PaintingTest, CoversAndRings) {
    page(
        R"({ name = "a", modal = "black/50", width = 100, height = 40, at = "center", background = "white", { name = "b", width = 50, height = 20, radius = 4, on_click = function() end } })");
    test_->press("ui.down");
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "BBB");
    EXPECT_EQ(quads[0].rect, (vec4f{0, 0, 1920, 1080}));
    EXPECT_EQ(quads[0].colors.x, 0x80000000U);
    EXPECT_EQ(quads[2].border_color, 0xFF0000FFU);
    EXPECT_EQ(quads[2].rect, (vec4f{906, 516, 964, 544})) << "Around it, with some room";
    EXPECT_EQ(quads[2].radius, 8.0F);
    EXPECT_EQ(quads[2].border, 2.0F);
}

TEST_F(PaintingTest, ThingsInTheWorld) {
    page(R"({ background = "white", width = 5, height = 5 },
{ scroll = "y", width = 8, height = 8, { at = { 1, 2, 3 }, x = 7, width = 40, height = 30, background = "red500", { width = 10, height = 10, background = "red500" } } },
{ at = { -4, 0, 1 }, width = 20, height = 10, background = "red500", scale = 2 })");
    const auto& quads = paint(2.0F);
    ASSERT_EQ(kinds(quads), "BBBB");
    EXPECT_EQ(quads[0].place, 0);
    EXPECT_EQ(quads[1].place, 1);
    EXPECT_EQ(quads[1].clip, 0) << "The area that has it in its table is somewhere else.";
    EXPECT_EQ(quads[1].rect, (vec4f{14, 0, 94, 60}));
    EXPECT_EQ(quads[2].place, 1) << "It moves with what it is in.";
    EXPECT_EQ(quads[2].rect, (vec4f{14, 0, 34, 20}));
    EXPECT_EQ(quads[3].place, 2);
    const auto& places = painting_->frame().places;
    ASSERT_EQ(places.size(), 2);
    EXPECT_EQ(places[0].at.now, vec3f(1, 2, 3));
    EXPECT_EQ(places[0].from, vec2f(40, 60)) << "Its lower middle, without the 7 units beside it";
    EXPECT_EQ(places[1].at.now, vec3f(-4, 0, 1));
    EXPECT_EQ(places[1].from, vec2f(20, 20)) << "That of its size";
    EXPECT_EQ(quads[3].rect, (vec4f{-20, -10, 60, 30})) << "It is twice as large around its middle.";

    // What it does not have in its table any more is gone.
    page(R"({ width = 5, height = 5, background = "white" })");
    std::ignore = paint();
    EXPECT_TRUE(painting_->frame().places.empty());
}

TEST_F(PaintingTest, AreasInTheWorld) {
    page(
        R"({ at = { 1, 2, 3 }, width = 40, height = 30, scroll = "y", { width = 10, height = 50, background = "red500" }, { at = "cursor", width = 10, height = 10, background = "white" } })");
    const auto& quads = paint();
    ASSERT_EQ(kinds(quads), "BBB") << "One is the bar.";
    EXPECT_EQ(quads[0].place, 1);
    ASSERT_NE(quads[0].clip, 0);
    EXPECT_EQ(painting_->frame().clips.at(quads[0].clip).shape, (vec4f{0, 0, 40, 30})) << "It moves with the area.";
    EXPECT_EQ(quads[1].colors.x, ui::WHITE);
    EXPECT_EQ(quads[1].place, 0) << "The cursor is on the screen.";
    EXPECT_EQ(quads[2].place, 1);
}

TEST_F(PaintingTest, ALineLiesOverItsBackground) {
    page(
        R"({ width = 50, height = 40, background = "red500", line = { 0, 0, 50, 40 }, text = "a" }, { width = 50, height = 40, line = { 0, 0, 50, 40 }, thickness = 0 })");
    EXPECT_EQ(kinds(paint()), "BCL");
}

TEST(FramePlace, IsWhereTheCameraSeesIt) {
    const vec2f size{1920, 1080};
    Moving<Camera> camera = Camera::lookAt({0, -10, 10}, {0, 0, 0});
    ui::FramePlace place{.at = vec3f{1.234F, 2, 0.5F}, .from = {20, 10}};
    const vec2f seen = camera.now.project(place.at.now, size).value();
    EXPECT_EQ(place.shift(camera, 0.3F, size), glm::round(seen - place.from)) << "What stands is sharp.";
    place.at.move({3, 2, 0.5F});
    camera.move(Camera::lookAt({1, -10, 10}, {1, 0, 0}));
    for (const f32 alpha : {0.0F, 0.3F, 1.0F}) {
        const vec2f should = camera.at(alpha).project(place.at.at(alpha), size).value();
        EXPECT_LT(glm::distance(place.shift(camera, alpha, size) + place.from, should), 0.01F) << alpha;
    }
    place.at = vec3f{0, -40, 30};
    EXPECT_LT(place.shift(camera, 1.0F, size).x, -1e5F) << "Behind the camera";
    place.at = vec3f{std::nanf("")};
    EXPECT_LT(place.shift(camera, 1.0F, size).x, -1e5F);
}

TEST_F(PaintingTest, LinesAndCurves) {
    page(R"({ x = 100, y = 50, line = { 0, 0, 200, 0 }, thickness = 3, color = "#112233" },
{ x = 100, y = 50, line = { 0, 0, 0, 100, 100, 100, 100, 0 }, thickness = 0.2, color = "white" },
{ line = { 0, 0, 10, 0, 20, 0, 30, 0 } }, { line = { 5, 5, 9, 9 }, color = "#00000000" }, { x = 5000, line = { 0, 0, 10, 0 } })");
    const auto& quads = paint(2.0F);
    ASSERT_EQ(kinds(quads), "CCC") << "One has no color, and one is outside.";
    EXPECT_EQ(quads[0].uv, (vec4f{200, 100, 600, 100})) << "Also without any height";
    EXPECT_EQ(quads[0].soft, 6.0F);
    EXPECT_EQ(quads[0].border_color, 0xFF332211U);
    EXPECT_EQ(quads[0].filled_from, 1);
    EXPECT_EQ(quads[0].rect, (vec4f{196, 96, 604, 104}));
    EXPECT_EQ(quads[1].uv, (vec4f{200, 100, 200, 300}));
    EXPECT_EQ(std::bit_cast<vec4f>(quads[1].colors), (vec4f{400, 300, 400, 100}));
    EXPECT_EQ(quads[1].soft, 1.0F) << "It can still be seen.";
    EXPECT_GT(quads[1].filled_from, 10);
    EXPECT_EQ(quads[2].filled_from, 1) << "It is straight.";
    EXPECT_EQ(quads[2].uv, (vec4f{0, 0, 60, 0}));
}

TEST_F(PaintingTest, WhatHangsOnAFieldCanStickOut) {
    write("test/field.lua", R"(return ui.component(function() return { modal = true, width = 600, height = 400,
{ name = "x", width = 70, height = 24, align = live.align, font = "test", font_size = 20, field = "abc", outline = 2, outline_color = "#0000ff", color = "#010203",
{ at = "below", width = 9, height = 9, background = "#00ff00" } } } end))");
    start();
    eval("live.align = 'right'");
    test_->open("test/field");
    const auto see = [&] {
        std::ignore = paint();
        painting_->setField(UI::i().field_.get());
        painting_->paint(UI::i().stage_.parts(), {1920, 1080}, 1.0F);
        return painting_->frame_.quads;
    };
    const auto rests = see();
    const auto hint = std::ranges::find(rests, 0xFF00FF00U, [](const UiQuad& quad) { return quad.colors.x; });
    ASSERT_NE(hint, rests.end());
    EXPECT_EQ(hint->clip, 0);
    for (const std::string_view align : {"right", "center", "left"}) {
        eval(fmt::format("live.align = '{}'", align));
        test_->wait(0.02F);
        const auto before = see();
        test_->click("x");
        ASSERT_TRUE(UI::i().field_->isActive());
        const vec2f corner = UI::i().tree_[TestUI::find("x")].box.pos;
        UI::i().field_->point(corner + vec2f{500, 10}, false);
        test_->wait(0.02F);
        const auto after = see();
        std::vector<vec4f> letters;
        std::ranges::for_each(before, [&](const UiQuad& quad) { quad.kind == UI_LETTER ? letters.push_back(quad.rect) : void(); });
        ASSERT_EQ(letters.size(), 6) << "With their outlines";
        const auto is_letter = [](const UiQuad& quad) { return quad.kind == UI_LETTER; };
        ASSERT_EQ(std::ranges::count_if(after, is_letter), 6);
        for (const auto& quad : after) {
            if (is_letter(quad)) {
                EXPECT_TRUE(std::ranges::any_of(letters, [&](const vec4f& rect) { return glm::distance(rect, quad.rect) < 1.0F; }))
                    << align << ": no letter moves.";
            }
        }
        const auto caret = std::ranges::find_if(after, [](const UiQuad& quad) { return quad.kind == UI_BOX && quad.rect.z - quad.rect.x == 2.0F; });
        ASSERT_NE(caret, after.end()) << align;
        EXPECT_LE(caret->rect.z, corner.x + 70.0F) << align;
        test_->press("ui.back");
    }
}

TEST_F(PaintingTest, TheFieldInWhichThePlayerWrites) {
    write("test/field.lua", R"(return ui.component(function() return { modal = true, width = 600, height = 400,
{ name = "x", width = 70, padding = 5, font = "test", font_size = 20, field = live.text, max_lines = live.lines, color = "#010203", on_change = function(text) live.text = text end },
{ width = 60, font = "test", font_size = 20, field = "abcdefghijklmnop" } } end))");
    start();
    const auto see = [&]() -> const std::vector<UiQuad>& {
        const auto& quads = paint();
        painting_->setField(UI::i().field_.get());
        painting_->paint(UI::i().stage_.parts(), {1920, 1080}, 1.0F);
        return quads;
    };
    eval("live.text = 'abcdefghij' live.lines = 1");
    test_->open("test/field");
    const auto& before = see();
    const auto cut = std::ranges::count_if(before, [](const UiQuad& quad) { return quad.kind == UI_LETTER && quad.clip != 0; });
    EXPECT_EQ(cut, std::ranges::count(before, UI_LETTER, &UiQuad::kind)) << "Nothing sticks out of a field.";
    test_->click("x");
    ui::Field& field = *UI::i().field_;
    ASSERT_TRUE(field.isActive());
    field.point(UI::i().tree_[TestUI::find("x")].box.pos + vec2f{500, 10}, false);
    test_->wait(0.02F);
    const vec2f corner = UI::i().tree_[TestUI::find("x")].box.pos;
    {
        const auto& quads = see();
        const auto caret = std::ranges::find_if(quads, [](const UiQuad& quad) { return quad.kind == UI_BOX && quad.rect.z - quad.rect.x == 2.0F; });
        ASSERT_NE(caret, quads.end());
        EXPECT_EQ(caret->rect.z, corner.x + 65.0F) << "The end of the text is at the right edge.";
        EXPECT_EQ(caret->colors.x, 0xFF030201U);
        const auto last = std::ranges::find_last(quads.begin(), caret, UI_LETTER, &UiQuad::kind);
        EXPECT_NEAR(middle(last.front()).x, corner.x + 63.0F - 5.0F, 1.0F);
        EXPECT_NE(last.front().clip, 0);
    }
    field.point(corner + vec2f{0, 10}, true);  // Everything
    test_->wait(0.02F);
    EXPECT_TRUE(std::ranges::any_of(see(), [](const UiQuad& quad) { return quad.colors.x == 0x600000FFU; })) << "The color of the ring, see-through";

    eval("live.text = 'abcd efgh' live.lines = 3");
    test_->wait(0.02F);
    field.point(corner + vec2f{5, 10}, false);
    field.point(corner + vec2f{200, 40}, true);
    test_->wait(0.02F);
    const auto& two = see();
    std::vector<vec4f> selected;
    for (const auto& quad : two) {
        if (quad.colors.x == 0x600000FFU) {
            selected.push_back(quad.rect);
        }
    }
    ASSERT_EQ(selected.size(), 2);
    EXPECT_EQ(selected[0].w, selected[1].y) << "One line below the other";

    std::array<input::Event, 1> composed{input::Event{.type = input::EventType::COMPOSITION, .value = {2.0F, 0.0F}, .text = "xy"}};
    UI::i().handle(composed);
    test_->wait(0.02F);
    EXPECT_TRUE(std::ranges::any_of(see(), [](const UiQuad& quad) {
        return quad.kind == UI_BOX && quad.colors.x == 0xFF030201U && quad.rect.z - quad.rect.x == 20.0F && quad.rect.w - quad.rect.y <= 2.0F;
    })) << "A line below what is not written yet";
}

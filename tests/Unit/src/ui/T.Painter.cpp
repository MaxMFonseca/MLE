#include <algorithm>
#include <cmath>
#include <vector>

#include "UITest.h"
#include "mle/render/FramePacket.h"
#include "mle/ui/Painter.h"
#include "mle/ui/Painting.h"
#include "mle/ui/UI.h"

namespace {
class PainterTest : public UITest {
  protected:
    void SetUp() override {
        UITest::SetUp();
        start();
        painter_ = std::make_unique<ui::Painter>(UI::i().fonts_, &letters_);
        painter_->setFont(ui::Fonts::TEST_FONT);
        painter_->setScreen({1920, 1080}, 1.0F);
    }
    [[nodiscard]] const std::vector<UiQuad>& quads() const { return painter_->frame().quads; }

    ui::Letters letters_;
    std::unique_ptr<ui::Painter> painter_;
};
}  // namespace

TEST_F(PainterTest, BarsLieAroundTheirPlace) {
    painter_->at(vec3f{1, 2, 3}, {10, -20}).bar({40, 6}, 0.25F, {.color = Color{"#ff0000"}, .opacity = 0.5F});
    ASSERT_EQ(quads().size(), 2);
    EXPECT_EQ(quads()[0].rect, (vec4f{-11, -24, 31, -16}));
    EXPECT_EQ(quads()[1].rect, (vec4f{-10, -23, 30, -17}));
    EXPECT_EQ(quads()[1].filled, 0.25F);
    EXPECT_EQ(quads()[1].colors.x, 0xFF0000FFU);
    EXPECT_EQ(quads()[1].opacity, 0.5F);
    EXPECT_EQ(quads()[1].place, 1);
    EXPECT_EQ(painter_->frame().places.at(0).at.now, vec3f(1, 2, 3));
    painter_->bar({40, 6}, std::nanf(""), {});
    EXPECT_EQ(quads().back().filled, 0.0F);
    painter_->bar({40, 6}, 7.0F, {});
    EXPECT_EQ(quads().back().filled, 1.0F);

    painter_->clear();
    painter_->setScreen({3840, 2160}, 2.0F);
    painter_->at(vec3f{0}, {10, -20}).bar({40, 6}, 1.0F, {});
    EXPECT_EQ(quads()[1].rect, (vec4f{-20, -46, 60, -34}));
    EXPECT_EQ(quads()[0].rect, (vec4f{-22, -48, 62, -32}));
}

TEST_F(PainterTest, TheFrameOfABarIsEven) {
    for (const f32 y : {-3.0F, -2.5F, -0.4F, 0.0F, 1.0F, 2.0F, 3.0F, 3.5F}) {
        painter_->clear();
        painter_->at(vec3f{0}, {y, y}).bar({41, 5}, 1.0F, {});
        EXPECT_EQ(quads()[0].rect + (vec4f{1, 1, -1, -1}), quads()[1].rect) << y;
    }
}

TEST_F(PainterTest, TextsHaveTheirMiddleThere) {
    painter_->at(vec3f{0}).text("abc", {.size = 20, .outline = 0});
    ASSERT_EQ(quads().size(), 3);
    const auto middle = [](const UiQuad& quad) { return (quad.rect.x + quad.rect.z) * 0.5F; };
    EXPECT_NEAR(middle(quads()[1]), 0.0F, 0.01F);
    EXPECT_NEAR(middle(quads()[0]), -10.0F, 0.01F);
    EXPECT_NEAR(middle(quads()[2]), 10.0F, 0.01F);
    painter_->clear();
    painter_->at(vec3f{0}).text("a b", {.size = 20, .outline = 2, .outline_color = Color{"#0000ff"}});
    ASSERT_EQ(quads().size(), 4) << "A space needs no quad.";
    EXPECT_EQ(quads()[1].colors.x, 0xFFFF0000U) << "All outlines come first.";
    EXPECT_EQ(quads()[1].border, 2.0F);
    EXPECT_EQ(quads()[2].border, 0.0F);
    painter_->text("", {}).text("a", {.size = 0});
    EXPECT_EQ(quads().size(), 4);
    painter_->clear();
    painter_->at(vec3f{0}).text("a", {.size = 20, .outline = 50});
    EXPECT_EQ(quads()[0].border, ui::mostOutline(20.0F)) << "A letter knows no more around it.";
}

TEST_F(PainterTest, ThingsAtOnePlaceShareIt) {
    const Moving<vec3f> place{vec3f{1, 0, 0}};
    painter_->at(place).box({4, 4}, {}).at(place, {0, 9}).box({4, 4}, {.border = 0.1F}).at(vec3f{2, 0, 0}).box({0, 0}, {});
    ASSERT_EQ(quads().size(), 3);
    EXPECT_EQ(quads()[1].place, 1);
    EXPECT_EQ(quads()[1].border, 1.0F) << "At least a pixel";
    EXPECT_EQ(quads()[2].place, 2);
    EXPECT_EQ(painter_->frame().places.size(), 2);
    painter_->box({4, 4}, {.opacity = 0.0F});
    EXPECT_EQ(quads().size(), 3);
}

TEST_F(PainterTest, WithoutACardNothingGrows) {
    FramePacket packet;
    for (int i = 0; i < 3; ++i) {
        UI::i().painter().at(vec3f{0}).bar({10, 2}, 1.0F, {}).text("7", {});
        EXPECT_EQ(UI::i().painter().frame().quads.size(), 2);
        UI::i().draw(packet);
    }
    EXPECT_EQ(UI::i().color("#ff000080").asABGR(), 0x800000FFU);
    EXPECT_NEAR(UI::i().color("black/50").a, 0.5F, 0.01F);
}

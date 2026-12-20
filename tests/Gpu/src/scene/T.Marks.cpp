#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "SceneTest.h"

namespace {
using MarkShape = GroundMark::Shape;
const Color WARNING{"#ff5a30"};

class MarksTest : public SceneTest {
  protected:
    void floor(vec3f albedo = {0.6F, 0.6F, 0.6F}) {
        addLook({.albedo = albedo});
        box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    }
    GroundMark& mark(const GroundMark& mark) { return scene_.marks.emplace_back(mark); }
    [[nodiscard]] vec3f seen(const SceneShot& shot, vec2f pos) const { return vec3f{shot.at("picture", pixelOf({pos, 0.0F}))}; }
    static testing::AssertionResult is(vec3f color, const Color& should) {
        if (near(color, vec3f{should}, 0.006F)) {
            return testing::AssertionSuccess();
        }
        return testing::AssertionFailure() << fmt::format("{} {} {}", color.r, color.g, color.b);
    }
};
}  // namespace

// The one that has to jump out of the way must see it, whatever else is there.
TEST_F(MarksTest, NothingChangesTheColorOfAWarning) {
    floor({1, 1, 1});
    scene_.day.sun_power = 8.0F;
    scene_.exposure = 3.0F;
    scene_.fog = {.color = Color{"#80ff90"}, .density = 0.3F, .height = 3.0F, .fade = 3.0F};
    scene_.grading.saturation = 0.2F;
    const auto glass = model("glass.glb", squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}},
                                                  R"("name":"Glass","alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[0,1,0,0.8]})"));
    scene_.models.push_back({.model = glass, .place = cook::Transform{.position = {0, 0, 1}, .scale = vec3f{2.0F}}});
    mark({.size = {4, 0}, .color = WARNING, .is_warning = true});
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(is(seen(shot, {0, 0}), WARNING));
    EXPECT_TRUE(is(seen(shot, {3, 0}), WARNING));
    EXPECT_FALSE(is(seen(shot, {6, 0}), WARNING));
}

TEST_F(MarksTest, NobodyHasAMarkOnThem) {
    floor();
    addLook({.albedo = {0.2F, 0.3F, 0.7F}});
    box({0, 0, 1}, {0.7F, 0.7F, 1}, 1);
    const auto before = shoot({320, 180});
    mark({.size = {4, 0}, .color = WARNING, .is_warning = true});
    const auto after = shoot({320, 180});
    const vec2u top = pixelOf({0, 0, 2});
    EXPECT_EQ(after.at("picture", top), before.at("picture", top));
    EXPECT_TRUE(is(seen(after, {2.5F, 0}), WARNING));
    scene_.marks.front().is_warning = false;
    const auto painted = shoot({320, 180});
    EXPECT_EQ(painted.at("albedo", top), before.at("albedo", top));
    EXPECT_TRUE(is(vec3f{painted.at("albedo", pixelOf({2.5F, 0, 0}))}, WARNING));
}

TEST_F(MarksTest, ShapesAreWhereTheySay) {
    floor();
    struct Case {
        std::string name;
        GroundMark mark;
        std::function<bool(vec2f)> is_inside;  // From the middle: x to the right of the mark, y to its front
    };
    const std::vector<Case> cases{
        {"circle", {.shape = MarkShape::CIRCLE, .size = {3, 2}}, [](vec2f p) { return glm::length(p) < 3; }},
        {"ring", {.shape = MarkShape::RING, .size = {4, 2}}, [](vec2f p) { return glm::length(p) < 4 && glm::length(p) > 2; }},
        {"sector",
         {.shape = MarkShape::SECTOR, .size = {4, 1}, .sector = 1.2F},
         [](vec2f p) { return glm::length(p) < 4 && glm::length(p) > 1 && std::abs(std::atan2(p.x, p.y)) < 0.6F; }},
        {"wide sector",
         {.shape = MarkShape::SECTOR, .size = {4, 0}, .sector = 4.0F},
         [](vec2f p) { return glm::length(p) < 4 && std::abs(std::atan2(p.x, p.y)) < 2.0F; }},
        {"full sector", {.shape = MarkShape::SECTOR, .size = {3, 0}, .sector = 7.0F}, [](vec2f p) { return glm::length(p) < 3; }},
        {"box", {.shape = MarkShape::BOX, .size = {2, 6}}, [](vec2f p) { return std::abs(p.x) < 1 && std::abs(p.y) < 3; }},
        {"half a box", {.shape = MarkShape::BOX, .size = {2, 6}, .fill = 0.5F}, [](vec2f p) { return std::abs(p.x) < 1 && p.y > -3 && p.y < 0; }},
        {"half a ring", {.shape = MarkShape::RING, .size = {4, 2}, .fill = 0.5F}, [](vec2f p) { return glm::length(p) < 3 && glm::length(p) > 2; }},
    };
    const auto empty = shoot({640, 360});
    for (const f32 angle : {0.0F, 0.9F, -2.5F}) {
        for (Case one : cases) {
            one.mark.pos = vec2f{1.0F, -0.5F};
            one.mark.angle = angle;
            one.mark.color = Color{"#0000ff"};
            scene_.marks = {one.mark};
            const auto shot = shoot({640, 360});
            const vec2f front{std::sin(angle), -std::cos(angle)};
            u32 count = 0;
            for (i32 i = 0; i < 40 * 40; ++i) {
                const vec2f d = (vec2f{i % 40, i / 40} - 19.5F) * 0.25F;
                const vec2f p{(d.x * front.y) - (d.y * front.x), glm::dot(d, front)};
                const bool is_inside = one.is_inside(p);
                const auto is_clear = [&](vec2f off) { return one.is_inside(p + off) == is_inside; };
                if (!is_clear({0.12F, 0}) || !is_clear({-0.12F, 0}) || !is_clear({0, 0.12F}) || !is_clear({0, -0.12F})) {
                    continue;  // Too close to an edge
                }
                const vec2u at = vec2u{scene_.camera.now.project({one.mark.pos.now + d, 0.0F}, {640, 360}).value_or(vec2f{0.0F})};
                const auto color = shot.at("albedo", at);
                ASSERT_TRUE(near(vec3f{color}, is_inside ? vec3f{0, 0, 1} : vec3f{empty.at("albedo", at)}, 0.006F)) << one.name << " " << p.x << " " << p.y;
                ASSERT_EQ(color.a, empty.at("albedo", at).a) << "The occlusion stays.";
                count += is_inside ? 1 : 0;
            }
            EXPECT_GT(count, 20) << one.name;
        }
    }
}

// What is painted looks like ground that has this color, in the light and in the shadow.
TEST_F(MarksTest, PaintIsPartOfTheGround) {
    indirect("MEDIUM");
    floor({0.6F, 0.6F, 0.6F});
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    box({0, 0, 1.5F}, {0.5F, 3, 1.5F}, 1);
    mark({.shape = MarkShape::BOX, .size = {190, 190}, .color = Color{Color{vec4f{0.7F, 0.2F, 0.1F, 1.0F}}}});
    const auto painted = shoot({320, 180});
    scene_.marks.clear();
    addLook({.albedo = vec3f{Color{vec4f{0.7F, 0.2F, 0.1F, 1.0F}}.toLinear()}});
    scene_.models[0].model = boxes_[2];
    const auto should = shoot({320, 180});
    EXPECT_LT(wrong(painted, should, "lit", 0.02F), 2.0F);

    // And warnings are not in the light at all.
    mark({.size = {8, 0}, .color = WARNING, .is_warning = true});
    EXPECT_EQ(shoot({320, 180}).images.at("lit"), should.images.at("lit"));
}

TEST_F(MarksTest, TheLineAroundAWarningIsAlwaysAsWide) {
    floor({1, 1, 1});
    scene_.camera = gameCamera({0, 0, 0}, 0.7F, 23.75F);
    mark({.shape = MarkShape::BOX, .pos = vec2f{0, -7}, .size = {6, 4}, .color = WARNING, .fill = 0.0F, .is_warning = true});
    mark({.shape = MarkShape::BOX, .pos = vec2f{0, 14}, .size = {6, 4}, .color = WARNING, .fill = 0.0F, .is_warning = true});
    const auto shot = shoot({640, 360});
    for (const f32 y : {-7.0F, 14.0F}) {
        const auto pixel = [&](vec2f pos) { return vec2u{scene_.camera.now.project({pos, 0.0F}, {640, 360}).value_or(vec2f{0.0F})}; };
        for (const bool across : {false, true}) {
            const vec2u from = pixel(across ? vec2f{0, y + 3} : vec2f{-4, y});
            const vec2u to = pixel({0, y});
            const u32 steps = across ? to.y - from.y : to.x - from.x;
            u32 dark = 0;
            u32 bright = 0;
            for (u32 i = 0; i < steps; ++i) {
                const vec4f color = shot.at("picture", across ? vec2u{from.x, from.y + i} : vec2u{from.x + i, from.y});
                dark += color.r < 0.75F ? 1 : 0;
                bright += near(vec3f{color}, vec3f{WARNING}, 0.05F) ? 1 : 0;
            }
            EXPECT_GE(dark, 1) << y << across;
            EXPECT_LE(dark, 4) << y << across;
            EXPECT_GE(bright, 1) << y << across;
            EXPECT_LE(bright, 3) << y << across;
        }
    }
}

TEST_F(MarksTest, PicturesMayBeMultipliedWithTheirAlphaOrNot) {
    floor();
    const auto half = [](vec2u /*at*/) { return vec4u8{255, 0, 0, 128}; };
    writePicture("half.png", {64, 64}, half);
    writePicture("plain.png", {64, 64}, half, "premultiplied = false");
    tell();
    const auto multiplied = Assets::i().texture("half.png");
    const auto plain = Assets::i().texture("plain.png");
    settle();
    ASSERT_TRUE(multiplied->info().premultiplied);
    ASSERT_FALSE(plain->info().premultiplied);
    mark({.shape = MarkShape::PICTURE, .pos = vec2f{-3, 0}, .size = {4, 4}, .picture = multiplied});
    mark({.shape = MarkShape::PICTURE, .pos = vec2f{3, 0}, .size = {4, 4}, .picture = plain});
    const auto shot = shoot({320, 180});
    const vec3f left{shot.at("albedo", pixelOf({-3, 0, 0}))};
    const vec3f ground{shot.at("albedo", pixelOf({0, 0, 0}))};
    const vec3f mixed = glm::mix(vec3f{Color{ground}.toLinear()}, vec3f{1, 0, 0}, 0.5F);
    EXPECT_TRUE(near(vec3f{Color{left}.toLinear()}, mixed, 0.02F));
    EXPECT_TRUE(near(left, vec3f{shot.at("albedo", pixelOf({3, 0, 0}))}, 0.02F));
}

TEST_F(MarksTest, OrderPicturesAndMovement) {
    floor();
    writePicture("cross.png", {64, 64}, [](vec2u at) { return at.x < 32 && at.y < 32 ? vec4u8{255, 0, 0, 255} : vec4u8{0, 0, 0, 0}; });
    tell();
    const auto cross = Assets::i().texture("cross.png");
    settle();
    const Color blue{"#0000ff"};
    const Color green{"#00ff00"};
    mark({.pos = vec2f{5, 0}, .size = {2, 0}, .color = blue, .order = 1});
    mark({.pos = vec2f{5, 0}, .size = {2, 0}, .color = green});
    mark({.shape = MarkShape::PICTURE, .pos = vec2f{-5, 0}, .angle = 3.14159F, .size = {4, 4}, .picture = cross});
    mark({.shape = MarkShape::PICTURE, .pos = vec2f{0, 5}, .size = {4, 4}, .color = WARNING, .picture = cross, .is_warning = true});
    GroundMark& moving = mark({.pos = vec2f{-4, -5}, .size = {1, 0}, .color = green});
    moving.pos.move({4, -5});
    mark({.pos = vec2f{std::nanf(""), 0}, .size = {50, 0}, .color = green, .order = 9});
    mark({.size = {std::numeric_limits<f32>::infinity(), 0}, .color = green, .order = 9});
    const auto shot = shoot({320, 180}, 0.25F);
    const auto albedo = [&](vec2f pos) { return vec3f{shot.at("albedo", pixelOf({pos, 0.0F}))}; };
    EXPECT_TRUE(is(albedo({5, 0}), blue));
    EXPECT_TRUE(is(albedo({-2, -5}), green)) << "A quarter of the way";
    EXPECT_FALSE(is(albedo({4, -5}), green));
    // It looks to +y, like a sign on the ground that somebody in the south reads: its upper left corner is far away on the left.
    EXPECT_TRUE(is(albedo({-6, 1}), Color{"#ff0000"}));
    EXPECT_FALSE(is(albedo({-4, 1}), Color{"#ff0000"}));
    EXPECT_FALSE(is(albedo({-6, -1}), Color{"#ff0000"}));
    EXPECT_TRUE(is(seen(shot, {1, 4}), WARNING));
    EXPECT_FALSE(is(seen(shot, {-1, 6}), WARNING));
}

TEST_F(MarksTest, AThousandNeedNoMemory) {
    floor();
    for (u32 i = 0; i < 1000; ++i) {
        mark({.pos = vec2f{as<f32>(i % 40) - 20.0F, (as<f32>(i) / 40.0F) - 12.0F}, .size = {0.5F, 0}, .color = WARNING, .is_warning = i % 2 == 0});
    }
    std::ignore = shoot({128, 72});
    Marks& marks = renderer_.marks_;
    drawFrame([&](Graph& /*g*/) {
        const u32 before = threadAllocations();
        marks.collect(scene_.marks, 0.5F);
        EXPECT_EQ(threadAllocations(), before);
    });
    EXPECT_EQ(marks.paints_, 500);
    EXPECT_EQ(marks.warnings_, 500);
}

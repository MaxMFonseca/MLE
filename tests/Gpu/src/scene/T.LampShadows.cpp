#include <algorithm>
#include <string>
#include <vector>

#include "SceneTest.h"

namespace {
class LampShadowsTest : public SceneTest {
  protected:
    void SetUp() override { scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F}; }
    /// How many sides of the maps the next picture draws
    [[nodiscard]] u32 draws() {
        std::ignore = shoot({320, 180});
        return renderer_.lamp_shadows_.drawn_;
    }
    /// The same picture, without anything from before
    [[nodiscard]] f32 wrongNow() {
        const auto is = shoot({320, 180});
        LampShadows fresh;
        std::swap(fresh.image_, renderer_.lamp_shadows_.image_);
        std::swap(fresh.places_, renderer_.lamp_shadows_.places_);
        const auto should = shoot({320, 180});
        std::swap(fresh.image_, renderer_.lamp_shadows_.image_);
        std::swap(fresh.places_, renderer_.lamp_shadows_.places_);
        return wrong(is, should, "lit", 1e-3F);
    }
    [[nodiscard]] f32 lightAt(const SceneShot& shot, vec3f pos) const { return shot.at("lit", pixelOf(pos)).g; }
};
}  // namespace

TEST_F(LampShadowsTest, LookLikeThoseOfTheStage) {
    addBoxes(4, 60);
    scene_.lamps = {{.pos = {-5, 2, 3}, .color = Color{"#ff8020"}, .power = 6.0F, .reach = 20.0F, .shadow = true},
                    {.pos = {6, 0, 2.5F}, .power = 4.0F, .reach = 20.0F, .shadow = true},
                    {.pos = {16, 5, 2}, .power = 2.0F}};
    const auto is = shoot({320, 180});
    EXPECT_LT(wrong(is, expected(), "lit", 0.03F), 5.0F) << "Only edges can be different.";
    for (auto& lamp : scene_.lamps) {
        lamp.shadow = false;
    }
    EXPECT_GT(wrong(is, expected(), "lit", 0.03F), 40.0F) << "Or this test would not see it.";
}

TEST_F(LampShadowsTest, OnlySidesInWhichSomethingMovesAreDrawnAgain) {
    addLook({.albedo = {0.7F, 0.7F, 0.7F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({-3, 0, 1}, {0.5F, 0.5F, 1}, 0);
    box({3, 0, 1}, {0.5F, 0.5F, 1}, 0);
    box({0, 40, 1}, {0.5F, 0.5F, 1}, 0);
    scene_.lamps = {{.pos = {0, 0, 1.5F}, .power = 5.0F, .reach = 12.0F, .shadow = true}};
    EXPECT_EQ(draws(), 6U);
    EXPECT_EQ(draws(), 0U);
    scene_.camera = gameCamera({0.5F, 0.2F, 0});
    scene_.lamps[0].power = 6.0F;
    EXPECT_EQ(draws(), 0U);

    scene_.models[3].place = cook::Transform{.position = {1, 40, 1}};
    EXPECT_EQ(draws(), 0U) << "The light does not get there.";
    scene_.models[2].place = cook::Transform{.position = {3, 0.1F, 1}, .scale = {0.5F, 0.5F, 1}};
    EXPECT_EQ(draws(), 1U) << "It is only on the right.";
    EXPECT_EQ(draws(), 0U);
    EXPECT_EQ(wrongNow(), 0.0F);

    scene_.models[1].flash = Color::WHITE;
    EXPECT_EQ(draws(), 0U) << "Its shadow stays the same when somebody is hit.";
    std::swap(scene_.models[1], scene_.models[2]);
    EXPECT_EQ(draws(), 0U) << "Their order says nothing.";
    scene_.models.erase(scene_.models.begin() + 1);
    EXPECT_EQ(draws(), 1U);
    EXPECT_EQ(wrongNow(), 0.0F);
}

// Pictures are at any time between two steps of the game, and things come in any order.
TEST_F(LampShadowsTest, WhatStandsStillIsNotDrawnAgain) {
    addBoxes(6, 60);
    scene_.lamps = {{.pos = {-5, 2, 3}, .power = 6.0F, .reach = 20.0F, .shadow = true}, {.pos = {6, 0, 2.5F}, .power = 4.0F, .reach = 20.0F, .shadow = true}};
    EXPECT_GT(draws(), 6U);
    for (const f32 alpha : {0.1F, 0.25F, 0.375F, 0.7F, 0.9F}) {
        std::ignore = shoot({320, 180}, alpha);
        EXPECT_EQ(renderer_.lamp_shadows_.drawn_, 0U) << "at " << alpha;
    }
    std::ranges::reverse(scene_.models);
    EXPECT_EQ(draws(), 0U);
}

TEST_F(LampShadowsTest, AMaterialThatBecomesGlassHasNoShadow) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    const auto become = [&](const std::string& alpha) {
        files_.write("pane.lua", "return { alpha = \"" + alpha + "\" }");
        tell();
        settle();
    };
    become("opaque");
    const LiveMeshPtr pane = liveBox(Assets::i().material("pane"));
    settle();
    scene_.models.push_back({.live = pane, .place = cook::Transform{.position = {0, 0, 2}}});
    scene_.lamps = {{.pos = {0, 0, 5}, .power = 20.0F, .reach = 30.0F, .shadow = true}};
    for (int i = 0; i < 40 && (!pane->buffer_ || !pane->buffer_->ready()); ++i) {
        std::ignore = shoot({320, 180});
    }
    const vec3f beside{3, 0, 0};
    const vec3f below{0, -0.4F, 0};
    const auto part = [&] {
        const auto shot = shoot({320, 180});
        return lightAt(shot, below) / lightAt(shot, beside);
    };
    EXPECT_LT(part(), 0.01F);
    EXPECT_EQ(draws(), 0U);
    become("blend");
    EXPECT_GT(part(), 0.8F);
    become("opaque");
    EXPECT_LT(part(), 0.01F);
}

// The ground is dug away while nobody looks. What comes instead can get the same memory.
TEST_F(LampShadowsTest, NothingIsTakenForWhatWasThereBefore) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    const auto material = Assets::i().material("box0.glb#Look");
    settle();
    const std::vector<Lamp> lamps{{.pos = {0, 0, 5}, .power = 20.0F, .reach = 30.0F, .shadow = true}};
    scene_.models.push_back({.place = cook::Transform{.position = {0, 0, 2}}});
    for (u32 i = 0; i < 12; ++i) {
        scene_.models.back().live = nullptr;
        scene_.lamps.clear();
        const auto one = scene_.models.back();
        scene_.models.pop_back();
        for (u32 k = 0; k < 6; ++k) {
            std::ignore = shoot({320, 180});
        }
        scene_.models.push_back(one);
        const LiveMeshPtr live = liveBox(material, vec3f{i % 2 == 0 ? 1.0F : 3.0F});
        scene_.models.back().live = live;
        for (int k = 0; k < 40 && (!live->buffer_ || !live->buffer_->ready()); ++k) {
            std::ignore = shoot({320, 180});
        }
        scene_.lamps = lamps;
        ASSERT_EQ(wrongNow(), 0.0F) << i;
    }
}

// Its joints say where it is, so each picture needs a new shadow, but only on its side.
TEST_F(LampShadowsTest, CharactersThrowTheShadowOfTheirPose) {
    addLook({.albedo = {0.8F, 0.8F, 0.8F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    auto& thing =
        scene_.models.emplace_back(SceneModel{.model = model("robot.glb", robot(materialOf(looks_[0]))), .place = cook::Transform{.position = {4, 0, 1}}});
    thing.anim.play(Assets::i().clip("robot.glb#Walk"));
    settle();
    scene_.lamps = {{.pos = {0, 0, 3}, .power = 20.0F, .reach = 30.0F, .shadow = true}};
    std::ignore = shoot({320, 180});
    for (u32 i = 0; i < 3; ++i) {
        thing.anim.advance(0.25F);
        std::ignore = shoot({320, 180});
        EXPECT_GT(renderer_.lamp_shadows_.drawn_, 0U);
        EXPECT_LT(renderer_.lamp_shadows_.drawn_, 4U);
    }
    const auto is = shoot({320, 180});
    stage_.box(vec3f{4, 0, 1} + vec3f{3, 0, 0}, vec3f{1}, looks_[0]);
    EXPECT_LT(wrong(is, expected(), "lit", 0.03F), 5.0F);
}

TEST_F(LampShadowsTest, HolesAreInTheShadowAndGlassHasNone) {
    addLook({.albedo = {1, 1, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    auto leaf = squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}},
                        R"("name":"Leaf","alphaMode":"MASK","pbrMetallicRoughness":{"baseColorTexture":{"index":0}})");
    std::vector<vec4u8> pixels;
    pixels.reserve(usize{64} * 64);
    for (u32 i = 0; i < 64 * 64; ++i) {
        pixels.emplace_back(255, 255, 255, i % 64 < 32 ? 255 : 0);
    }
    leaf.addPicture(png({64, 64}, pixels));
    const auto glass = squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}},
                               R"("name":"Glass","alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[1,1,1,0.5]})");
    // The camera looks from below them, and the lamp is above.
    scene_.models.push_back({.model = model("leaf.glb", leaf), .place = cook::Transform{.position = {0, 0, 28}, .scale = vec3f{1}}});
    scene_.models.push_back({.model = model("glass.glb", glass), .place = cook::Transform{.position = {0, 0, 27}, .scale = vec3f{3}}});
    scene_.lamps = {{.pos = {0, 0, 32}, .power = 1000.0F, .reach = 200.0F, .shadow = true}};
    const auto shot = shoot({320, 180});
    const f32 beside = lightAt(shot, {12, 0, 0});
    EXPECT_GT(beside, 0.3F);
    EXPECT_LT(lightAt(shot, {-4, 0, 0}), 0.01F);
    EXPECT_NEAR(lightAt(shot, {4, 0, 0}), beside, 0.2F * beside) << "The hole";
    EXPECT_EQ(draws(), 0U) << "Holes do not move.";
}

// The lamp is in the bowl of a brazier, and still lights the ground around it. In the light of others that is a thing like all others.
TEST_F(LampShadowsTest, WhatHoldsALampIsOnlyInTheWayOfOthers) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    const Lamp own{.pos = {0, 0, 1.7F}, .power = 5.0F, .reach = 20.0F, .size = 0.3F, .shadow = true};
    const Lamp other{.pos = {-6, 0, 2.5F}, .power = 20.0F, .reach = 20.0F, .shadow = true};
    const vec3f beside{1.2F, 0, 0};
    const auto light = [&](const Lamp& lamp) {
        scene_.lamps = {lamp};
        return lightAt(shoot({320, 180}), beside);
    };
    const f32 of_own = light(own);
    const f32 of_other = light(other);
    box({0, 0, 0.75F}, {0.6F, 0.6F, 0.75F}, 0);
    EXPECT_LT(light(own), 0.01F * of_own);
    scene_.models.back().holds_lamp = true;
    EXPECT_NEAR(light(own), of_own, 0.02F * of_own);
    EXPECT_LT(light(other), 0.01F * of_other);
}

// A flame with a lamp in it: it is seen, and that is all. The lamp does the rest, and nothing counts twice.
TEST_F(LampShadowsTest, AFlameIsNotInTheWayOfItsLamp) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    addLook({.albedo = {0, 0, 0}, .emission = {8, 4, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.lamps = {{.pos = {0, 0, 2}, .power = 5.0F, .reach = 20.0F, .shadow = true}};
    for (const auto* const quality : {"OFF", "MEDIUM"}) {
        indirect(quality);
        const auto without = shoot({320, 180});
        box({0, 0, 2}, vec3f{0.3F}, 1);
        scene_.models.back().is_lamp = true;
        const auto with = shoot({320, 180});
        scene_.models.back().is_lamp = false;
        const auto wall = shoot({320, 180});
        scene_.models.pop_back();
        EXPECT_NEAR(with.at("emission", pixelOf({0, 0, 2})).r, 8.0F, 0.1F);
        for (const vec3f pos : {vec3f{3, 0, 0}, vec3f{-5, 2, 0}, vec3f{0, -4, 0}}) {
            EXPECT_NEAR(lightAt(with, pos), lightAt(without, pos), 0.02F * lightAt(without, pos)) << quality << fmt::format(" at {}", pos);
            EXPECT_GT(std::abs(lightAt(wall, pos) - lightAt(without, pos)), 0.2F * lightAt(without, pos)) << quality << fmt::format(" at {}", pos);
        }
    }
    indirect("OFF");  // The sun does not know it either.
    scene_.lamps.clear();
    scene_.day.sun_power = 1.0F;
    scene_.day.sun_dir = {1, 0, 1};
    box({4, 0, 4}, vec3f{0.5F}, 1);
    EXPECT_LT(lightAt(shoot({320, 180}), {0, 0, 0}), 0.01F);
    scene_.models.back().is_lamp = true;
    EXPECT_GT(lightAt(shoot({320, 180}), {0, 0, 0}), 0.2F);
}

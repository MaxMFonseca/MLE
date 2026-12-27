#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <vector>

#include "SceneTest.h"

// Turned, stretched, one behind the other, and many of the same model
TEST_F(SceneTest, ModelsAreWhereTheyBelong) {
    addBoxes(3, 60);
    std::ignore = shoot({320, 180});  // In the first picture everything counts as something that moves.
    const auto is = shoot({320, 180});
    const auto should = expected();
    EXPECT_LT(wrong(is, should, "depth", 1e-6F), 2.0F);
    EXPECT_LT(wrong(is, should, "albedo", 0.01F), 2.0F);
    EXPECT_LT(wrong(is, should, "normal", 0.01F), 2.0F);
    EXPECT_LT(wrong(is, should, "emission", 0.02F), 2.0F);
    EXPECT_LT(wrong(is, should, "extra", 0.01F), 2.0F);
}

TEST_F(SceneTest, SunLampsAndSkyLightThem) {
    addBoxes(4, 60);
    scene_.lamps = {{.pos = {-5, 2, 3}, .color = Color{"#ff8020"}, .power = 3.0F}, {.pos = {16, 0, 2}, .power = 2.0F}};
    EXPECT_LT(wrong(shoot({320, 180}), expected(), "lit", 0.02F), 10.0F) << "Only edges can be different.";
    scene_.day.sun_power = 0.0F;
    EXPECT_LT(wrong(shoot({320, 180}), expected(), "lit", 0.02F), 2.0F);
}

// The scene gives the cascades what they need, and nothing is counted twice.
TEST_F(SceneTest, IndirectLightTakesThePlaceOfTheSameLightEverywhere) {
    addBoxes(5, 25);
    box({4, 6.5F, 2}, {3, 0.5F, 2}, 0);  // A wall that gets light from the ground outside of the picture
    box({-4, -6, 1}, {3, 0.5F, 1}, 0);
    scene_.lights = {{.center = {16.5F, 1, 1.5F}, .half_width = 0.4F, .half_height = 0.4F, .intensity = {20, 9, 3}}};
    indirect("LOW");  // Not what it had at the start
    scene_.camera = gameCamera({1.7F, -0.6F, 0});
    std::ignore = shoot({640, 360});  // Its grid sticks to the ground, so it depends on where the camera has been.
    scene_.camera = gameCamera();
    const auto is = shoot({640, 360});
    const auto should = expected(GiQuality::LOW);
    EXPECT_GT(view_.guard, 0.0F) << "Light from things that are just outside";
    EXPECT_LT(wrong(is, should, "lit", 0.002F), 2.0F);
    EXPECT_GT(wrong(expected(), should, "lit", 0.03F), 200.0F) << "Or this test would not see it.";
}

// Metal has no matte color: what the eye sees of it comes from where a mirror would show it.
TEST_F(SceneTest, MetalShowsTheLightThatIsOnTheOtherSide) {
    indirect("MEDIUM");
    addLook({.albedo = vec3f{0.9F}, .roughness = 0.4F, .metal = 1.0F});
    addLook({.albedo = vec3f{0.9F}, .roughness = 0.4F});
    addLook({.albedo = vec3f{0.0F}, .emission = vec3f{8.0F}, .occluder = OCCLUDER_NORMAL});
    scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F, .ground_power = 0.0F};
    scene_.camera = gameCamera({0, 0, 0}, 0.9F);
    const auto light = [&](u32 floor, f32 y) {
        scene_.models.clear();
        box({0, 0, -1}, {100, 100, 1}, floor, glm::identity<quat>(), true);
        box({0, y, 1.5F}, {1.0F, 0.3F, 1.5F}, 2);
        return shoot({640, 360}).at("lit", pixelOf({0, 0, 0})).g;
    };
    EXPECT_NEAR(light(1, 4) / light(1, -4), 1.0F, 0.2F) << "Paint is the same from both sides.";
    EXPECT_GT(light(0, 4), 3.0F * light(0, -4)) << "Behind it, and next to the camera";
    EXPECT_GT(light(0, 4), light(1, 4)) << "It sends less light to other sides.";
}

// In a world that is as bright everywhere, nobody can see how smooth something is.
TEST_F(SceneTest, MetalHasItsOwnColorInEvenLight) {
    const vec3f gold{1.0F, 0.71F, 0.29F};
    scene_.day = {.sun_power = 0.0F, .sky_power = 0.5F, .ground_color = Color::WHITE, .ground_power = 0.5F};
    scene_.camera = gameCamera({0, 0, 0}, 0.9F);
    addLook({.albedo = vec3f{0.0F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    for (u32 i = 0; i < 3; ++i) {
        addLook({.albedo = gold, .roughness = 0.1F + (0.45F * as<f32>(i)), .metal = 1.0F});
        box({(5.0F * as<f32>(i)) - 5.0F, 0, 8}, {2, 2, 0.2F}, i + 1);
    }
    for (const char* quality : {"OFF", "MEDIUM"}) {
        indirect(quality);
        const auto shot = shoot({640, 360});
        for (const f32 x : {-5.0F, 0.0F, 5.0F}) {
            const vec3f is = vec3f{shot.at("lit", pixelOf({x, 0, 8.2F}))};
            EXPECT_TRUE(near(is / 0.5F, gold, 0.06F)) << quality << fmt::format(" {}: {}", x, is);
        }
    }
}

// A number that makes no sense counts as no light, and does no harm to the light of others.
TEST_F(SceneTest, LightThatMakesNoSenseIsNone) {
    indirect("MEDIUM");
    addLook({.albedo = {1, 1, 1}});
    addLook({.emission = {5, 5, 5}, .occluder = OCCLUDER_NORMAL});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({0, 0, 1}, {0.5F, 0.5F, 0.5F}, 1);
    const f32 nan = std::nanf("");
    scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F, .ground_power = 0.0F};
    const auto should = shoot({160, 90});
    scene_.day = {.sun_power = nan, .sky_power = nan, .ground_power = nan};
    scene_.lights = {{.center = {25, 0, 1}, .half_width = 0.4F, .half_height = 0.4F, .intensity = {nan, 1, 1}}};
    EXPECT_EQ(wrong(shoot({160, 90}), should, "lit", 1e-3F), 0.0F);
    EXPECT_GT(should.at("lit", should.size / 2U + vec2u{12, 0}).g, 0.01F) << "Light of the flame";
}

TEST_F(SceneTest, TheGroundIsKnownByItsDepth) {
    addBoxes(6, 30);
    const auto shot = shoot({160, 90});
    u32 ground = 0;
    for (u32 i = 0; i < shot.images.at("depth").size(); ++i) {
        const f32 depth = shot.images.at("depth")[i].x;
        const f32 of_ground = shot.images.at("ground")[i].x;
        EXPECT_GT(of_ground, 0.0F);
        ground += depth == of_ground ? 1 : 0;
    }
    EXPECT_GT(ground, 1000U);
    EXPECT_LT(ground, shot.images.at("depth").size() - 1000);

    EXPECT_NEAR(renderer_.ground_.distance(), DISTANCE, 0.01F);
    scene_.camera = gameCamera({0, 0, 5});
    scene_.ground = 5;
    std::ignore = shoot({160, 90});
    EXPECT_NEAR(renderer_.ground_.distance(), DISTANCE, 0.01F) << "It can be in another height.";
}

// Between two steps of the game the picture shows everything on its way, the camera too.
TEST_F(SceneTest, EverythingMovesSmoothly) {
    addLook({.albedo = {1, 0, 0}});
    const cook::Transform before{.position = {-4, 0, 1}, .scale = vec3f{0.5F}};
    const cook::Transform now{.position = {4, 0, 1}, .rotation = glm::angleAxis(1.0F, vec3f{0, 0, 1}), .scale = vec3f{1.5F}};
    auto& thing = scene_.models.emplace_back(SceneModel{.model = boxes_[0], .place = before});
    thing.place.move(now);
    scene_.camera.move(gameCamera({0, 2, 0}));
    const auto is = shoot({160, 90}, 0.25F);

    scene_.camera = gameCamera({0, 0.5F, 0});
    thing.place = cook::Transform{.position = {-2, 0, 1}, .rotation = glm::angleAxis(0.25F, vec3f{0, 0, 1}), .scale = vec3f{0.75F}};
    const auto should = shoot({160, 90});
    EXPECT_LT(wrong(is, should, "depth", 1e-6F), 1.0F);
    EXPECT_GT(should.at("depth", {80 - 11, 45 + 3}).x, 0.0F);
}

TEST_F(SceneTest, WhatMovesIsKnown) {
    addLook({});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({-3, 0, 1}, vec3f{1.0F}, 0);
    box({3, 0, 1}, vec3f{1.0F}, 0);
    constexpr std::array PIXELS{vec2u{80, 10}, vec2u{65, 43}, vec2u{95, 43}};
    const auto moving = [&](const SceneShot& shot) {
        std::array<bool, 3> ret{};
        std::ranges::transform(PIXELS, ret.begin(), [&](vec2u pixel) { return shot.motion(pixel) != vec2f{0.0F}; });
        return ret;
    };
    EXPECT_EQ(moving(shoot({160, 90})), (std::array{true, true, true}));  // Nobody knows them yet.
    EXPECT_EQ(moving(shoot({160, 90})), (std::array{false, false, false}));
    auto& place = scene_.models[2].place;
    place.move(cook::Transform{.position = {3, 0.5F, 1}});
    EXPECT_EQ(moving(shoot({160, 90}, 0.5F)), (std::array{false, false, true}));
    EXPECT_EQ(moving(shoot({160, 90}, 1.0F)), (std::array{false, false, true}));
    EXPECT_EQ(moving(shoot({160, 90}, 1.0F)), (std::array{false, false, false}));
    std::swap(scene_.models[1], scene_.models[2]);  // Their order doesn't matter, nor does the camera.
    scene_.camera.move(gameCamera({0.1F, 0, 0}));
    EXPECT_EQ(moving(shoot({160, 90})), (std::array{false, false, false}));
}

// The memory for steady edges and light doesn't know them.
TEST_F(SceneTest, WhatMovesLeavesNoTrail) {
    indirect("MEDIUM");
    remembers_ = true;
    addLook({.albedo = {0.4F, 0.4F, 0.4F}});
    addLook({.albedo = {0.9F, 0.1F, 0.1F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({-4, 0, 1}, {0.7F, 0.7F, 1}, 1);
    box({5, 0, 1}, {0.7F, 0.7F, 1}, 1);
    scene_.day.sun_power = 0.0F;  // Its shadow may take a few pictures.
    SceneShot is;
    for (u32 i = 0; i < 12; ++i) {
        auto& place = scene_.models[1].place;
        place.move(cook::Transform{.position = {-4.0F + (0.3F * as<f32>(i)), 0, 1}, .scale = {0.7F, 0.7F, 1}});
        scene_.camera.move(gameCamera({0.05F * as<f32>(i), 0, 0}));
        is = shoot({320, 180});
    }
    remembers_ = false;
    const auto should = shoot({320, 180});
    EXPECT_LT(wrong(is, should, "lit", 0.05F), 0.3F);
}

// Pictures of a material: holes, both sides, bumps, and what the numbers are multiplied with
TEST_F(SceneTest, MaterialsLookAsTheySay) {
    const auto picture = [](Glb& glb, const std::function<vec4u8(vec2u)>& pixel) {
        std::vector<vec4u8> pixels;
        pixels.reserve(usize{64} * 64);
        for (u32 i = 0; i < 64 * 64; ++i) {
            pixels.push_back(pixel({i % 64, i / 64}));
        }
        return glb.addPicture(png({64, 64}, pixels));
    };
    auto glb = squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}},
                       R"("name":"Leaf","alphaMode":"MASK","alphaCutoff":0.5,"doubleSided":true,"emissiveFactor":[1,1,1],"emissiveTexture":{"index":3},
        "normalTexture":{"index":1},"occlusionTexture":{"index":2},"pbrMetallicRoughness":
        {"baseColorTexture":{"index":0},"baseColorFactor":[0.5,1,1,1],"metallicFactor":0.5,"roughnessFactor":0.5,"metallicRoughnessTexture":{"index":2}})");
    picture(glb, [](vec2u at) { return vec4u8{255, 255, 255, at.x < 32 ? 255 : 0}; });
    picture(glb, [](vec2u at) { return at.y < 32 ? vec4u8{218, 128, 218, 255} : vec4u8{128, 218, 218, 255}; });  // 45 degrees to the right, and up
    picture(glb, [](vec2u) { return vec4u8{51, 204, 102, 255}; });
    picture(glb, [](vec2u at) { return vec4u8{0, at.y < 32 ? 255 : 0, 0, 255}; });
    addLook({.albedo = {0, 0, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.models.push_back({.model = model("leaf.glb", glb), .place = cook::Transform{.position = {0, 0, 2}, .scale = vec3f{6}}});
    scene_.camera = gameCamera({0, 0, 2}, 1.57F);
    scene_.day.sun_dir = {0, 0, 1};
    scene_.day.sky_power = 0;
    scene_.day.ground_power = 0;
    const auto seen = [&](const SceneShot& shot, const std::string& image, vec3f pos) { return vec3f{shot.at(image, pixelOf(pos))}; };

    const auto front = shoot({320, 180});
    const vec3f upper{-3, 3, 2};
    EXPECT_TRUE(near(seen(front, "albedo", upper), {0.735F, 1, 1})) << "as sRGB";
    EXPECT_NEAR(front.at("albedo", pixelOf(upper)).a, 0.2F, 0.01F) << "Red of the third picture is occlusion.";
    EXPECT_NEAR(front.at("normal", pixelOf(upper)).z, 0.4F, 0.01F) << "Green is roughness.";
    EXPECT_NEAR(front.at("extra", pixelOf(upper)).x, 0.2F, 0.01F) << "Blue is metal.";
    EXPECT_NEAR(front.at("extra", pixelOf(upper)).y, 1.0F, 0.01F) << "All of its light is for its surroundings too.";
    EXPECT_TRUE(near(seen(front, "emission", upper), {0, 1, 0}));
    EXPECT_TRUE(near(seen(front, "emission", {-3, -3, 2}), {0, 0, 0}));
    const f32 half = std::numbers::sqrt2_v<f32> / 2.0F;
    EXPECT_TRUE(near(front.normal(pixelOf(upper)), {half, 0, half}));
    EXPECT_TRUE(near(front.normal(pixelOf({-3, -3, 2})), {0, half, half}));
    EXPECT_TRUE(near(seen(front, "albedo", {3, 3, 2}), {0, 0, 1})) << "Somebody sees the ground through the hole,";
    EXPECT_GT(seen(front, "lit", {3, 3, 0}).b, 0.4F) << "and the sun gets there,";

    // From the other side it is the same leaf, with its normal turned around.
    scene_.models.back().place = cook::Transform{.position = {0, 0, 2}, .rotation = glm::angleAxis(std::numbers::pi_v<f32>, vec3f{0, 1, 0}), .scale = vec3f{6}};
    const auto back = shoot({320, 180});
    EXPECT_TRUE(near(seen(back, "albedo", {3, 3, 2}), {0.735F, 1, 1}));
    EXPECT_TRUE(near(back.normal(pixelOf({3, 3, 2})), {half, 0, half}));
}

// Each part has its own pipeline. What is stretched along one axis has other normals than its corners say.
TEST_F(SceneTest, OneModelCanHaveManyMaterials) {
    Glb glb;
    const std::vector<Square> flat{{.middle = {-1, 0, 0}, .right = {0.5F, 0, 0}, .down = {0, -1, 0}}};
    const std::vector<Square> steep{{.middle = {1, 0, 0}, .right = {0.5F, 0, 0.5F}, .down = {0, -1, 0}},
                                    {.middle = {0, 3, 0}, .right = {0.5F, 0, 0}, .down = {0, -1, 0}}};
    glb.addMesh({addSquares(glb, flat, R"("name":"Red","alphaMode":"MASK","pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]})"),
                 addSquares(glb, steep, R"("name":"Blue","pbrMetallicRoughness":{"baseColorFactor":[0,0,1,1]})")});
    glb.addNode(R"("name":"Both","mesh":0)");
    scene_.models.push_back({.model = model("both.glb", glb), .place = cook::Transform{.scale = {3, 2, 1}}});
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(vec3f{shot.at("albedo", pixelOf({-3, 0, 0}))}, {1, 0, 0}));
    EXPECT_TRUE(near(shot.normal(pixelOf({-3, 0, 0})), {0, 0, 1}));
    EXPECT_TRUE(near(vec3f{shot.at("albedo", pixelOf({3, 0, 0}))}, {0, 0, 1}));
    EXPECT_TRUE(near(vec3f{shot.at("albedo", pixelOf({0, 6, 0}))}, {0, 0, 1}));
    EXPECT_TRUE(near(shot.normal(pixelOf({3, 0, 0})), glm::normalize(vec3f{-1, 0, 3})));
}

// Players can tell each other apart, and they are still one draw.
TEST_F(SceneTest, EachThingHasItsOwnColors) {
    Glb glb;
    const auto square = [](f32 x) { return std::vector<Square>{{.middle = {x, 0, 0}, .right = {0.5F, 0, 0}, .down = {0, -1, 0}}}; };
    glb.addMesh({addSquares(glb, square(-1), R"("name":"Hair","pbrMetallicRoughness":{"baseColorFactor":[0.5,1,1,1]})"),
                 addSquares(glb, square(0), R"("name":"Eyes")"), addSquares(glb, square(1), R"("name":"Skin")")});
    glb.addNode(R"("name":"Witch","mesh":0)");
    Sources sources{.files = {{"witch.glb", glb.bytes()}}};
    sources.write("witch.glb.lua", R"(return { materials = { Hair = "materials/hair", Eyes = "materials/eyes" } })");
    files_.write("materials/hair.lua", R"(return { from = "witch.glb#Hair", thing_color = 1 })");
    files_.write("materials/eyes.lua", R"(return { thing_color = 4 })");
    write("witch.glb", sources);
    tell();
    const auto witch = Assets::i().model("witch.glb");
    settle();
    ASSERT_TRUE(witch.ready());
    const Color hair{200U, 30U, 90U};
    const Color eyes{12U, 34U, 56U};
    scene_.models.push_back({.model = witch, .place = cook::Transform{.position = {-4, 0, 0}}, .colors = {hair, Color{1.0F, 0.0F, 0.0F}, {}, eyes}});
    scene_.models.push_back({.model = witch, .place = cook::Transform{.position = {4, 0, 0}}});
    const auto shot = shoot({320, 180});
    EXPECT_EQ(renderer_.batches_.size(), 2) << "One for the picture and one for the shadow";
    const auto look = [&](f32 x) { return vec3f{shot.at("albedo", pixelOf({x, 0, 0}))}; };
    const f32 half = Color{vec4f{0.5F}}.toSRGB().r;
    constexpr f32 STEP = 1.01F / 255.0F;
    EXPECT_TRUE(near(look(-5), vec3f{Color{hair.toLinear() * vec4f{0.5F, 1, 1, 1}}.toSRGB()}, STEP));
    EXPECT_TRUE(near(look(-4), vec3f{eyes}, STEP));
    EXPECT_TRUE(near(look(-3), {1, 1, 1}, STEP)) << "Skin does not ask for a color.";
    EXPECT_TRUE(near(look(3), {half, 1, 1}, STEP));
    EXPECT_TRUE(near(look(4), {1, 1, 1}, STEP));

    // While the game runs, the hair becomes something else.
    files_.write("materials/hair.lua", R"(return { tint = "#00FF00" })");
    tell();
    settle();
    EXPECT_TRUE(near(vec3f{shoot({320, 180}).at("albedo", pixelOf({-5, 0, 0}))}, {0, 1, 0}, STEP));
}

// Alpha is the strength of a flash. Without any, or when it is no number, it is as if there was no flash.
TEST_F(SceneTest, AFlashWithoutStrengthIsNone) {
    addBoxes(5, 20);
    std::ignore = shoot({320, 180});  // After this one everything stands.
    const auto should = shoot({320, 180});
    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    const f32 endless = std::numeric_limits<f32>::infinity();
    for (const f32 strength : {0.0F, -1.0F, nan, endless, -endless}) {
        for (auto& one : scene_.models) {
            one.flash = Color{1.0F, 0.0F, 0.0F, strength};
        }
        const auto is = shoot({320, 180});
        for (const auto* const image : {"albedo", "normal", "emission", "extra", "lit", "seen"}) {
            EXPECT_TRUE(is.images.at(image) == should.images.at(image)) << image << " with " << strength;
        }
    }
    for (auto& one : scene_.models) {
        one.flash = Color{nan, 1.0F, endless, 1.0F};
    }
    EXPECT_TRUE(near(vec3f{shoot({320, 180}).at("albedo", pixelOf({0, 0, 0}))}, {0, 1, 0}));
}

// It gives light of its own, or a white flash would be dark grey at night.
TEST_F(SceneTest, AFlashIsAColorAndItsLight) {
    addLook({.albedo = {0.02F, 0.01F, 0.03F}});
    addLook({.albedo = {0.9F, 0.8F, 0.7F}, .emission = {0.25F, 0.5F, 1.0F}, .metal = 0.5F});
    box({-3, 0, 1}, {1, 1, 1}, 0);
    box({3, 0, 1}, {1, 1, 1}, 1);
    const Color gold{255U, 200U, 60U};
    const vec3f color{gold.toLinear()};
    const auto flash = [&](f32 strength) {
        for (auto& one : scene_.models) {
            one.flash = gold.withA(strength);
        }
        return shoot({320, 180});
    };
    constexpr f32 STEP = 1.01F / 255.0F;
    const auto before = flash(0.0F);
    const auto full = flash(1.0F);
    const auto half = flash(0.5F);
    const std::array places{pixelOf({-3, 0, 2}), pixelOf({3, 0, 2})};
    const f32 light = full.at("emission", places[0]).r / color.r;
    EXPECT_GT(light, 1.0F) << "Brighter than white paper in the sun";
    for (usize i = 0; i < places.size(); ++i) {
        const auto at = [&](const SceneShot& shot, const char* image) { return vec3f{shot.at(image, places[i])}; };
        EXPECT_TRUE(near(at(full, "albedo"), vec3f{gold}, STEP)) << i;
        EXPECT_TRUE(near(at(full, "emission"), color * light, 0.02F)) << i;
        EXPECT_TRUE(near(at(half, "albedo"), vec3f{Color{glm::mix(looks_[i].albedo, color, 0.5F)}.toSRGB()}, STEP)) << i << ": the middle of linear colors";
        EXPECT_TRUE(near(at(half, "emission"), glm::mix(looks_[i].emission, color * light, 0.5F), 0.02F)) << i;
        EXPECT_EQ(at(full, "normal"), at(before, "normal")) << i;
        EXPECT_EQ(full.at("extra", places[i]).x, before.at("extra", places[i]).x) << i << ": metal";
    }
    // What glows itself gives its surroundings half as much light at half the strength, and nothing of the flash.
    const auto given = [&](const SceneShot& shot) { return glm::dot(vec3f{shot.at("emission", places[1])}, vec3f{1.0F}) * shot.at("extra", places[1]).y; };
    EXPECT_NEAR(given(half), 0.5F * given(before), 0.02F);
    EXPECT_EQ(given(full), 0.0F);
}

// Ten slimes of which one is hit are still one draw.
TEST_F(SceneTest, EachThingHasItsOwnFlash) {
    addLook({.albedo = {0.5F, 0.1F, 0.1F}});
    for (u32 i = 0; i < 10; ++i) {
        box({(1.5F * as<f32>(i)) - 6.75F, 0, 1}, {0.5F, 0.5F, 1}, 0);
    }
    scene_.models[4].flash = Color::WHITE;
    const auto shot = shoot({320, 180});
    EXPECT_EQ(renderer_.batches_.size(), 2) << "One for the picture and one for the shadow";
    for (u32 i = 0; i < 10; ++i) {
        const bool is_white = near(vec3f{shot.at("albedo", pixelOf({(1.5F * as<f32>(i)) - 6.75F, 0, 2}))}, {1, 1, 1});
        EXPECT_EQ(is_white, i == 4) << i;
    }
}

TEST_F(SceneTest, WhatSomebodyHoldsDoesNotFlashWithHim) {
    addLook({.albedo = {0.5F, 0.1F, 0.1F}});
    box({-3, 0, 1}, {1, 1, 1}, 0);
    scene_.models.push_back({.model = boxes_[0], .place = cook::Transform{.position = {4, 0, 0}}, .held_by = 0});
    scene_.models[0].flash = Color::WHITE;
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(vec3f{shot.at("albedo", pixelOf({-3, 0, 2}))}, {1, 1, 1}));
    EXPECT_FALSE(near(vec3f{shot.at("albedo", pixelOf({1, 0, 2}))}, {1, 1, 1}, 0.2F));
}

// Everybody sees who is hit in the night, but it is no lamp: a light around it for a few pictures would flicker.
TEST_F(SceneTest, AFlashAtNightLightsNothingElse) {
    indirect("MEDIUM");
    addLook({.albedo = {1, 1, 1}});
    addLook({.albedo = {0.02F, 0.01F, 0.03F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({0, 0, 1}, {1, 1, 1}, 1);
    scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F, .ground_power = 0.0F};
    for (const f32 strength : {1.0F, 0.75F, 0.5F, 0.25F}) {
        scene_.models[1].flash = Color::WHITE.withA(strength);
        const auto shot = shoot({320, 180});
        EXPECT_GT(shot.at("seen", pixelOf({0, 0, 2})).g, strength) << strength;
        f32 most = 0.0F;
        for (const vec3f place : {vec3f{1.3F, 0, 0}, vec3f{-1.3F, 0, 0}, vec3f{0, -1.3F, 0}, vec3f{2.5F, 0, 0}}) {
            most = std::max(most, shot.at("seen", pixelOf(place)).g);
        }
        EXPECT_LT(most, 0.001F) << strength;
    }
}

// The shadow of a leaf has holes, and something that nobody sees throws one.
TEST_F(SceneTest, ShadowsHaveTheShapeOfTheirThings) {
    addLook({.albedo = {1, 1, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    auto glb = squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}},
                       R"("name":"Leaf","alphaMode":"MASK","pbrMetallicRoughness":{"baseColorTexture":{"index":0}})");
    std::vector<vec4u8> pixels;
    pixels.reserve(usize{64} * 64);
    for (u32 i = 0; i < 64 * 64; ++i) {
        pixels.emplace_back(255, 255, 255, i % 64 < 32 ? 255 : 0);
    }
    glb.addPicture(png({64, 64}, pixels));
    // It is far to the right, and the sun is low there.
    scene_.models.push_back({.model = model("leaf.glb", glb), .place = cook::Transform{.position = {40, 0, 40}, .scale = vec3f{4}}});
    scene_.day = {.sun_dir = {1, 0, 1}, .sun_power = 1.0F, .sky_power = 0.0F};
    scene_.heights = {0, 41};
    const auto shot = shoot({320, 180});
    const auto light_at = [&](vec3f pos) { return shot.at("lit", pixelOf(pos)).g; };
    EXPECT_LT(light_at({-2, 0, 0}), 0.01F);
    EXPECT_GT(light_at({2, 0, 0}), 0.5F) << "The hole";
    EXPECT_GT(light_at({-6, 0, 0}), 0.5F);
}

TEST_F(SceneTest, ARoofThatNobodySeesThrowsAShadow) {
    addLook({.albedo = {1, 1, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.day = {.sun_dir = {0, 0, 1}, .sun_power = 1.0F, .sky_power = 0.0F};
    scene_.lamps = {{.pos = {8, 0, 6}, .power = 100.0F, .reach = 20.0F, .size = 0.1F, .shadow = true}};
    addLook({.albedo = {1, 0, 0}});
    box({0, 0, 3}, {2, 2, 0.1F}, 1);
    const auto seen_roof = shoot({320, 180});
    scene_.models.back().only_shadow = true;
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(vec3f{seen_roof.at("albedo", pixelOf({0, 0, 3.1F}))}, {1, 0, 0}));
    EXPECT_TRUE(near(vec3f{shot.at("albedo", pixelOf({0, 0, 3.1F}))}, {1, 1, 1}));
    // The sun throws the one, and the lamp the other.
    for (const vec3f place : {vec3f{1.5F, -1.5F, 0}, vec3f{-9, 0, 0}, vec3f{5, 0, 0}}) {
        const f32 light = shot.at("lit", pixelOf(place)).g;
        EXPECT_NEAR(light, seen_roof.at("lit", pixelOf(place)).g, 0.001F) << place.x;
    }
    scene_.models.pop_back();
    const auto open = shoot({320, 180});
    EXPECT_LT(shot.at("lit", pixelOf({1.5F, -1.5F, 0})).g, open.at("lit", pixelOf({1.5F, -1.5F, 0})).g * 0.8F);
    EXPECT_LT(shot.at("lit", pixelOf({-9, 0, 0})).g, open.at("lit", pixelOf({-9, 0, 0})).g * 0.99F);
}

TEST_F(SceneTest, WhatIsNotThereYetIsABox) {
    writeModel("late.glb", cube(materialOf({.albedo = {0, 1, 0}})));
    tell();
    std::optional<NoWorkers> nobody{std::in_place};
    scene_.models.push_back({.model = Assets::i().model("late.glb"), .place = cook::Transform{}});
    const auto early = shoot({320, 180});
    for (const vec3f pos : {vec3f{0, 0, 1}, vec3f{0.8F, 0, 1}}) {  // It is as large as the model.
        EXPECT_GT(early.at("depth", pixelOf(pos)).x, 0.0F);
        EXPECT_NEAR(early.at("albedo", pixelOf(pos)).r, early.at("albedo", pixelOf(pos)).g, 0.01F);
    }
    nobody.reset();
    settle();
    EXPECT_TRUE(near(vec3f{shoot({320, 180}).at("albedo", pixelOf({0, 0, 1}))}, {0, 1, 0}));
}

// The same shapes, once moved by joints and once without any. Their shadows and lights too.
TEST_F(SceneTest, CharactersHaveThePoseOfTheirClip) {
    addLook({.albedo = {0.2F, 0.6F, 0.9F}, .roughness = 0.5F});
    addLook({.albedo = {0.8F, 0.8F, 0.8F}});
    box({0, 0, -1}, {100, 100, 1}, 1, glm::identity<quat>(), true);
    const auto material = materialOf(looks_[0]);
    const auto character = model("robot.glb", robot(material));
    const auto play = [&](const char* clip, vec3f pos, const quat& turn, f32 size) {
        auto& thing =
            scene_.models.emplace_back(SceneModel{.model = character, .place = cook::Transform{.position = pos, .rotation = turn, .scale = vec3f{size}}});
        if (clip != nullptr) {
            thing.anim.play(Assets::i().clip(fmt::format("robot.glb#{}", clip)));
            thing.anim.advance(0.25F);
            thing.anim.advance(0.5F);
        }
    };
    const quat turn = glm::angleAxis(0.6F, vec3f{0, 0, 1});
    play("Walk", {-10, -4, 1}, turn, 1);
    play("Right", {-8, 1, 1}, turn, 1);
    play("Up", {3, 2, 1}, turn, 0.5F);
    play(nullptr, {8, -3, 1}, turn, 1);
    settle();
    const auto is = shoot({320, 180}, 0.5F);  // Half a second of the clip: 2 of 4, and three quarters of each corner move.
    stage_.box(vec3f{-10, -4, 1} + (turn * vec3f{2, 0, 0}), vec3f{1}, looks_[0], turn);
    stage_.box(vec3f{-8, 1, 1} + (turn * vec3f{1.5F, 0, 0}), vec3f{1}, looks_[0], turn);
    stage_.box({3, 2, 1.75F}, vec3f{0.5F}, looks_[0], turn);
    stage_.box({8, -3, 1}, vec3f{1}, looks_[0], turn);
    const auto should = expected();
    EXPECT_LT(wrong(is, should, "depth", 1e-5F), 3.0F);
    EXPECT_LT(wrong(is, should, "albedo", 0.01F), 3.0F);
    EXPECT_LT(wrong(is, should, "normal", 0.01F), 3.0F);
    EXPECT_LT(wrong(is, should, "lit", 0.02F), 10.0F);
}

// The cooker turns their triangles around, but the normals are as in the file.
TEST_F(SceneTest, MirroredCharactersAreLitFromOutside) {
    addLook({.albedo = {0.2F, 0.6F, 0.9F}, .roughness = 0.5F});
    addLook({.albedo = {0.8F, 0.8F, 0.8F}});
    box({0, 0, -1}, {100, 100, 1}, 1, glm::identity<quat>(), true);
    Glb glb = robot(materialOf(looks_[0]));
    auto& rig = glb.lists["nodes"].back();
    rig.insert(rig.find(R"("translation")"), fmt::format(R"("scale":[-1,2,1],"rotation":[0,{},0,{}],)", std::sin(0.25F), std::cos(0.25F)));
    scene_.models.push_back({.model = model("mirrored.glb", glb), .place = cook::Transform{.position = {0, 0, 1}, .scale = vec3f{2}}});
    const auto is = shoot({320, 180});
    stage_.box({0, 0, 3}, {2, 2, 4}, looks_[0], glm::angleAxis(0.5F, vec3f{0, 0, 1}));
    const auto should = expected();
    EXPECT_LT(wrong(is, should, "depth", 1e-5F), 3.0F);
    EXPECT_LT(wrong(is, should, "normal", 0.01F), 3.0F);
}

// A clip of another file can take it out of the box that the model has in its own one. Then the camera and the sun have to know.
TEST_F(SceneTest, TheBoxOfACharacterMovesWithIt) {
    Glb still = robot(R"("name":"Metal")");
    still.lists.erase("animations");
    writeModel("clips.glb", robot(R"("name":"Metal")"));
    const auto character = model("still.glb", still);
    EXPECT_LT(character->bounds().max().x, 1.01F);
    auto& thing = scene_.models.emplace_back(SceneModel{.model = character, .place = cook::Transform{.position = {5, 0, 0}, .scale = vec3f{2}}});
    for (const auto& [clip, farthest] : {std::pair{"Right", vec3f{4, 1, 1}}, {"Up", {1, 1, 4}}, {"Walk", {5, 1, 1}}, {"Grow", {3.25F, 3.25F, 5.5F}}}) {
        const auto loaded = Assets::i().clip(fmt::format("clips.glb#{}", clip));
        settle();
        thing.anim.play(loaded, {.fade = 0.0F});
        thing.anim.advance(0.99F);
        std::ignore = shoot({64, 64});
        ASSERT_EQ(renderer_.things_.size(), 1U);
        EXPECT_TRUE(renderer_.things_[0].box.contains(vec3f{5, 0, 0} + (2.0F * 0.99F * farthest))) << clip;
        EXPECT_LT(glm::length(renderer_.things_[0].box.size()), 30.0F) << clip << ": it must not be large for no reason.";
    }
}

// It moves with the hand, also between two steps.
TEST_F(SceneTest, SomethingInAHandMovesWithIt) {
    addLook({.albedo = {1, 0, 0}});
    addLook({.albedo = {0, 0, 1}});
    const auto character = model("robot.glb", robot(materialOf(looks_[0])));
    scene_.models.push_back({.model = boxes_[1], .place = cook::Transform{.position = {-15, 0, 0}}});
    scene_.models.push_back({.model = character, .place = cook::Transform{.position = {0, 0, 1}, .rotation = glm::angleAxis(1.0F, vec3f{0, 0, 1})}});
    const u32 arm = as<u32>(character->skeleton()->joints.size() - 1);
    // In the axes of the file, where y is up. The joints are one below the middle.
    scene_.models.push_back({.model = boxes_[1], .place = cook::Transform{.position = {2, 2, 0}, .scale = vec3f{0.5F}}, .held_by = 1, .joint = arm});
    auto& anim = scene_.models[1].anim;
    anim.play(Assets::i().clip("robot.glb#Right"));
    anim.advance(0.25F);
    anim.advance(0.5F);
    settle();
    const auto is = shoot({320, 180}, 0.5F);
    stage_.box({-15, 0, 0}, vec3f{1}, looks_[1]);
    const quat turn = glm::angleAxis(1.0F, vec3f{0, 0, 1});
    stage_.box(vec3f{0, 0, 1} + (turn * vec3f{1.5F, 0, 0}), vec3f{1}, looks_[0], turn);
    stage_.box(vec3f{0, 0, 1} + (turn * vec3f{4, 0, 1}), vec3f{0.5F}, looks_[1], turn);
    EXPECT_LT(wrong(is, expected(), "albedo", 0.01F), 3.0F);

    // Without the one that holds it, nobody knows where it is.
    scene_.models.push_back({.model = boxes_[1], .place = cook::Transform{}, .held_by = 2});
    for (const u32 nobody : {2U, 3U, 7U}) {
        scene_.models[2].held_by = nobody;
        std::ignore = shoot({64, 64});
        EXPECT_EQ(renderer_.things_.size(), 2U);
    }
    scene_.models[2].held_by = 1;
    scene_.models[1].model = {};
    std::ignore = shoot({64, 64});
    EXPECT_EQ(renderer_.things_.size(), 4U) << "It has no hands yet, but it is there.";
}

// Without a joint it goes with the whole body, and with one it is in the hand.
TEST_F(SceneTest, ALampInAHandMovesWithIt) {
    addLook({.albedo = {0.8F, 0.8F, 0.8F}});
    const auto character = model("robot.glb", robot(materialOf(looks_[0])));
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.day.sun_power = 0.0F;
    Moving<cook::Transform> way = cook::Transform{.position = {-2, 0, 1}, .rotation = glm::angleAxis(1.0F, vec3f{0, 0, 1})};
    way.now.position.x = 2.0F;
    scene_.models.push_back({.model = character, .place = way, .opacity = 0.0F});
    const u32 arm = as<u32>(character->skeleton()->joints.size() - 1);
    const Lamp lamp{.power = 6.0F, .reach = 12.0F};
    const auto is_at = [&](const HeldLamp& held, vec3f pos) {
        scene_.lamps.clear();
        scene_.held_lamps = {held};
        const auto is = shoot({320, 180}, 0.5F);
        scene_.lamps = {lamp};
        scene_.lamps[0].pos = pos;
        scene_.held_lamps.clear();
        EXPECT_LT(wrong(is, shoot({320, 180}, 0.5F), "lit", 1e-3F), 1.0F);
        EXPECT_GT(is.at("lit", pixelOf({pos.x, pos.y, 0.0F})).g, 0.1F);
    };
    HeldLamp held{.lamp = lamp, .held_by = 1};
    held.lamp.pos = {1, 0, 1};
    const quat turn = way.now.rotation;
    is_at(held, vec3f{0, 0, 1} + (turn * vec3f{1, 0, 1}));
    // In the axes of the file, where y is up. The joints are one below the middle.
    held.joint = arm;
    held.lamp.pos = {0, 2, 1};
    const auto rest = shoot({64, 64}).size;
    ASSERT_EQ(rest.x, 64U);
    const vec3f hand{renderer_.holders_.at(1).to_world * renderer_.joints_.at(renderer_.holders_.at(1).first_joint + arm) * vec4f{held.lamp.pos, 1.0F}};
    is_at(held, {hand.x - 2.0F, hand.y, hand.z});

    // Nobody holds it, so it is nowhere.
    held.held_by = 5;
    scene_.lamps.clear();
    scene_.held_lamps = {held};
    EXPECT_LT(shoot({320, 180}).at("lit", {160, 90}).g, 0.2F);
    EXPECT_TRUE(renderer_.lamps_.empty());
}

// The arm plays a clip of its own over that of the body, and what it holds goes with it.
TEST_F(SceneTest, AnArmThatDoesSomethingElse) {
    addLook({.albedo = {1, 0, 0}});
    addLook({.albedo = {0, 0, 1}});
    const auto character = model("robot.glb", robot(materialOf(looks_[0])));
    const u32 arm = character->joint("Arm");
    scene_.models.push_back({.model = character, .over_from = arm});
    scene_.models.push_back({.model = boxes_[1], .place = cook::Transform{.position = {2, 2, 0}, .scale = vec3f{0.5F}}, .held_by = 0, .joint = arm});
    scene_.models[0].anim.play(Assets::i().clip("robot.glb#Walk"));
    scene_.models[0].anim.advance(0.25F);
    scene_.models[0].over.play(Assets::i().clip("robot.glb#Up"));
    scene_.models[0].over.advance(0.5F);
    settle();
    const auto is = shoot({320, 180});
    // A quarter of each corner is on the body, which is at 1. The arm is 2 higher.
    stage_.box({1, 0, 1.5F}, vec3f{1}, looks_[0]);
    stage_.box({3, 0, 3}, vec3f{0.5F}, looks_[1]);
    EXPECT_LT(wrong(is, expected(), "albedo", 0.01F), 3.0F);
}

TEST_F(SceneTest, NothingAndTinyPicturesAreFine) {
    for (const std::string_view quality : {"OFF", "MEDIUM"}) {
        indirect(quality);
        scene_.models.clear();
        const auto empty = shoot({100, 80});
        EXPECT_EQ(empty.at("lit", {50, 40}), vec4f{0.0F}) << "The picture is transparent there.";
        if (boxes_.empty()) {
            addLook({});
        }
        scene_.models.push_back({.model = boxes_[0], .place = cook::Transform{.position = {std::nanf(""), 0, 0}}});
        scene_.models.push_back({.model = boxes_[0], .place = cook::Transform{.scale = vec3f{4}}});
        EXPECT_GT(shoot({5, 3}).at("lit", {2, 1}).a, 0.0F);
        EXPECT_GT(shoot({1, 1}).at("lit", {0, 0}).a, 0.0F);
    }
}

TEST_F(SceneTest, NeedsNoNewMemoryEveryTime) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count.";
    }
    addBoxes(7, 30);
    auto& character = scene_.models.emplace_back(SceneModel{.model = model("robot.glb", robot(R"("name":"Metal")")), .place = cook::Transform{}});
    character.anim.play(Assets::i().clip("robot.glb#Right"));
    character.anim.play(Assets::i().clip("robot.glb#Turn"));
    scene_.lamps = {{.pos = {-5, 2, 3}, .shadow = true}, {.pos = {5, 0, 2}, .shadow = true}};
    settle();
    indirect("MEDIUM");
    u32 needed = 0;
    for (u32 i = 0; i < 10; ++i) {
        drawFrame([&](Graph& g) {
            const u32 before = threadAllocations();
            std::ignore = renderer_.draw(g, scene_, 1.0F, {128, 72});
            needed = threadAllocations() - before;
        });
    }
    EXPECT_EQ(needed, 0U);
}

// The grid of the cascades sticks to the ground, so its probes do not swim over it.
TEST(GroundMotion, IsAsFarAsTheGroundMovesInThePicture) {
    const vec2f size{1280, 720};
    const auto view = [&](vec3f target, f32 distance = 20.0F) { return viewData(gameCamera(target, 1.1F, distance), {.visible = vec2u{size}, .guard = 32}); };
    GroundMotion motion;
    motion.next(view({0, 0, 0}), 0.0F);
    EXPECT_NEAR(motion.distance(), 20.0F, 1e-3F);
    EXPECT_EQ(motion.moved(), vec2i{0});
    const vec2f place = gameCamera({3, 1, 0}, 1.1F, 20.0F).project({0, 0, 0}, size).value_or(vec2f{0.0F});
    motion.next(view({3, 1, 0}), 0.0F);
    EXPECT_EQ(motion.moved(), vec2i{glm::round(place - (size * 0.5F))});

    // Many small steps are not rounded one by one, and zooming moves nothing.
    GroundMotion slow;
    for (int i = 0; i <= 1000; ++i) {
        slow.next(view({0.001F * as<f32>(i), 0, 0}), 0.0F);
    }
    const f32 pixels = gameCamera({1, 0, 0}, 1.1F, 20.0F).project({0, 0, 0}, size).value_or(vec2f{0.0F}).x - (size.x * 0.5F);
    EXPECT_NEAR(as<f32>(slow.moved().x), pixels, 1.0F);
    const vec2i before = slow.moved();
    slow.next(view({1, 0, 0}, 11.0F), 0.0F);
    EXPECT_EQ(slow.moved(), before);
    EXPECT_NEAR(slow.distance(), 11.0F, 1e-3F);

    // A jump. Nobody sees the old place any more, and a very large number would stay in the sum for ever.
    slow.next(view({500, 0, 0}), 0.0F);
    EXPECT_EQ(slow.moved(), before);
    slow.next(view({500, 0, 0}, 11.0F), 0.0F);

    // A camera that sees no ground
    slow.next(viewData(Camera{}, {.visible = vec2u{size}}), 0.0F);
    EXPECT_EQ(slow.moved(), before);
    EXPECT_GT(slow.distance(), 0.0F);
    EXPECT_TRUE(std::isfinite(slow.distance()));
    slow.next(view({50, 0, 0}), 0.0F);
    EXPECT_EQ(slow.moved(), before) << "Nobody knows how far it was.";
}

// A camera close to the ground sees walls that are higher than itself. They get light like everything else.
TEST_F(SceneTest, WallsAboveTheCameraHaveLight) {
    indirect("MEDIUM");
    addLook({.albedo = vec3f{0.6F}});
    box({0, 0, -1}, {40, 40, 1}, 0, glm::identity<quat>(), true);
    box({0, 9, 4}, {20, 1, 4}, 0);
    scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F};
    scene_.camera = Camera::lookAt({0, -6, 2.5F}, {0, 8, 2.5F});
    const vec3f lamp{0, 4, 1.5F};
    scene_.glows.emplace_back(GlowingLight{.center = lamp, .half_width = 0.3F, .half_height = 0.3F, .intensity = vec3f{8.0F}});
    const auto shot = shoot({480, 270});
    // Not right behind the lamp: light is kept for places in the picture, so from so low the wall there gets too much. From above it is right everywhere.
    for (const f32 x : {-4.0F, -2.5F, 2.5F, 4.0F}) {
        for (const f32 z : {1.0F, 2.0F, 3.0F, 4.0F, 5.0F}) {
            const vec3f pos{x, 8, z};
            const vec3f to = lamp - pos;
            const f32 should = 0.6F / std::numbers::pi_v<f32> * 8.0F * -to.y / std::pow(glm::length(to), 3.0F);
            // What comes back from the ground and the wall is more than nothing.
            const f32 is = shot.at("lit", pixelOf(pos)).x / should;
            EXPECT_TRUE(is > 0.7F && is < 1.6F) << is << " at " << x << ", " << z;
        }
    }
}

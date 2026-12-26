#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "../assets/AssetsTest.h"
#include "../lighting/Stage.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/scene/Scene.h"
#include "mle/utils/RNG.h"

namespace {
std::string materialOf(const Look& look) {
    const f32 strength = std::max({look.emission.r, look.emission.g, look.emission.b, 1.0F});
    const vec3f emission = look.emission / strength;
    return fmt::format(R"("name":"Look","emissiveFactor":[{},{},{}],"extensions":{{"KHR_materials_emissive_strength":{{"emissiveStrength":{}}}}},)"
                       R"("pbrMetallicRoughness":{{"baseColorFactor":[{},{},{},1],"metallicFactor":{},"roughnessFactor":{}}})",
                       emission.r, emission.g, emission.b, strength, look.albedo.r, look.albedo.g, look.albedo.b, look.metal, look.roughness);
}

/// The images of a scene as numbers
struct SceneShot {
    vec2u size{};
    std::map<std::string, std::vector<vec4f>> images;

    [[nodiscard]] vec4f at(const std::string& image, vec2u pixel) const { return images.at(image).at((usize{pixel.y} * size.x) + pixel.x); }
    [[nodiscard]] vec3f normal(vec2u pixel) const {
        const vec2f p = (vec2f{at("normal", pixel)} * 1023.0F - 511.0F) / 511.0F;
        const f32 z = 1.0F - std::abs(p.x) - std::abs(p.y);
        const f32 below = std::max(-z, 0.0F);
        return glm::normalize(vec3f{p.x >= 0.0F ? p.x - below : p.x + below, p.y >= 0.0F ? p.y - below : p.y + below, z});
    }
};
bool near(vec3f a, vec3f b, f32 tolerance = 0.03F) {
    return glm::distance(a, b) < tolerance;
}

class SceneTest : public AssetsTest {
  public:
    SceneTest() { indirect("OFF"); }
    ~SceneTest() override { indirect("MEDIUM"); }

  protected:
    static void indirect(std::string_view quality) {
        auto* setting = Console::i().find("gfx.indirect_light");
        ASSERT_NE(setting, nullptr);
        ASSERT_EQ(setting->setFromString(quality), Result::OK);
    }

    ModelHnd model(const std::string& name, const Glb& glb) {
        writeModel(name, glb);
        tell();
        const auto ret = Assets::i().model(name);
        settle();
        EXPECT_TRUE(ret.ready());
        return ret;
    }

    /// A box in both worlds: a model in the scene, and a shape on the stage that needs no models
    void box(vec3f center, vec3f size, u32 look, const quat& turn = glm::identity<quat>(), bool is_ground = false) {
        stage_.box(center, size, looks_.at(look), turn);
        if (is_ground) {
            ground_.box(center, size, looks_.at(look), turn);
        }
        scene_.models.push_back({
            .model = boxes_.at(look),
            .place = cook::Transform{.position = center, .rotation = turn, .scale = size},
            .occluder = looks_.at(look).occluder,
            .is_ground = is_ground,
        });
    }
    void addLook(const Look& look) {
        boxes_.push_back(model(fmt::format("box{}.glb", looks_.size()), cube(materialOf(look))));
        looks_.push_back(look);
    }
    /// Ground from -100 to 100, and many boxes of a few kinds, some of them outside of the picture
    void addBoxes(u64 seed, u32 count) {
        RNG rng{seed};
        for (u32 i = 0; i < 5; ++i) {
            addLook({.albedo = {rng.rngf(), rng.rngf(), rng.rngf()},
                     .emission = i == 1 ? vec3f{3.0F, 1.5F, 0.5F} : vec3f{0.0F},
                     .roughness = rng.rngf(0.3F, 1.0F),
                     .metal = i == 2 ? 0.8F : 0.0F,
                     .occluder = i == 3 ? OCCLUDER_NORMAL : OCCLUDER_SOLID});
        }
        box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
        for (u32 i = 0; i < count; ++i) {
            const vec3f axis = glm::normalize(vec3f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), 0.5F});
            box({rng.rngf(-24.0F, 24.0F), rng.rngf(-14.0F, 14.0F), rng.rngf(0.0F, 2.0F)}, {rng.rngf(0.3F, 1.5F), rng.rngf(0.3F, 1.5F), rng.rngf(0.3F, 1.5F)},
                i % 5, glm::angleAxis(rng.rngf(0.0F, 3.0F), axis));
        }
    }

    /// The pictures of scene_, for a window of this size
    [[nodiscard]] SceneShot shoot(vec2u size, f32 alpha = 1.0F) {
        SceneShot ret;
        std::map<std::string, Pixels> pixels;
        const auto point = drawFrame([&](Graph& g) {
            const auto out = renderer_.draw(g, scene_, alpha, size);
            ret.size = out.gbuffer.depth.extent();
            view_ = out.view;
            pixels["albedo"] = {g, out.gbuffer.albedo};
            pixels["normal"] = {g, out.gbuffer.normal};
            pixels["emission"] = {g, out.gbuffer.emission};
            pixels["extra"] = {g, out.gbuffer.extra};
            pixels["depth"] = {g, out.gbuffer.depth};
            pixels["ground"] = {g, out.ground_depth};
            pixels["lit"] = {g, out.lit};
        });
        for (const auto& [name, image] : pixels) {
            ret.images[name] = image.read(point);
        }
        return ret;
    }
    /// What the picture has to be, drawn without a scene. Call it after shoot(), because it takes the view from there.
    [[nodiscard]] SceneShot expected(std::optional<GiQuality> quality = {}) {
        SceneShot ret;
        std::map<std::string, Pixels> pixels;
        DirectLight direct;
        const auto point = drawFrame([&](Graph& g) {
            const auto gbuffer = stage_.draw(g, view_);
            const auto shadow = stage_.cast(g, view_, {.sun_dir = scene_.day.sun_dir, .heights = scene_.heights});
            const auto light = direct.draw(
                g, {.gbuffer = gbuffer, .view = view_, .day = scene_.day, .lamps = scene_.lamps, .shadow = shadow, .source = true, .ambient = !quality});
            ret.size = gbuffer.depth.extent();
            pixels["albedo"] = {g, gbuffer.albedo};
            pixels["normal"] = {g, gbuffer.normal};
            pixels["emission"] = {g, gbuffer.emission};
            pixels["extra"] = {g, gbuffer.extra};
            pixels["depth"] = {g, gbuffer.depth};
            pixels["lit"] = {g, light.lit};
            if (quality) {
                const RadianceCascades cascades{*quality};
                const auto out = cascades.draw(g, {.view = view_,
                                                   .distance = DISTANCE,
                                                   .ground_moved = renderer_.ground_.moved(),
                                                   .sun_dir = glm::normalize(scene_.day.sun_dir),
                                                   .sky = lightColor(scene_.day.sky_color, scene_.day.sky_power),
                                                   .far_ground = lightColor(scene_.day.ground_color, scene_.day.ground_power),
                                                   .lights = scene_.lights,
                                                   .depth = gbuffer.depth,
                                                   .ground_depth = ground_.draw(g, view_).depth,
                                                   .normal = gbuffer.normal,
                                                   .emission = gbuffer.emission,
                                                   .extra = gbuffer.extra,
                                                   .source = light.source.value_or(GraphImage{})});
                ASSERT_TRUE(out.has_value());
                pixels["indirect"] = {g, out->light};
            }
        });
        for (const auto& [name, image] : pixels) {
            ret.images[name] = image.read(point);
        }
        if (quality) {
            for (usize i = 0; i < ret.images["lit"].size(); ++i) {
                const vec4f albedo = ret.images["albedo"][i];
                // Only what somebody sees has some. The guard band gets that of the closest place, because bloom looks at it.
                const vec2u edge{as<u32>(view_.guard)};
                const vec2u from = glm::clamp(vec2u{i % ret.size.x, i / ret.size.x}, edge, ret.size - edge - 1U);
                ret.images["lit"][i] += vec4f{vec3f{Color{vec4f{vec3f{albedo}, 1.0F}}.toLinear()} * albedo.a * vec3f{ret.at("indirect", from)}, 0.0F};
            }
        }
        return ret;
    }

    /// Where that is in a picture with 320x180 pixels
    [[nodiscard]] vec2u pixelOf(vec3f pos) const { return vec2u{scene_.camera.now.project(pos, {320, 180}).value_or(vec2f{0.0F})}; }
    /// How many of 1000 pixels are different. `tolerance` counts for bright pixels as a part of them.
    static f32 wrong(const SceneShot& a, const SceneShot& b, const std::string& image, f32 tolerance) {
        EXPECT_EQ(a.size, b.size);
        u32 count = 0;
        u32 all = 0;
        for (u32 y = 0; y < a.size.y; ++y) {
            for (u32 x = 0; x < a.size.x; ++x) {
                const vec4f is = a.at(image, {x, y});
                const vec4f should = b.at(image, {x, y});
                ++all;
                count += glm::distance(is, should) > tolerance * std::max(1.0F, glm::length(should)) ? 1 : 0;
            }
        }
        return 1000.0F * as<f32>(count) / as<f32>(all);
    }

    static constexpr f32 DISTANCE = 23.75F;
    std::vector<Look> looks_;
    std::vector<ModelHnd> boxes_;
    Stage stage_;
    Stage ground_;
    SceneView scene_{.camera = gameCamera(),
                     .day = {.sun_dir = {0.4F, -0.5F, 0.9F},
                             .sun_color = Color{"#fff0c0"},
                             .sun_power = 0.9F,
                             .sky_color = Color{"#a0c0ff"},
                             .sky_power = 0.3F,
                             .ground_color = Color{"#806040"},
                             .ground_power = 0.2F},
                     .heights = {0.0F, 5.0F}};
    ViewData view_{};
    Scene renderer_;

    template <typename F>
    GpuPoint drawFrame(const F& declare) {
        return runFrame([&](GpuFrame& frame) {
            Assets::i().beginDrawing();
            Graph g{frame, cache_};
            declare(g);
            g.execute();
        });
    }

  private:
    GraphCache cache_;
};
}  // namespace

// Turned, stretched, one behind the other, and many of the same model
TEST_F(SceneTest, ModelsAreWhereTheyBelong) {
    addBoxes(3, 60);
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

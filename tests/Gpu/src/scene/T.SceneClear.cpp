#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "SceneTest.h"

// What is see-through, and the surfaces that a game brings.

namespace {
class SceneClearTest : public SceneTest {
  protected:
    /// Lies flat, 2 x 2 meters
    ModelHnd pane(const std::string& name, std::string_view material) {
        return model(name, squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}}, material));
    }
    /// It only glows, and that much of it is there.
    ModelHnd glowing(const std::string& name, vec3f color, f32 alpha) {
        return pane(name, fmt::format(R"("name":"Glow","alphaMode":"{}","emissiveFactor":[{},{},{}],"pbrMetallicRoughness":{{"baseColorFactor":[0,0,0,{}]}})",
                                      alpha < 1.0F ? "BLEND" : "OPAQUE", color.r, color.g, color.b, alpha));
    }
    void put(const ModelHnd& what, vec3f pos, f32 size = 3.0F) {
        scene_.models.push_back({.model = what, .place = cook::Transform{.position = pos, .scale = vec3f{size}}});
    }
    void night() { scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F}; }
    [[nodiscard]] vec3f seen(const SceneShot& shot, vec3f pos) const { return vec3f{shot.at("seen", pixelOf(pos))}; }
};
}  // namespace

TEST_F(SceneClearTest, PanesMixWithWhatIsBehindThem) {
    night();
    const auto red = glowing("red.glb", {1, 0, 0}, 0.25F);
    const auto green = glowing("green.glb", {0, 1, 0}, 0.5F);
    put(glowing("blue.glb", {0, 0, 1}, 1.0F), {0, 0, 0}, 20.0F);
    put(red, {0, 0, 1});
    put(green, {1, 0, 2}, 1.0F);
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(seen(shot, {-2, 0, 1}), {0.25F, 0, 0.75F}, 0.002F));
    EXPECT_TRUE(near(seen(shot, {1, 0, 2}), {0.125F, 0.5F, 0.375F}, 0.002F)) << "The far one first";
    EXPECT_TRUE(near(vec3f{shot.at("lit", pixelOf({1, 0, 2}))}, {0, 0, 1}, 0.002F)) << "They are not one of the surfaces.";

    std::swap(scene_.models[1], scene_.models[2]);
    EXPECT_EQ(shoot({320, 180}).images.at("seen"), shot.images.at("seen")) << "Nobody has to sort them.";

    // Behind something solid nobody sees them.
    put(glowing("wall.glb", {1, 1, 0}, 1.0F), {0, 0, 3});
    EXPECT_TRUE(near(seen(shoot({320, 180}), {1, 0, 3}), {1, 1, 0}, 0.002F));
}

TEST_F(SceneClearTest, WaterCanBeBelowEverythingElse) {
    night();
    const auto red = glowing("red.glb", {1, 0, 0}, 0.25F);
    const auto green = glowing("green.glb", {0, 1, 0}, 0.5F);
    put(glowing("blue.glb", {0, 0, 1}, 1.0F), {0, 0, 0}, 20.0F);
    put(red, {0, 0, 1});
    put(green, {1, 0, 2}, 1.0F);
    scene_.models.back().order = -1;
    EXPECT_TRUE(near(seen(shoot({320, 180}), {1, 0, 2}), {0.25F, 0.375F, 0.375F}, 0.002F)) << "The near one first, because it wants that";
    scene_.models[1].order = -2;
    EXPECT_TRUE(near(seen(shoot({320, 180}), {1, 0, 2}), {0.125F, 0.5F, 0.375F}, 0.002F));
    scene_.models[1].order = 0;
    scene_.models[2].order = 0;
    EXPECT_TRUE(near(seen(shoot({320, 180}), {1, 0, 2}), {0.125F, 0.5F, 0.375F}, 0.002F)) << "Again by their distance";
}

// All that light and fog do with something solid, they do with glass too.
TEST_F(SceneClearTest, GlassHasTheLightOfItsPlace) {
    addLook({.albedo = {0.4F, 0.5F, 0.3F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.lamps = {{.pos = {-3, 1, 5}, .color = Color{"#ff8040"}, .power = 6.0F}};
    scene_.fog = {.color = Color{"#8090a0"}, .density = 0.03F, .height = 1.0F, .fade = 3.0F};
    constexpr auto LOOK =
        R"("name":"Look","alphaMode":"{}","pbrMetallicRoughness":{{"baseColorFactor":[0.8,0.3,0.2,1],"metallicFactor":0.3,"roughnessFactor":0.4}})";
    const auto solid = pane("solid.glb", fmt::format(LOOK, "OPAQUE"));
    const auto glass = pane("glass.glb", fmt::format(LOOK, "BLEND"));
    for (const auto* const quality : {"OFF", "MEDIUM"}) {
        indirect(quality);
        scene_.models.resize(1);
        put(solid, {0, 0, 3});
        const auto should = shoot({320, 180});
        scene_.models.back().model = glass;
        const auto is = shoot({320, 180});
        // Probes stand on surfaces. Those of the ground below glass know less than those on the thing itself.
        const f32 tolerance = quality == std::string{"OFF"} ? 0.003F : 0.06F;
        for (const vec3f pos : {vec3f{0, 0, 3}, vec3f{-2.5F, 1, 3}, vec3f{2.5F, -2.5F, 3}}) {
            const vec3f a = seen(is, pos);
            const vec3f b = seen(should, pos);
            EXPECT_TRUE(near(a, b, tolerance * (1.0F + glm::length(b))))
                << quality << " " << pos.x << ": " << fmt::format("{} {} {}", a.r, a.g, a.b) << " " << fmt::format("{} {} {}", b.r, b.g, b.b);
        }
        EXPECT_GT(glm::distance(seen(is, {0, 0, 3}), seen(is, {6, 0, 0})), 0.1F);
    }
}

TEST_F(SceneClearTest, ATorchLightsGlassInTheDark) {
    night();
    indirect("MEDIUM");
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    addLook({.emission = {20, 10, 5}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({-4, 0, 0.5F}, {0.4F, 0.4F, 0.5F}, 1);
    const auto glass = pane("glass.glb", R"("name":"Glass","alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[1,1,1,1],"metallicFactor":0})");
    put(glass, {-1.5F, 0, 0.3F}, 1.0F);
    put(glass, {14, 0, 0.3F}, 1.0F);
    const auto shot = shoot({320, 180});
    EXPECT_GT(seen(shot, {-1.5F, 0, 0.3F}).r, 0.05F);
    EXPECT_GT(seen(shot, {-1.5F, 0, 0.3F}).r, 5.0F * seen(shot, {14, 0, 0.3F}).r);
}

// Large pictures have fewer probes than pixels, and their grid sticks to the world while the camera moves.
TEST_F(SceneClearTest, GlassOnTheGroundHasTheLightOfTheGround) {
    night();
    indirect("MEDIUM");
    addLook({.albedo = {0.5F, 0.5F, 0.5F}, .roughness = 1.0F});
    addLook({.emission = {20, 10, 5}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({-2, 0, 0.5F}, {0.3F, 0.3F, 0.5F}, 1);
    const auto glass = pane("glass.glb", R"("name":"Glass","alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[0.5,0.5,0.5,1],"metallicFactor":0})");
    constexpr vec2u SIZE{1280, 720};
    std::ignore = shoot(SIZE);
    scene_.camera = gameCamera({0.07F, 0.05F, 0});
    const auto ground = shoot(SIZE);
    put(glass, {0, 0, 0.01F}, 1.4F);
    const auto shot = shoot(SIZE);
    ASSERT_GT(view_.guard, 16.0F) << "There are fewer probes than pixels.";
    f32 most = 0.0F;
    for (i32 i = -10; i <= 10; ++i) {
        const vec2u at = pixelOf({as<f32>(i) * 0.12F, 0.0F, 0.01F});
        const vec3f is{shot.at("seen", at)};
        const vec3f should{ground.at("lit", at)};
        most = std::max(most, should.r);
        // Beside a bright thing the light over the ground is a bit smoother than that of the ground, see cascade_floating.comp.
        EXPECT_TRUE(near(is, should, 0.15F * should.r)) << i << ": " << is.r << " " << should.r;
    }
    EXPECT_GT(most, 0.2F);
}

// Probes on the sides of a stone only know the light that gets there. The water above it has more, and no dark spots.
TEST_F(SceneClearTest, WaterOverAStoneHasNoDarkSpots) {
    scene_.day = {.sun_power = 0.0F, .sky_power = 1.0F};
    addLook({.albedo = vec3f{0.0F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    const auto water = pane("water.glb", R"("name":"Water","alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[0.5,0.5,0.5,1],"metallicFactor":0})");
    put(water, {0, 0, 1}, 8.0F);
    constexpr vec2u SIZE{640, 360};
    for (const auto* const quality : {"LOW", "MEDIUM", "HIGH", "ULTRA"}) {
        indirect(quality);
        scene_.models.resize(2);
        const auto without = shoot(SIZE);
        box({0, 0, 0.45F}, {1.2F, 0.8F, 0.45F}, 0, glm::angleAxis(0.4F, vec3f{0, 0, 1}));
        const auto with = shoot(SIZE);
        f32 darkest = 1.0F;
        for (u32 i = 0; i < 576; ++i) {
            const vec3f at{vec2f{-1.6F, -2.0F} + (vec2f{vec2u{i % 24, i / 24}} * 0.14F), 1};
            darkest = std::min(darkest, seen(with, at).g / seen(without, at).g);
        }
        EXPECT_GT(darkest, 0.64F) << quality << ": beside the stone, which hides a part of the sky, it is 0.69. With dark spots it was 0.56.";
    }
}

TEST_F(SceneClearTest, MistIsBrightestAtAFlame) {
    night();
    indirect("MEDIUM");
    addLook({.albedo = {0, 0, 0}, .roughness = 1.0F});
    addLook({.emission = {40, 40, 40}, .occluder = OCCLUDER_NORMAL});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({0, 0, 2.5F}, {0.2F, 0.2F, 0.2F}, 1);
    scene_.fog = {.color = Color::WHITE, .density = 0.1F, .height = 1.0F, .fade = 1.0F};
    const auto shot = shoot({320, 180});
    f32 before = std::numeric_limits<f32>::infinity();
    for (const f32 x : {1.0F, 2.5F, 5.0F, 10.0F}) {
        const f32 now = seen(shot, {x, -1.0F, 0}).g;
        EXPECT_LT(now, before) << x;
        EXPECT_GT(now, 0.0F);
        before = now;
    }
}

TEST_F(SceneClearTest, WindowsStayInAWallThatFades) {
    night();
    const auto square = [](f32 z) { return std::vector<Square>{{.middle = {0, 0, z}, .right = {1, 0, 0}, .down = {0, -1, 0}}}; };
    Glb glb;
    const auto window =
        addSquares(glb, square(0.1F), R"("name":"Window","alphaMode":"BLEND","emissiveFactor":[0,1,0],"pbrMetallicRoughness":{"baseColorFactor":[0,0,0,0.5]})");
    const auto bricks = addSquares(glb, square(0.0F), R"("name":"Wall","emissiveFactor":[1,0,0],"pbrMetallicRoughness":{"baseColorFactor":[0,0,0,1]})");
    glb.addMesh({window, bricks});
    glb.addNode(R"("name":"Wall","mesh":0)");
    const auto wall = model("wall.glb", glb);
    put(wall, {0, 0, 1});
    const vec3f solid = seen(shoot({320, 180}), {0, 0, 1});
    EXPECT_TRUE(near(solid, {0.5F, 0.5F, 0}, 0.01F));
    scene_.models.back().opacity = 0.99F;
    EXPECT_TRUE(near(seen(shoot({320, 180}), {0, 0, 1}), solid, 0.03F));
}

// The preview of a building
TEST_F(SceneClearTest, AWholeThingCanBeSeeThrough) {
    night();
    put(glowing("blue.glb", {0, 0, 1}, 1.0F), {0, 0, 0}, 20.0F);
    const auto look = R"("name":"Look","doubleSided":true,"emissiveFactor":[1,0,0],"pbrMetallicRoughness":{"baseColorFactor":[0,0,0,1]})";
    const auto cube_model = model("cube.glb", cube(look));
    put(cube_model, {0, 0, 3}, 2.0F);
    scene_.models.back().opacity = 0.5F;
    put(cube_model, {0, 0, 3}, 1.0F);  // In the other one
    scene_.models.back().opacity = 0.5F;
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(seen(shot, {0, 0, 5}), {0.5F, 0, 0.5F}, 0.002F)) << "Neither the inner sides nor what is inside";
    scene_.models[1].opacity = 0.0F;
    scene_.models.pop_back();
    EXPECT_EQ(shot.images.at("depth"), shoot({320, 180}).images.at("depth")) << "It is in nobody's way.";
    EXPECT_TRUE(near(seen(shoot({320, 180}), {0, 0, 5}), {0, 0, 1}, 0.002F));
    scene_.models[1].opacity = std::nanf("");
    EXPECT_TRUE(near(seen(shoot({320, 180}), {0, 0, 5}), {1, 0, 0}, 0.002F));
}

TEST_F(SceneClearTest, SeeThroughThingsThrowNoShadow) {
    addLook({.albedo = {1, 1, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.day = {.sun_dir = {0, 0, 1}, .sun_power = 1.0F, .sky_power = 0.0F};
    const auto empty = shoot({320, 180});
    addLook({.albedo = {1, 1, 1}});
    box({0, 0, 3}, {2, 2, 0.1F}, 1);
    scene_.models.back().opacity = 0.99F;
    EXPECT_EQ(shoot({320, 180}).images.at("lit"), empty.images.at("lit"));
}

TEST_F(SceneClearTest, GamesHaveSurfacesOfTheirOwn) {
    night();
    writePicture("half.png", {64, 64}, [](vec2u at) { return at.x < 32 ? vec4u8{255, 255, 255, 255} : vec4u8{0, 0, 0, 255}; });
    constexpr auto SHADER = R"(#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    s.emission = vec3(parameter(0) * view.time, parameterVec2(1).y, i.pos.z * 0.25);  // glow, then more
    alpha *= parameterPicture(3, i.uv).r;                                      // and the mask
})";
    files_.write("surfaces/wisp.frag", SHADER);
    files_.write("surfaces/wisp.lua", R"(return { shader = "surfaces/wisp.frag", parameters = {
        glow = { type = "number" }, more = { type = "vec2" }, shape = { type = "picture", default = "half.png" } } })");
    for (const auto* const alpha : {"opaque", "mask", "blend"}) {
        files_.write(fmt::format("materials/{}.lua", alpha),
                     fmt::format(R"(return {{ tint = "black", surface = "surfaces/wisp", glow = 0.25, more = {{ 9, 0.75 }}, alpha = "{}" }})", alpha));
    }
    Sources sources{.files = {{"pane.glb", squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}}, R"("name":"Look")").bytes()}}};
    const auto show = [&](const std::string& alpha) {
        sources.write("pane.glb.lua", fmt::format(R"(return {{ materials = {{ Look = "materials/{}" }} }})", alpha));
        write("pane.glb", sources);
        tell();
        scene_.models.resize(1);
        put(Assets::i().model("pane.glb"), {0, 0, 2});
        settle();
        std::ignore = shoot({320, 180});  // Its shader is wanted now.
        for (const auto& [name, shaders] : renderer_.others_) {
            for (const auto* const each : {&shaders.solid, &shaders.shadow, &shaders.clear}) {
                std::ranges::for_each(*each, [](const auto& two) { std::ignore = two[0].pipeline_ != nullptr ? two[0].waitReady() : Result::OK; });
            }
        }
        return shoot({320, 180}, 1.0F, 2.0F);
    };
    put(glowing("floor.glb", {0, 0, 1}, 1.0F), {0, 0, 0}, 20.0F);
    const vec3f left{-1.5F, 0, 2};
    const vec3f right{1.5F, 0, 2};
    const vec3f own{0.5F, 0.75F, 0.5F};
    const auto solid = show("opaque");
    EXPECT_TRUE(near(seen(solid, left), own, 0.02F));
    EXPECT_TRUE(near(seen(solid, right), own, 0.02F)) << "Something solid has no alpha.";
    const auto holes = show("mask");
    EXPECT_TRUE(near(seen(holes, left), own, 0.02F));
    EXPECT_TRUE(near(seen(holes, right), {0, 0, 1}, 0.02F));
    const auto clear = show("blend");
    EXPECT_TRUE(near(seen(clear, left), own, 0.02F));
    EXPECT_TRUE(near(seen(clear, right), {0, 0, 1}, 0.02F));

    // A mistake is a message, and the thing looks like others.
    files_.write("surfaces/broken.frag", "#version 460\nnonsense");
    files_.write("surfaces/broken.lua", R"(return { shader = "surfaces/broken.frag" })");
    files_.write("materials/broken.lua", R"(return { surface = "surfaces/broken", emission = "red" })");
    const Log log;
    EXPECT_TRUE(near(seen(show("broken"), left), {1, 0, 0}, 0.02F));
    EXPECT_NE(log.text().find("broken.frag"), std::string::npos) << log.text();
}

// Holes stay holes, and what is see-through stays see-through.
TEST_F(SceneClearTest, AFlashLeavesTheAlphaAlone) {
    night();
    put(glowing("floor.glb", {0, 0, 1}, 1.0F), {0, 0, 0}, 20.0F);
    auto leaf = squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}},
                        R"("name":"Leaf","alphaMode":"MASK","pbrMetallicRoughness":{"baseColorTexture":{"index":0}})");
    std::vector<vec4u8> pixels;
    pixels.reserve(usize{64} * 64);
    for (u32 i = 0; i < 64 * 64; ++i) {
        pixels.emplace_back(255, 255, 255, i % 64 < 32 ? 255 : 0);
    }
    leaf.addPicture(png({64, 64}, pixels));
    put(model("leaf.glb", leaf), {0, 0, 2});
    scene_.models.back().flash = Color::WHITE;
    const auto holes = shoot({320, 180});
    const f32 light = seen(holes, {-1.5F, 0, 2}).g;
    EXPECT_GT(light, 1.0F);
    EXPECT_TRUE(near(seen(holes, {-1.5F, 0, 2}), vec3f{light}, 0.02F));
    EXPECT_TRUE(near(seen(holes, {1.5F, 0, 2}), {0, 0, 1}, 0.002F)) << "Through the hole";

    scene_.models.resize(1);
    put(glowing("red.glb", {1, 0, 0}, 0.25F), {0, 0, 2});
    scene_.models.back().flash = Color::WHITE;
    EXPECT_TRUE(near(seen(shoot({320, 180}), {0, 0, 2}), glm::mix(vec3f{0, 0, 1}, vec3f{light}, 0.25F), 0.02F)) << "A material with alpha";
    scene_.models.resize(1);
    put(glowing("solid.glb", {1, 0, 0}, 1.0F), {0, 0, 2});
    scene_.models.back().flash = Color::WHITE;
    scene_.models.back().opacity = 0.5F;
    EXPECT_TRUE(near(seen(shoot({320, 180}), {0, 0, 2}), glm::mix(vec3f{0, 0, 1}, vec3f{light}, 0.5F), 0.02F)) << "The preview of a building";
}

TEST_F(SceneClearTest, OwnSurfacesFlashToo) {
    night();
    files_.write("surfaces/slime.frag", R"(#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    s.albedo = vec3(0, 0.5, 0);
    s.emission = vec3(0, 0.25, 0);
})");
    files_.write("surfaces/slime.lua", R"(return { shader = "surfaces/slime.frag" })");
    files_.write("materials/slime.lua", R"(return { surface = "surfaces/slime" })");
    Sources sources{.files = {{"pane.glb", squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}}, R"("name":"Look")").bytes()}}};
    sources.write("pane.glb.lua", R"(return { materials = { Look = "materials/slime" } })");
    write("pane.glb", sources);
    tell();
    put(Assets::i().model("pane.glb"), {-4, 0, 0});
    put(Assets::i().model("pane.glb"), {4, 0, 0});
    settle();
    std::ignore = shoot({320, 180});  // Its shader is wanted now.
    ASSERT_EQ(renderer_.others_.size(), 1);
    ASSERT_EQ(renderer_.others_.begin()->second.solid[0][0].waitReady(), Result::OK);
    scene_.models[1].flash = Color::WHITE;
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(seen(shot, {-4, 0, 0}), {0, 0.25F, 0}, 0.01F));
    EXPECT_TRUE(near(vec3f{shot.at("albedo", pixelOf({4, 0, 0}))}, {1, 1, 1}));
    EXPECT_GT(seen(shot, {4, 0, 0}).r, 1.0F);
}

// The shadow has the holes that a surface makes.
TEST_F(SceneClearTest, HolesOfOwnSurfacesAreInTheShadowToo) {
    addLook({.albedo = {1, 1, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    files_.write("surfaces/half.frag", R"(#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
void surface(SurfaceInput i, inout Surface s, inout float alpha) { alpha = i.pos.x < 40 ? 1 : 0; })");
    files_.write("surfaces/half.lua", R"(return { shader = "surfaces/half.frag" })");
    files_.write("materials/half.lua", R"(return { surface = "surfaces/half", alpha = "mask" })");
    Sources sources{.files = {{"pane.glb", squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}}, R"("name":"Look")").bytes()}}};
    sources.write("pane.glb.lua", R"(return { materials = { Look = "materials/half" } })");
    write("pane.glb", sources);
    tell();
    put(Assets::i().model("pane.glb"), {40, 0, 40}, 4.0F);  // Far to the right, and the sun is low there.
    settle();
    scene_.day = {.sun_dir = {1, 0, 1}, .sun_power = 1.0F, .sky_power = 0.0F};
    scene_.heights = {0, 41};
    std::ignore = shoot({320, 180});
    ASSERT_EQ(renderer_.others_.size(), 1);
    ASSERT_EQ(renderer_.others_.begin()->second.shadow[1][0].waitReady(), Result::OK);
    const auto shot = shoot({320, 180});
    EXPECT_LT(shot.at("lit", pixelOf({-2, 0, 0})).g, 0.01F);
    EXPECT_GT(shot.at("lit", pixelOf({2, 0, 0})).g, 0.5F);
}

TEST_F(SceneClearTest, ManyPanesNeedFewDraws) {
    night();
    const auto red = glowing("red.glb", {1, 0, 0}, 0.25F);
    const auto green = glowing("green.glb", {0, 1, 0}, 0.25F);
    for (u32 i = 0; i < 50; ++i) {
        put(red, {as<f32>(i) * 0.1F, 0, 1.0F + (0.01F * as<f32>(i))});
        put(green, {as<f32>(i) * 0.1F, 0, 3.0F + (0.01F * as<f32>(i))});
    }
    settle();
    u32 needed = 0;
    for (u32 i = 0; i < 10; ++i) {
        drawFrame([&](Graph& g) {
            auto out = renderer_.draw(g, scene_, 1.0F, {128, 72});
            const u32 before = threadAllocations();
            renderer_.drawAir(g, out);
            needed = threadAllocations() - before;
        });
    }
    EXPECT_EQ(renderer_.clear_draws_.size(), 2);
    EXPECT_TRUE(!COUNTS_ALLOCATIONS || needed == 0) << needed;
}

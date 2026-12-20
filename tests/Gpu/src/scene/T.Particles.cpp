#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "SceneTest.h"

namespace {
class ParticlesTest : public SceneTest {
  protected:
    /// One that stands still, as large as it says
    Particle& particle(const EffectPart& part, vec3f pos) {
        auto look = std::make_shared<EffectLook>();
        look->parts.push_back(part);
        const EffectPart* const kept = &look->parts.front();
        scene_.particles.looks.push_back(std::move(look));
        return scene_.particles.alive.emplace_back(Particle{.pos = pos, .age = 0.5F, .turn = 0.0F, .part = kept});
    }
    void night() { scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F}; }
    void floor(vec3f emission) {
        addLook({.albedo = {0.5F, 0.5F, 0.5F}, .emission = emission});
        box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    }
    [[nodiscard]] vec3f seen(const SceneShot& shot, vec3f pos) const { return vec3f{shot.at("seen", pixelOf(pos))}; }
};
}  // namespace

TEST_F(ParticlesTest, SomeAddLightAndOthersHide) {
    night();
    floor({0, 0, 1});
    const EffectPart fire{.size = vec2f{2.0F}, .color = {.from = Color{"#ff0000"}, .to = Color{"#ff0000"}}, .opacity = {1, 1}, .glow = 4.0F};
    EffectPart smoke = fire;
    smoke.cover = 1.0F;
    particle(fire, {-3, 0, 2});
    particle(smoke, {3, 0, 2});
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(seen(shot, {-3, 0, 2}), {4, 0, 1}, 0.08F));
    EXPECT_TRUE(near(seen(shot, {3, 0, 2}), {4, 0, 0}, 0.08F));
    EXPECT_TRUE(near(seen(shot, {0, 0, 0}), {0, 0, 1}, 0.002F));
    EXPECT_TRUE(near(vec3f{shot.at("lit", pixelOf({3, 0, 2}))}, {0, 0, 1}, 0.002F));
}

// Far ones first, together with glass
TEST_F(ParticlesTest, SmokeIsBetweenPanes) {
    night();
    floor({0, 0, 0});
    const auto pane = [&](const std::string& name, vec3f color, f32 z) {
        const auto look =
            fmt::format(R"("name":"Glow","alphaMode":"BLEND","emissiveFactor":[{},{},{}],"pbrMetallicRoughness":{{"baseColorFactor":[0,0,0,0.5]}})", color.r,
                        color.g, color.b);
        scene_.models.push_back({.model = model(name, squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}}, look)),
                                 .place = cook::Transform{.position = {0, 0, z}, .scale = vec3f{3.0F}}});
    };
    pane("below.glb", {1, 0, 0}, 1.0F);
    pane("above.glb", {0, 1, 0}, 5.0F);
    particle({.size = vec2f{4.0F}, .color = {.from = Color{"#0000ff"}, .to = Color{"#0000ff"}}, .opacity = {1, 1}, .cover = 1.0F}, {0, 0, 3});
    const auto shot = shoot({320, 180});
    const vec3f middle = seen(shot, {0, 0, 3});
    EXPECT_TRUE(near(middle, {0, 0.5F, 0.5F}, 0.03F)) << middle.r << " " << middle.g << " " << middle.b;
    ASSERT_EQ(renderer_.clear_draws_.size(), 3);
}

TEST_F(ParticlesTest, TheyAreSoftAtAWallAndHiddenBehindIt) {
    night();
    floor({0, 0, 0});
    const EffectPart part{.size = vec2f{2.0F}, .opacity = {1, 1}};
    particle(part, {-4, 0, 2});
    particle(part, {0, 0, 0.3F});  // Half of it is in the ground, but nobody sees an edge.
    particle(part, {4, 0, -1.5F});
    const auto shot = shoot({320, 180});
    EXPECT_NEAR(seen(shot, {-4, 0, 2}).g, 1.0F, 0.02F);
    const f32 half = seen(shot, {0, 0, 0.3F}).g;
    EXPECT_GT(half, 0.15F);
    EXPECT_LT(half, 0.5F);
    EXPECT_EQ(seen(shot, {4, 0, -1.5F}).g, 0.0F);
}

// A picture at any time between two steps is exact, and so is the same time twice.
TEST_F(ParticlesTest, TheyMoveBetweenSteps) {
    night();
    floor({0, 0, 0});
    Particle& one = particle({.size = vec2f{0.6F}, .opacity = {1, 1}}, {0, 0, 2});
    one.vel = {4, 0, 0};
    one.age = 1.0F;
    one.life = 5.0F;
    scene_.particles.dt = 0.5F;
    const auto early = shoot({320, 180}, 0.0F);
    const auto late = shoot({320, 180}, 1.0F);
    EXPECT_GT(seen(early, {2, 0, 2}).g, 0.9F);
    EXPECT_EQ(seen(early, {4, 0, 2}).g, 0.0F);
    EXPECT_GT(seen(late, {4, 0, 2}).g, 0.9F);
    EXPECT_EQ(shoot({320, 180}, 0.0F).images.at("seen"), early.images.at("seen"));
    scene_.particles.alive.front().age = 0.2F;
    EXPECT_EQ(seen(shoot({320, 180}, 0.0F), {0, 0, 2}).g, 0.0F) << "It is not born yet.";
}

TEST_F(ParticlesTest, SparksAreAsLongAsTheirWay) {
    night();
    floor({0, 0, 0});
    Particle& one = particle({.size = vec2f{0.4F}, .stretch = 0.1F, .opacity = {1, 1}}, {-10, 0, 2});
    one.vel = {20, 0, 0};
    one.life = 10.0F;
    const auto shot = shoot({320, 180});  // It is at 0 now, and 2.4 long.
    EXPECT_GT(seen(shot, {0, 0, 2}).g, 0.9F);
    EXPECT_GT(seen(shot, {0.9F, 0, 2}).g, 0.05F);
    EXPECT_EQ(seen(shot, {1.4F, 0, 2}).g, 0.0F);
    EXPECT_EQ(seen(shot, {0, 0.5F, 2}).g, 0.0F);
}

TEST_F(ParticlesTest, PicturesHaveFramesAndTheRightSideUp) {
    night();
    floor({0, 0, 0});
    // Two frames: the first one has a green upper half, and the second one is red.
    writePicture("strokes.png", {64, 32}, [](vec2u at) {
        return at.x >= 32 ? vec4u8{255, 0, 0, 255} : at.y < 16 ? vec4u8{0, 255, 0, 255} : vec4u8{0, 0, 0, 0};
    });
    tell();
    EffectPart part{.frames = 2, .size = vec2f{2.0F}, .opacity = {1, 1}, .cover = 1.0F};
    part.picture = Assets::i().texture("strokes.png");
    settle();
    particle(part, {-3, 0, 2}).age = 0.2F;
    particle(part, {3, 0, 2}).age = 0.7F;
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(seen(shot, {-3, 0.4F, 2.1F}), {0, 1, 0}, 0.02F));
    EXPECT_TRUE(near(seen(shot, {-3, -0.4F, 1.9F}), {0, 0, 0}, 0.02F));
    EXPECT_TRUE(near(seen(shot, {3, 0.4F, 2.1F}), {1, 0, 0}, 0.02F));
}

TEST_F(ParticlesTest, PicturesMayBeMultipliedWithTheirAlphaOrNot) {
    night();
    floor({0, 0, 0});
    const auto half = [](vec2u /*at*/) { return vec4u8{255, 0, 0, 128}; };
    writePicture("half.png", {64, 64}, half);
    writePicture("plain.png", {64, 64}, half, "premultiplied = false");
    tell();
    EffectPart multiplied{.size = vec2f{2.0F}, .opacity = {1, 1}};
    EffectPart plain = multiplied;
    multiplied.picture = Assets::i().texture("half.png");
    plain.picture = Assets::i().texture("plain.png");
    settle();
    particle(multiplied, {-3, 0, 2});
    particle(plain, {3, 0, 2});
    const auto shot = shoot({320, 180});
    EXPECT_TRUE(near(seen(shot, {-3, 0, 2}), {0.5F, 0, 0}, 0.02F));
    EXPECT_TRUE(near(seen(shot, {3, 0, 2}), {0.5F, 0, 0}, 0.02F));
}

TEST_F(ParticlesTest, SmokeIsDarkAtNightAndEffectsLightTheRoom) {
    night();
    indirect("MEDIUM");
    floor({0, 0, 0});
    particle({.size = vec2f{1.0F}, .opacity = {1, 1}, .cover = 1.0F, .lit = 1.0F}, {1, 0, 0.6F});
    EXPECT_LT(seen(shoot({320, 180}), {1, 0, 0.6F}).g, 0.001F);
    scene_.glows.emplace_back(GlowingLight{.center = {0, 0, 1}, .half_width = 0.3F, .half_height = 0.3F, .intensity = {3, 2, 1}});
    const auto shot = shoot({320, 180});
    EXPECT_GT(seen(shot, {1, 0, 0.6F}).r, 0.05F);
    // Below it: intensity / distance^2, on something that sends half of it back
    const vec3f ground = seen(shot, {0, 0, 0});
    EXPECT_NEAR(ground.r, 3.0F * 0.5F / std::numbers::pi_v<f32>, 0.1F);
    EXPECT_NEAR(ground.b, ground.r / 3.0F, 0.03F);
}

// A dust cloud beside a lamp gets a quarter of the light of a white card there, and in the shadow of a wall it has no sun.
TEST_F(ParticlesTest, DustGetsLampsAndShadow) {
    night();
    floor({0, 0, 0});
    const EffectPart dust{.size = vec2f{1.0F}, .opacity = {1, 1}, .cover = 1.0F, .lit = 1.0F};
    particle(dust, {-3, 0, 2});
    scene_.lamps.push_back({.pos = {-3, 0, 4}, .power = 4.0F, .reach = 100.0F});
    const vec3f lamp = seen(shoot({320, 180}), {-3, 0, 2});
    EXPECT_NEAR(lamp.r, 0.25F, 0.02F);
    scene_.lamps.back().shadow = true;
    EXPECT_NEAR(seen(shoot({320, 180}), {-3, 0, 2}).r, 0.25F, 0.02F);
    scene_.lamps.back().pos = {-3, 6, 3};
    box({-3, 3, 3}, {3, 0.1F, 3}, 0);  // Behind it, seen from the camera
    EXPECT_LT(seen(shoot({320, 180}), {-3, 0, 2}).r, 0.01F);
    scene_.models.pop_back();

    scene_.lamps.clear();
    scene_.particles.alive.clear();
    scene_.day.sun_power = 4.0F;
    scene_.day.sun_dir = glm::normalize(vec3f{1, 0, 1});
    box({2, 0, 4}, {0.2F, 3, 4}, 0);
    particle(dust, {0, 0, 1});
    particle(dust, {4, 0, 1});
    const auto shot = shoot({320, 180});
    EXPECT_LT(seen(shot, {0, 0, 1}).g, 0.02F);
    EXPECT_GT(seen(shot, {4, 0, 1}).g, 0.5F);
}

TEST_F(ParticlesTest, NothingOfTheFrameBeside) {
    night();
    floor({0, 0, 0});
    writePicture("frames.png", {256, 32}, [](vec2u at) { return (at.x / 32) % 2 == 0 ? vec4u8{0, 255, 0, 255} : vec4u8{255, 0, 0, 255}; });
    tell();
    EffectPart part{.frames = 8, .size = vec2f{0.4F}, .opacity = {1, 1}, .cover = 1.0F};
    part.picture = Assets::i().texture("frames.png");
    particle(part, {0, 0, 2}).age = 0.01F;
    const f32 first = seen(shoot({320, 180}), {0, 0, 2}).g;
    EXPECT_TRUE(first == 0.0F || (first > 0.9F && part.picture.ready())) << first << ". Until it is there, nothing is, and no grey square.";
    settle();
    for (const f32 size : {0.1F, 0.4F, 3.0F}) {
        scene_.particles.alive.front().size = size / 0.4F;
        const auto shot = shoot({320, 180});
        for (const vec4f& pixel : shot.images.at("seen")) {
            ASSERT_LT(pixel.r, 0.002F) << size;
        }
        EXPECT_GT(seen(shot, {0, 0, 2}).g, 0.3F) << size;
    }
}

TEST_F(ParticlesTest, ManyNeedNoMemory) {
    night();
    floor({0, 0, 0});
    particle({.opacity = {1, 1}}, {0, 0, 1});
    for (u32 i = 1; i < 4096; ++i) {
        Particle one = scene_.particles.alive.front();
        one.pos = {(as<f32>(i % 64) * 0.2F) - 6.0F, (as<f32>(i) / 640.0F) - 3.0F, 1.0F};
        scene_.particles.alive.push_back(one);
    }
    std::ignore = shoot({128, 72});
    EXPECT_EQ(renderer_.particles_.size(), 4096);
    EXPECT_EQ(renderer_.clear_draws_.size(), 1);
    drawFrame([&](Graph& /*g*/) {
        const u32 before = threadAllocations();
        renderer_.clear_draws_.clear();  // As for each picture
        renderer_.collect(scene_.particles, view_, 0.5F);
        std::ignore = renderer_.collectClear(view_);
        EXPECT_EQ(threadAllocations(), before);
    });
}

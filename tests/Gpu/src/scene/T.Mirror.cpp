#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>

#include "SceneTest.h"

// Flat water, and what it shows of the world above it.

namespace {
class MirrorTest : public SceneTest {
  protected:
    static constexpr f32 HEIGHT = 1.0F;
    static constexpr vec2u SIZE{320, 180};

    /// Shows only the mirror. The normal of its waves is the same everywhere.
    void water(vec2f bend = {}) {
        files_.write("surfaces/lake.frag", R"(#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    s.albedo = vec3(0);
    s.roughness = 1;
    s.normal = vec3(0, 0, -1);  // No light gets to it.
    s.emission = mirrored(i.pos, normalize(vec3(parameterVec2(0), 1))).rgb;
})");
        files_.write("surfaces/lake.lua", R"(return { shader = "surfaces/lake.frag", parameters = { bend = { type = "vec2" } } })");
        files_.write("materials/lake.lua", fmt::format(R"(return {{ surface = "surfaces/lake", alpha = "blend", bend = {{ {}, {} }} }})", bend.x, bend.y));
        Sources sources{.files = {{"lake.glb", squares({{.middle = {0, 0, 0}, .right = {1, 0, 0}, .down = {0, -1, 0}}}, R"("name":"Look")").bytes()}}};
        sources.write("lake.glb.lua", R"(return { materials = { Look = "materials/lake" } })");
        write("lake.glb", sources);
        tell();
        water_ = Assets::i().model("lake.glb");
        settle();
        scene_.models.push_back({.model = water_, .place = cook::Transform{.position = {0, 0, HEIGHT}, .scale = vec3f{30.0F}}, .order = -1});
        scene_.mirror = Mirror{.place = AABB{{-30, -30, HEIGHT}, {30, 30, HEIGHT}}, .scale = 1.0F};
        std::ignore = shoot(SIZE);  // Its shader is wanted now.
        for (const auto& [name, shaders] : renderer_.others_) {
            std::ranges::for_each(shaders.clear, [](const auto& two) { std::ignore = two[0].pipeline_ != nullptr ? two[0].waitReady() : Result::OK; });
        }
    }
    void night() { scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F}; }
    [[nodiscard]] vec3f seen(const SceneShot& shot, vec3f pos) const { return vec3f{shot.at("seen", pixelOf(pos))}; }
    /// The place on calm water where somebody sees that
    [[nodiscard]] vec3f inWater(vec3f pos) const {
        const vec3f eye = scene_.camera.now.pos;
        const vec3f way = vec3f{pos.x, pos.y, (2.0F * HEIGHT) - pos.z} - eye;
        return eye + (way * ((HEIGHT - eye.z) / way.z));
    }
    [[nodiscard]] bool hasMirror() {
        bool ret = false;
        std::ignore = drawFrame([&](Graph& g) {
            auto out = renderer_.draw(g, scene_, 1.0F, SIZE);
            renderer_.drawAir(g, out);
            ret = out.mirror.has_value();
        });
        return ret;
    }
    ModelHnd water_;
};
}  // namespace

TEST_F(MirrorTest, ShowsWhatIsAboveTheWater) {
    night();
    addLook({.albedo = vec3f{0.0F}, .emission = {1, 0, 0}});
    box({3, 2, 4}, vec3f{0.8F}, 0);
    water();
    const auto shot = shoot(SIZE);
    EXPECT_TRUE(near(seen(shot, inWater({3, 2, 3.2F})), {1, 0, 0}, 0.02F));
    EXPECT_TRUE(near(seen(shot, inWater({2.4F, 1.4F, 3.2F})), {1, 0, 0}, 0.02F)) << "Close to a corner";
    EXPECT_TRUE(near(seen(shot, inWater({1.9F, 2, 3.2F})), {0, 0, 0}, 0.02F)) << "Beside it";
    EXPECT_TRUE(near(seen(shot, inWater({-3, 2, 3.2F})), {0, 0, 0}, 0.02F)) << "On the wrong side";

    // The same with a smaller picture
    scene_.mirror->scale = 0.5F;
    EXPECT_TRUE(near(seen(shoot(SIZE), inWater({3, 2, 3.2F})), {1, 0, 0}, 0.02F));
}

// Everything that a camera below the water would see: sun, lamps, shadows, glass and sparks
TEST_F(MirrorTest, LooksLikeTheWorldFromBelow) {
    addLook({.albedo = {0.8F, 0.5F, 0.3F}});
    addLook({.albedo = {0.2F, 0.6F, 0.9F}, .roughness = 0.4F, .metal = 1.0F});
    box({-3, 1, 3}, {1.5F, 0.6F, 0.4F}, 0, glm::angleAxis(0.6F, vec3f{0, 1, 0}));
    box({2, 2, 4}, {0.5F, 1.0F, 1.0F}, 1, glm::angleAxis(0.8F, glm::normalize(vec3f{1, 1, 0})));
    box({5, -2, 2.5F}, {0.6F, 0.6F, 0.6F}, 0);
    scene_.models.push_back({.model = boxes_[0], .place = cook::Transform{.position = {-1, -3, 6}, .scale = vec3f{0.7F}}, .opacity = 0.5F});
    scene_.lamps = {{.pos = {0, 0, 1.5F}, .color = Color{"#ff8040"}, .power = 6.0F, .reach = 12.0F, .size = 0.1F, .shadow = true}};
    auto look = std::make_shared<EffectLook>();
    look->parts.push_back(
        {.life = {1.0F, 1.0F}, .size = {1.0F, 1.0F}, .color = {Color{0.2F, 1.0F, 0.2F}, Color{0.2F, 1.0F, 0.2F}}, .cover = 0.0F, .lit = 0.0F});
    scene_.particles.looks.push_back(look);
    scene_.particles.alive.push_back(Particle{.pos = {1, -3, 3}, .age = 0.5F, .part = &look->parts.front()});
    water();
    const auto shot = shoot(SIZE);

    // The same camera on the other side, without water
    const Camera above = scene_.camera.now;
    scene_.camera = above.mirrored(HEIGHT);
    scene_.mirror.reset();
    scene_.models.pop_back();
    const auto below = shoot(SIZE);
    u32 lit = 0;
    u32 wrong = 0;
    for (u32 y = 0; y < SIZE.y; ++y) {
        for (u32 x = 0; x < SIZE.x; ++x) {
            const vec3f is{shot.at("seen", {x, y})};
            const vec3f should{below.at("seen", {SIZE.x - 1 - x, y})};
            const bool is_water = shot.at("depth", {x, y}).x == 0.0F;  // The things themselves are in the way of some of it.
            const bool has_glass = glm::distance(is, vec3f{shot.at("lit", {x, y})}) > 0.0F;
            if (is_water && has_glass && glm::length(should) > 0.02F) {
                ++lit;
                wrong += glm::distance(is, should) > 0.05F * std::max(glm::length(should), 1.0F) ? 1 : 0;
            }
        }
    }
    EXPECT_GT(lit, 800U);
    EXPECT_LT(wrong, lit / 25) << "Of " << lit;
}

TEST_F(MirrorTest, NothingBelowTheWaterIsInIt) {
    night();
    addLook({.albedo = vec3f{0.0F}, .emission = {1, 0, 0}});
    addLook({.albedo = vec3f{0.0F}, .emission = {0, 0, 1}});
    box({3, 2, 4}, vec3f{0.8F}, 0);
    water();
    const auto alone = shoot(SIZE);
    box({3, 0, -2}, {6, 6, 1}, 1);                    // Between the red one and an eye below the water
    box({3, 2, -1}, {0.5F, 0.5F, HEIGHT + 0.9F}, 1);  // Nearly up to the surface
    const auto shot = shoot(SIZE);
    EXPECT_TRUE(near(seen(shot, inWater({3, 2, 3.2F})), {1, 0, 0}, 0.02F));
    EXPECT_LT(wrong(shot, alone, "seen", 0.02F), 1.0F);

    // What stands in the water is cut off there. Its reflection begins where it ends.
    box({-3, 0, 0}, {0.5F, 0.5F, 3}, 1);
    const auto post = shoot(SIZE);
    EXPECT_TRUE(near(seen(post, inWater({-3, -0.5F, 1.3F})), {0, 0, 1}, 0.02F));
    EXPECT_TRUE(near(seen(post, inWater({-3, -0.5F, 2.7F})), {0, 0, 1}, 0.02F));
    EXPECT_TRUE(near(seen(post, inWater({-3, -0.5F, 3.5F})), {0, 0, 0}, 0.02F));
}

TEST_F(MirrorTest, HasOnlyTheParticlesAboveTheWater) {
    night();
    auto look = std::make_shared<EffectLook>();
    look->parts.push_back({.size = vec2f{2.0F}, .color = {.from = Color{"#ff0000"}, .to = Color{"#ff0000"}}, .opacity = {1, 1}, .cover = 1.0F});
    const EffectPart* const part = &look->parts.front();
    scene_.particles.looks.push_back(std::move(look));
    water();
    scene_.models.back().order = 1;  // It covers what is in it, so only the mirror can show that.
    const auto alone = shoot(SIZE);
    scene_.particles.alive.push_back({.pos = {-3, 0, -1}, .age = 0.5F, .turn = 0.0F, .part = part});
    EXPECT_LT(wrong(shoot(SIZE), alone, "seen", 0.02F), 1.0F);
    scene_.particles.alive.push_back({.pos = {3, 2, 4}, .age = 0.5F, .turn = 0.0F, .part = part});
    EXPECT_TRUE(near(seen(shoot(SIZE), inWater({3, 2, 4})), {1, 0, 0}, 0.05F));
}

TEST_F(MirrorTest, WavesBendIt) {
    night();
    addLook({.albedo = vec3f{0.0F}, .emission = {1, 0, 0}});
    box({2, 2, 5}, {1.2F, 1.2F, 0.5F}, 0);
    const vec2f bend{0.06F, 0.04F};
    water(bend);
    const auto shot = shoot(SIZE);
    // Where the light of its lower side goes to the eye, when the water leans that way
    const vec3f normal = glm::normalize(vec3f{bend, 1.0F});
    const vec3f eye = scene_.camera.now.pos;
    vec3f best{0.0F};
    f32 closest = 1e9F;
    for (i32 y = -100; y < 100; ++y) {
        for (i32 x = -100; x < 100; ++x) {
            const vec3f place{as<f32>(x) * 0.05F, as<f32>(y) * 0.05F, HEIGHT};
            const vec3f way = glm::reflect(place - eye, normal);
            const vec3f hit = place + (way * ((4.5F - HEIGHT) / way.z));
            if (const f32 distance = glm::distance(hit, vec3f{2, 2, 4.5F}); distance < closest) {
                closest = distance;
                best = place;
            }
        }
    }
    ASSERT_LT(closest, 0.1F);
    ASSERT_GT(glm::distance(best, inWater({2, 2, 4.5F})), 0.3F);
    for (const vec2f to : {vec2f{0, 0}, {0.7F, 0}, {-0.7F, 0}, {0, 0.7F}, {0, -0.7F}}) {
        EXPECT_TRUE(near(seen(shot, best + vec3f{to, 0}), {1, 0, 0}, 0.02F)) << to.x << ' ' << to.y;
    }
    for (const vec2f to : {vec2f{1.6F, 0}, {-1.6F, 0}, {0, 1.6F}, {0, -1.6F}}) {
        EXPECT_TRUE(near(seen(shot, best + vec3f{to, 0}), {0, 0, 0}, 0.02F)) << to.x << ' ' << to.y;
    }
}

TEST_F(MirrorTest, OnlyWhereSomebodySeesIt) {
    night();
    addLook({.albedo = vec3f{0.0F}, .emission = {1, 0, 0}});
    box({3, 2, 4}, vec3f{0.8F}, 0);
    EXPECT_FALSE(hasMirror());
    water();
    EXPECT_TRUE(hasMirror());
    scene_.mirror->place = AABB{{60, 60, HEIGHT}, {70, 70, HEIGHT}};
    EXPECT_FALSE(hasMirror());
    scene_.mirror->place = AABB{{-30, -30, HEIGHT}, {30, 30, HEIGHT}};
    scene_.camera = Camera::lookAt({0, -5, 0.5F}, {0, 0, 0.5F});
    EXPECT_FALSE(hasMirror()) << "From below, water is no mirror here.";
    EXPECT_TRUE(near(vec3f{shoot(SIZE).at("seen", SIZE / 2U)}, {0, 0, 0}, 0.02F));
    scene_.camera = gameCamera();
    for (const f32 scale : {0.0F, -1.0F, std::nanf(""), 1e9F}) {
        scene_.mirror->scale = scale;
        std::ignore = shoot(SIZE);  // It says nothing and does not stop.
    }
}

// The mirror has no probes of its own: it asks those of the picture.
TEST_F(MirrorTest, HasTheLightFromAllAround) {
    night();
    indirect("HIGH");
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    addLook({.albedo = vec3f{0.9F}});
    addLook({.albedo = vec3f{0.0F}, .emission = {0, 8, 0}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({0, 5, 2}, {1, 1, 2}, 1);
    box({0, 2, 2}, {0.6F, 0.6F, 0.6F}, 2);
    water();
    scene_.mirror->place = AABB{{-30, -30, HEIGHT}, {30, 30, HEIGHT}};
    const auto shot = shoot(SIZE);
    const vec3f front{0, 4, 3};
    const vec3f direct = seen(shot, front + vec3f{0, 0, 0.9F});
    const vec3f mirrored = seen(shot, inWater({1.0F - 0.2F, 4, 1.5F}));
    EXPECT_GT(direct.g, 0.05F);
    EXPECT_GT(mirrored.g, 0.3F * direct.g);
    EXPECT_LT(mirrored.g, 4.0F * direct.g);
    EXPECT_LT(mirrored.r, 0.1F * mirrored.g);
}

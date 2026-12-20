#include "SceneTest.h"

namespace {
class LiveMeshTest : public SceneTest {
  protected:
    MaterialHnd green() {
        files_.write("green.lua", R"(return { tint = "#20c040", roughness = 1 })");
        tell();
        auto ret = Assets::i().material("green");
        settle();
        EXPECT_TRUE(ret.ready());
        return ret;
    }
};

// The same box twice, once from a file and once made here, with the material of that file
TEST_F(LiveMeshTest, LooksLikeAModel) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    addLook({.albedo = {0.2F, 0.7F, 0.3F}, .roughness = 0.6F});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({1, 2, 1}, {1, 0.5F, 1.5F}, 1, glm::angleAxis(0.5F, vec3f{0, 0, 1}));
    const auto material = Assets::i().material("box1.glb#Look");
    settle();
    ASSERT_TRUE(material.ready());
    for (const f32 opacity : {1.0F, 0.5F}) {
        SceneModel& one = scene_.models.back();
        one.opacity = opacity;
        one.live = nullptr;
        const auto file = shoot({320, 180});
        one.live = liveBox(material, vec3f{2.0F});
        const auto live = shoot({320, 180});
        for (const auto* image : {"albedo", "normal", "depth", "lit", "seen"}) {
            EXPECT_LT(wrong(file, live, image, 0.01F), 1.0F) << image << " with opacity " << opacity;
        }
    }
}

// First it is in the memory of the frame and then on the card, and nobody sees a difference.
TEST_F(LiveMeshTest, LooksTheSameWhenItGetsOlder) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    const MaterialHnd material = green();
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    const cook::Transform place{.position = {1, 2, 1}, .rotation = glm::angleAxis(0.5F, vec3f{0, 0, 1}), .scale = {2, 1, 3}};
    const LiveMeshPtr live = liveBox(material);
    EXPECT_EQ(live->bounds().min(), vec3f{-0.5F});
    scene_.models.push_back({.live = live, .place = place});
    const auto young = shoot({320, 180});
    const auto top = young.at("albedo", pixelOf({1, 2, 2.5F}));
    EXPECT_GT(top.g, top.r + 0.3F);
    EXPECT_TRUE(near(young.normal(pixelOf({1, 2, 2.5F})), {0, 0, 1}));
    EXPECT_LT(young.at("lit", pixelOf({1, 2, 2.5F})).r, young.at("lit", pixelOf({-6, 2, -0.5F})).r);

    for (int i = 0; i < 40 && (!live->buffer_ || !live->buffer_->ready()); ++i) {
        (void)shoot({64, 36});
    }
    ASSERT_TRUE(live->buffer_ && live->buffer_->ready());
    const auto old = shoot({320, 180});
    for (const auto* image : {"albedo", "normal", "depth", "lit"}) {
        EXPECT_EQ(wrong(young, old, image, 0.0001F), 0.0F) << image;
    }
}

TEST_F(LiveMeshTest, AnotherShapeInEveryPicture) {
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    const MaterialHnd material = green();
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.models.push_back({});
    for (int i = 0; i < 12; ++i) {
        const bool is_wide = i % 2 == 0;
        scene_.models.back() = {.live = liveBox(material, {is_wide ? 8.0F : 1.0F, 1, 1}), .place = cook::Transform{.position = {0, 0, 0.5F}}};
        const auto shot = shoot({160, 90});
        EXPECT_EQ(shot.at("albedo", pixelOf({3, 0, 1})).g > shot.at("albedo", pixelOf({3, 0, 1})).r + 0.3F, is_wide) << i;
    }
}

TEST_F(LiveMeshTest, NeedsNoName) {
    const std::vector<LiveMesh::Point> points{{.pos = {0, 0, 0}}, {.pos = {1, 0, 0}}, {.pos = {0, 1, 0}}};
    const std::vector<u16> indices{0, 1, 2};
    const auto live = std::make_shared<const LiveMesh>(LiveMesh::CI{.points = points, .indices = indices});
    scene_.models.push_back({.live = live});
    for (int i = 0; i < 12; ++i) {  // Long enough for a buffer of its own
        (void)shoot({64, 36});
    }
    EXPECT_TRUE(live->buffer_);
}

TEST_F(LiveMeshTest, NumbersHaveToBeFinite) {
    const std::vector<u16> indices{0, 1, 2};
    const std::vector<LiveMesh::Point> good{{.pos = {0, 0, 0}}, {.pos = {1, 0, 0}}, {.pos = {0, 1, 0}}};
    const auto is_empty = [&](const LiveMesh::Point& last, std::optional<AABB> box = {}) {
        auto points = good;
        points.back() = last;
        return LiveMesh{LiveMesh::CI{.name = "Not finite", .points = points, .indices = indices, .box = box}}.info_.submeshes.empty();
    };
    EXPECT_FALSE(is_empty(good.back()));
    for (const f32 bad : {NAN, INFINITY, -INFINITY}) {
        EXPECT_TRUE(is_empty({.pos = {0, bad, 0}}));
        EXPECT_TRUE(is_empty({.pos = {0, 1, 0}, .uv = {bad, 0}}));
        EXPECT_TRUE(is_empty({.pos = {0, 1, 0}, .color = Color{1, bad, 1}}));
        EXPECT_TRUE(is_empty(good.back(), AABB{vec3f{0.0F}, vec3f{1, 1, bad}}));
        EXPECT_FALSE(is_empty({.pos = {0, 1, 0}, .normal = {bad, 0, 0}}));  // Points up instead
    }
}

TEST_F(LiveMeshTest, NonsenseIsEmpty) {
    const std::vector<LiveMesh::Point> points(3);
    const auto make = [&](const std::vector<u16>& indices) {
        return std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Nonsense", .points = points, .indices = indices});
    };
    for (const auto& mesh : {make({0, 1}), make({0, 1, 3}), make({})}) {
        EXPECT_TRUE(mesh->info_.submeshes.empty());
        scene_.models.push_back({.live = mesh});
    }
    (void)shoot({64, 36});  // Draws nothing, and nothing happens.
}
}  // namespace

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "TestUtils.h"
#include "mle/math/Heightfield.h"
#include "mle/utils/RNG.h"

namespace {
constexpr vec3f DOWN{0.0F, 0.0F, -1.0F};
constexpr vec3f UP{0.0F, 0.0F, 1.0F};

/// The same ground, written down again in the simplest way.
struct Slow {
    Heightfield::CI ci;
    std::vector<f32> heights;

    [[nodiscard]] vec2d last() const { return vec2d{ci.size} - 1.0; }
    [[nodiscard]] f64 corner(vec2d p) const { return heights[as<usize>((p.y * ci.size.x) + p.x)]; }

    /// Of a place in cells
    [[nodiscard]] f64 height(vec2d p) const {
        p = glm::clamp(p, vec2d{0.0}, last());
        const vec2d a = glm::min(glm::floor(p), last() - 1.0);
        const vec2d f = p - a;
        const f64 h = corner(a);
        const f64 opposite = corner(a + 1.0);
        if (f.x > f.y) {
            const f64 right = corner(a + vec2d{1.0, 0.0});
            return h + (f.x * (right - h)) + (f.y * (opposite - right));
        }
        const f64 left = corner(a + vec2d{0.0, 1.0});
        return h + (f.y * (left - h)) + (f.x * (opposite - left));
    }

    /// Where a ray is above the ground: at its start and at every line of the whole grid. In between it is straight.
    struct Path {
        std::vector<vec2d> points;  ///< Distance along the ray and above the ground
        f64 slope_at_end{};

        /// Distance to the ground, if it was moved up by `lift`. Infinite when the ray misses it.
        [[nodiscard]] f64 hit(f64 lift) const {
            vec2d a = points[0];
            if (a.y <= lift) {
                return 0.0;
            }
            for (const vec2d b : points) {
                if (b.y <= lift) {
                    return a.x + ((b.x - a.x) * (a.y - lift) / (a.y - b.y));
                }
                a = b;
            }
            return slope_at_end < -1e-9 ? a.x - ((a.y - lift) / slope_at_end) : inf<f64>();
        }
    };

    [[nodiscard]] Path pathOf(const Ray3f& ray) const {
        const vec2d from = (vec2d{ray.origin()} - vec2d{ci.origin}) / as<f64>(ci.cell);
        const vec2d dir = vec2d{ray.direction()} / as<f64>(ci.cell);
        const auto above = [&](f64 t) { return ray.origin().z + (ray.direction().z * t) - height(from + (dir * t)); };
        Path ret{.points = {{0.0, above(0.0)}}};
        const auto cut = [&](f64 t) {
            if (t > 0.0 && t < 1e12) {
                ret.points.emplace_back(t, above(t));
            }
        };
        const vec2i size{ci.size};
        for (int x = 0; x < size.x; ++x) {
            cut((x - from.x) / dir.x);
        }
        for (int y = 0; y < size.y; ++y) {
            cut((y - from.y) / dir.y);
        }
        for (int d = 1 - size.y; d < size.x; ++d) {
            cut((d - from.x + from.y) / (dir.x - dir.y));
        }
        std::ranges::sort(ret.points, {}, &vec2d::x);
        const vec2d end = ret.points.back();
        ret.slope_at_end = (above(end.x + end.x + 1.0) - end.y) / (end.x + 1.0);
        return ret;
    }
};

/// A ray that only touches the ground may hit or miss. So the right answer is between those of a slightly higher and a lower ground.
void expectLikeSlow(const Heightfield& ground, const Slow& slow, const Ray3f& ray, f64 eps) {
    const auto got = ground.raycast(ray);
    const f64 distance = got ? as<f64>(*got) : inf<f64>();
    const auto path = slow.pathOf(ray);
    ASSERT_GE(distance, path.hit(eps) * (1.0 - 1e-6)) << fmt::format("{} on {}", ray, slow.ci.size);
    ASSERT_LE(distance, path.hit(-eps) * (1.0 + 1e-6)) << fmt::format("{} on {}", ray, slow.ci.size);
}

/// One of every kind that a map can have
std::vector<Slow> grounds(RNG& rng) {
    std::vector<Slow> ret;
    const auto add = [&](vec2u size, f32 cell, vec2f origin, const auto& height) {
        Slow ground{.ci = {.origin = origin, .cell = cell, .size = size}, .heights = {}};
        for (u32 i = 0; i < size.x * size.y; ++i) {
            ground.heights.push_back(height());
        }
        ret.push_back(std::move(ground));
    };
    const auto hills = [&] { return rng.rngf(-2.0F, 3.0F); };
    add({2, 2}, 1.0F, {0.0F, 0.0F}, hills);
    add({9, 7}, 0.5F, {-2.0F, -1.5F}, hills);
    add({9, 7}, 0.5F, {-2.0F, -1.5F}, [] { return 0.0F; });
    add({3, 20}, 1.3F, {5.0F, -9.0F}, [] { return -7.7F; });
    add({9, 7}, 2.0F, {10'000.0F, -10'000.0F}, hills);
    add({9, 7}, 100.0F, {-400.0F, -300.0F}, [&] { return rng.rngf(-1.0F, 1.0F) * 1e6F; });
    add({21, 18}, 1.0F, {-10.0F, -8.0F}, [&] { return rng.maybe(0.1F) ? 4.0F : 0.0F; });  // Mostly equal
    return ret;
}

vec3f randomIn(RNG& rng, const Slow& ground, f32 beyond) {
    const vec2f size = vec2f{ground.last()} * ground.ci.cell;
    const f32 x = rng.rngf(-beyond, 1.0F + beyond);
    const f32 y = rng.rngf(-beyond, 1.0F + beyond);
    const auto [low, high] = std::ranges::minmax(ground.heights);
    const f32 z = rng.rngf(low, high + ((high - low) * 0.5F) + ground.ci.cell);
    return {ground.ci.origin + (size * vec2f{x, y}), z};
}

/// Everything a game may do, and most of all what goes along lines and through corners.
Ray3f randomRay(RNG& rng, const Slow& ground) {
    const f32 cell = ground.ci.cell;
    vec3f from = randomIn(rng, ground, 0.4F);
    vec3f to = randomIn(rng, ground, 0.1F);
    const auto to_corner = [&](vec3f& p) {
        const vec2f corner = glm::round((vec2f{p} - ground.ci.origin) / cell);
        p = {ground.ci.origin + (corner * cell), p.z};
    };
    switch (rng.rngu(0, 9)) {
        case 0:
            to = from + DOWN;
            break;
        case 1:
            to = {to.x, to.y, from.z};
            break;
        case 2:
            to = {to.x, from.y, to.z};
            break;
        case 3:  // Along the cuts
            to = from + vec3f{cell, cell, rng.rngf(-cell, 0.0F)};
            break;
        case 4:
            to_corner(to);
            break;
        case 5:
            to_corner(from);
            to_corner(to);
            break;
        case 6:
            to_corner(from);
            to = from + vec3f{0.0F, -cell, 0.0F};
            break;
        case 7:
            from.z += 30.0F * cell;
            break;
        default:
            break;
    }
    return Ray3f::fromTo(from, to);
}
}  // namespace

TEST(Heightfield, HasTheHeightOfItsTriangles) {
    RNG rng{1};
    for (const auto& slow : grounds(rng)) {
        const Heightfield ground{slow.ci, slow.heights};
        for (int i = 0; i < 15'000; ++i) {
            const vec2f p{randomIn(rng, slow, 0.3F)};
            const vec2d cells = (vec2d{p} - vec2d{slow.ci.origin}) / as<f64>(slow.ci.cell);
            const auto expected = as<f32>(slow.height(cells));
            ASSERT_NEAR(ground.height(p), expected, 1e-6F + (std::abs(expected) * 1e-6F)) << fmt::format("{} of {}", p, slow.ci.size);

            // The normal has to fit to the heights around, if they are all in one triangle.
            const f64 step = 1e-3;
            const vec2d f = glm::fract(cells);
            const bool in_one = glm::all(glm::greaterThan(f, vec2d{step})) && glm::all(glm::lessThan(f, vec2d{1.0 - step})) && std::abs(f.x - f.y) > step;
            if (in_one) {
                const f64 dx = (slow.height(cells + vec2d{step, 0.0}) - slow.height(cells)) / (step * slow.ci.cell);
                const f64 dy = (slow.height(cells + vec2d{0.0, step}) - slow.height(cells)) / (step * slow.ci.cell);
                const bool outside = glm::any(glm::lessThan(cells, vec2d{0.0})) || glm::any(glm::greaterThan(cells, slow.last()));
                const vec3f normal = outside ? UP : vec3f{glm::normalize(vec3d{-dx, -dy, 1.0})};
                ASSERT_NEAR(glm::distance(ground.normal(p), normal), 0.0F, 1e-4F) << fmt::format("{} of {}", p, slow.ci.size);
            }
        }
    }
}

TEST(Heightfield, RaysHitWhatASlowSearchFinds) {
    RNG rng{2};
    for (const auto& slow : grounds(rng)) {
        const Heightfield ground{slow.ci, slow.heights};
        const f32 scale = std::max(1.0F, std::ranges::max(slow.heights)) + glm::length(slow.ci.origin);
        int hits = 0;
        const int rays = slow.ci.size.x == 2 ? 40'000 : 10'000;
        for (int i = 0; i < rays; ++i) {
            const Ray3f ray = randomRay(rng, slow);
            ASSERT_NO_FATAL_FAILURE(expectLikeSlow(ground, slow, ray, 1e-6 * scale));
            const auto got = ground.raycast(ray);
            hits += got && *got > 0.0F ? 1 : 0;
        }
        EXPECT_GT(hits, rays / 4) << fmt::format("{}", slow.ci.size);
        EXPECT_LT(hits, rays * 9 / 10) << fmt::format("{}", slow.ci.size);
    }
}

TEST(Heightfield, RaysFindTheirWayOverALongMap) {
    RNG rng{3};
    Slow slow{.ci = {.origin = {-250.0F, 3.0F}, .cell = 0.5F, .size = {1'000, 3}}, .heights = {}};
    for (int i = 0; i < 3'000; ++i) {
        slow.heights.push_back(rng.maybe(0.01F) ? 1.0F : rng.rngf(0.0F, 0.2F));
    }
    const Heightfield ground{slow.ci, slow.heights};
    f32 farthest = 0.0F;
    for (int i = 0; i < 300; ++i) {
        const Ray3f ray = Ray3f::fromTo({rng.rngf(-260.0F, 260.0F), rng.rngf(2.9F, 4.1F), rng.rngf(0.2F, 1.1F)},
                                        {rng.maybe() ? 300.0F : -300.0F, rng.rngf(2.9F, 4.1F), rng.rngf(-1.0F, 1.0F)});
        ASSERT_NO_FATAL_FAILURE(expectLikeSlow(ground, slow, ray, 1e-5));
        farthest = std::max(farthest, ground.raycast(ray).value_or(0.0F));
    }
    EXPECT_GT(farthest, 200.0F);
}

// The terrain is drawn with the same triangles. Whoever changes this has to change the picture too.
TEST(Heightfield, IsCutFromTheFirstToTheOppositeCorner) {
    const Heightfield ground{{.size = {2, 2}}, {0.0F, 1.0F, 0.0F, 0.0F}};  // Only the corner at x is high
    EXPECT_FLOAT_EQ(ground.height({0.75F, 0.25F}), 0.5F);
    EXPECT_FLOAT_EQ(ground.height({0.5F, 0.5F}), 0.0F);
    EXPECT_FLOAT_EQ(ground.height({0.25F, 0.75F}), 0.0F);
    EXPECT_EQ(ground.normal({0.25F, 0.75F}), UP);
    EXPECT_NEAR(glm::distance(ground.normal({0.75F, 0.25F}), glm::normalize(vec3f{-1.0F, 1.0F, 1.0F})), 0.0F, 1e-6F);
}

TEST(Heightfield, GoesOnBehindTheBorder) {
    const Heightfield ground{{.size = {2, 2}}, {1.0F, 2.0F, 3.0F, 4.0F}};
    EXPECT_FLOAT_EQ(ground.height({-5.0F, 0.5F}), 2.0F);
    EXPECT_FLOAT_EQ(ground.height({0.5F, 1e30F}), 3.5F);
    EXPECT_FLOAT_EQ(ground.height({inf<f32>(), -inf<f32>()}), 2.0F);
    EXPECT_EQ(ground.normal({-5.0F, 0.5F}), UP);
    EXPECT_NE(ground.normal({1.0F, 1.0F}), UP) << "the border belongs to the field";
    EXPECT_FLOAT_EQ((ground.raycast({{9.0F, -9.0F, 10.0F}, DOWN}).value_or(-1.0F)), 8.0F);
}

TEST(Heightfield, IsSolidBelow) {
    const Heightfield flat;
    EXPECT_EQ(flat.raycast({{0.5F, 0.5F, -1.0F}, UP}), 0.0F);
    EXPECT_EQ(flat.raycast({{0.5F, 0.5F, 0.0F}, UP}), 0.0F) << "on the ground";
    EXPECT_FALSE(flat.raycast({{0.5F, 0.5F, 1.0F}, UP}).has_value());
    EXPECT_FALSE((flat.raycast({{0.5F, 0.5F, 1.0F}, {1.0F, 0.0F, 0.0F}}).has_value()));
}

// Blocks of cells share their borders, and each of them has to notice a change.
TEST(Heightfield, RaysSeeAChangeOfEveryCorner) {
    const Heightfield::CI ci{.origin = {0.0F, 0.0F}, .cell = 1.0F, .size = {35, 20}};
    Heightfield ground{ci, std::vector<f32>(700)};
    for (i32 y = 0; y < 20; ++y) {
        for (i32 x = 0; x < 35; ++x) {
            const vec2f place{x, y};
            const Ray3f along_x{{-10.0F, place.y, 5.0F}, {1.0F, 0.0F, 0.0F}};
            const Ray3f along_y{{place.x, 30.0F, 5.0F}, {0.0F, -1.0F, 0.0F}};
            ground.set({x, y, 1, 1}, std::array{10.0F});
            // The border goes on outside, so there the ray starts below the ground.
            ASSERT_FLOAT_EQ(ground.raycast(along_x).value_or(-1.0F), x == 0 ? 0.0F : 9.5F + place.x);
            ASSERT_FLOAT_EQ(ground.raycast(along_y).value_or(-1.0F), y == 19 ? 0.0F : 29.5F - place.y);
            ground.set({x, y, 1, 1}, std::array{0.0F});
            ASSERT_FALSE(ground.raycast(along_x).has_value());
            ASSERT_FALSE(ground.raycast(along_y).has_value());
        }
    }
}

TEST(Heightfield, SetChangesOnlyItsPart) {
    Heightfield ground{{.origin = {-2.0F, -2.0F}, .cell = 1.0F, .size = {5, 4}}, std::vector<f32>(20, 1.0F)};
    const Heightfield before = ground;
    // A crater of 3x2 corners that hangs over the first corner
    ground.set({-1, -1, 3, 2}, std::array{91.0F, 92.0F, 93.0F, 94.0F, 5.0F, 6.0F});
    std::vector<f32> expected(20, 1.0F);
    expected[0] = 5.0F;
    expected[1] = 6.0F;
    EXPECT_TRUE(std::ranges::equal(ground.heights(), expected));
    ground.set({4, 3, 2, 2}, std::array{7.0F, 97.0F, 98.0F, 99.0F});
    expected[19] = 7.0F;
    EXPECT_TRUE(std::ranges::equal(ground.heights(), expected));

    ground.set({5, 0, 1, 1}, std::array{99.0F});
    ground.set({max<i32>(), max<i32>(), 1, 1}, std::array{99.0F});
    ground.set({0, 0, 0, 0}, {});
    ground.set({0, 0, 2, 2}, std::array{99.0F});  // Too few
    EXPECT_TRUE(std::ranges::equal(ground.heights(), expected));
    EXPECT_FLOAT_EQ(before.height({-2.0F, -2.0F}), 1.0F) << "a copy is a ground of its own";
}

TEST(Heightfield, FindsTheCornersOfAnArea) {
    Heightfield ground{{.origin = {10.0F, 20.0F}, .cell = 0.5F, .size = {5, 4}}, std::vector<f32>(20)};
    EXPECT_EQ(ground.cornersIn({10.4F, 20.5F, 1.1F, 0.5F}), (Recti{1, 1, 3, 2}));
    EXPECT_EQ(ground.cornersIn({0.0F, 0.0F, 100.0F, 100.0F}), (Recti{0, 0, 5, 4}));
    EXPECT_EQ(ground.cornersIn({10.1F, 20.1F, 0.2F, 0.2F}), Recti{}) << "between the corners";
    EXPECT_EQ(ground.cornersIn({50.0F, 20.0F, 1.0F, 1.0F}), Recti{});
    EXPECT_EQ(ground.cornersIn({nan<f32>(), 20.0F, 1.0F, 1.0F}), Recti{});
    EXPECT_EQ(ground.cornerPos({1, 3}), (vec2f{10.5F, 21.5F}));

    const Recti crater = ground.cornersIn({10.5F, 20.5F, 1.0F, 0.5F});
    ground.set(crater, std::vector<f32>(as<usize>(crater.width() * crater.height()), -3.0F));
    EXPECT_EQ(ground.height({11.0F, 20.75F}), -3.0F);
    EXPECT_EQ(ground.height({12.0F, 20.75F}), 0.0F);
}

TEST(Heightfield, FindsTheCornersOnTheEdgeOfAnArea) {
    // No float is exactly 0.1.
    const Heightfield ground{{.cell = 0.1F, .size = {20, 20}}, std::vector<f32>(400)};
    for (i32 i = 0; i < 15; ++i) {
        const vec2f from = ground.cornerPos({i, i});
        EXPECT_EQ(ground.cornersIn({from.x, from.y, 0.45F, 0.45F}), (Recti{i, i, 5, 5})) << i;
        EXPECT_EQ(ground.cornersIn({0.0F, 0.0F, from.x, from.y}), (Recti{0, 0, i + 1, i + 1})) << i;
    }
}

TEST(Heightfield, RasterizeFindsAGroundInItsTriangles) {
    RNG rng{4};
    const Heightfield::CI ci{.origin = {-7.0F, 3.0F}, .cell = 0.4F, .size = {23, 17}};
    std::vector<f32> heights(391);
    std::ranges::generate(heights, [&] { return rng.rngf(-1.0F, 1.0F); });
    const Heightfield ground{ci, heights};
    std::vector<Heightfield::Triangle> triangles;
    const auto corner = [&](i32 x, i32 y) { return vec3f{ground.cornerPos({x, y}), heights[as<usize>((y * 23) + x)]}; };
    for (i32 y = 0; y < 16; ++y) {
        for (i32 x = 0; x < 22; ++x) {
            triangles.push_back({corner(x, y), corner(x + 1, y), corner(x + 1, y + 1)});
            triangles.push_back({corner(x, y), corner(x + 1, y + 1), corner(x, y + 1)});
        }
    }
    for (auto& t : triangles) {
        rng.shuffle(std::span<vec3f>{t});  // Both sides count
    }
    rng.shuffle(std::span{triangles});
    const auto got = Heightfield::rasterize(ci, triangles);
    for (usize i = 0; i < heights.size(); ++i) {
        // A corner may be a hair outside of its triangle.
        ASSERT_NEAR(got.heights()[i], heights[i], 0.05F) << i;
    }
}

TEST(Heightfield, RasterizeMakesARoom) {
    std::vector<Heightfield::Triangle> triangles;
    const auto quad = [&](vec3f a, vec3f b, vec3f c, vec3f d) {
        triangles.push_back({a, b, c});
        triangles.push_back({a, c, d});
    };
    const auto floor = [&](f32 x0, f32 x1, f32 z0, f32 z1) { quad({x0, 0, z0}, {x1, 0, z1}, {x1, 4, z1}, {x0, 4, z0}); };
    floor(0.0F, 3.999F, 0.0F, 0.0F);
    floor(4.001F, 6.0F, 1.0F, 1.0F);                             // A step, and a gap that no foot falls into
    floor(6.0F, 9.0F, 1.0F, 4.0F);                               // A ramp
    floor(0.0F, 9.0F, -0.5F, -0.5F);                             // The lower side of the floor
    floor(0.0F, 9.0F, 8.0F, 8.0F);                               // A roof
    quad({1.999F, 0, 0}, {1.999F, 4, 0}, {2, 4, 4}, {2, 0, 4});  // A wall, not quite upright
    const Heightfield room = Heightfield::rasterize({.size = {12, 5}}, triangles, 5.0F, -9.0F);
    for (i32 y = 0; y <= 4; ++y) {
        const auto row = room.heights().subspan(as<usize>(y) * 12, 12);
        const std::array expected{0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 1.0F, 1.0F, 2.0F, 3.0F, 4.0F, -9.0F, -9.0F};
        for (usize x = 0; x < 12; ++x) {
            EXPECT_NEAR(row[x], expected.at(x), 1e-5F) << x << ", " << y;
        }
    }
    EXPECT_EQ(Heightfield::rasterize({.size = {12, 5}}, triangles).height({3.0F, 1.0F}), 8.0F) << "the roof without a limit";
}

TEST(Heightfield, SurvivesNonsense) {
    const std::array bad{nan<f32>(), inf<f32>(), -inf<f32>(), 1e30F, -1e30F, max<f32>(), -max<f32>(), 0.0F, 1e-40F};
    const Heightfield hill{{.size = {3, 3}}, {0.0F, 0.0F, 0.0F, 0.0F, 5.0F, 0.0F, 0.0F, 0.0F, 0.0F}};
    for (const f32 a : bad) {
        for (const f32 b : bad) {
            for (const f32 c : bad) {
                EXPECT_TRUE(std::isfinite(hill.height({a, b})));
                EXPECT_TRUE(std::isfinite(hill.normal({a, b}).x));
                for (const vec3f v : {vec3f{a, b, c}, vec3f{c, a, 1.0F}, vec3f{1.0F, b, a}}) {
                    for (const auto& ray : {Ray3f{v, DOWN}, Ray3f{{1.0F, 1.0F, 9.0F}, v}, Ray3f{v, {b, 1.0F, -1.0F}}}) {
                        const auto t = hill.raycast(ray);
                        EXPECT_TRUE(!t || (std::isfinite(*t) && *t >= 0.0F)) << fmt::format("{}", ray);
                    }
                }
                const Heightfield::Triangle triangle{vec3f{a, b, c}, vec3f{5.0F, 0.0F, 1.0F}, vec3f{0.0F, 5.0F, 1.0F}};
                EXPECT_TRUE(std::isfinite(Heightfield::rasterize({.size = {3, 3}}, {&triangle, 1}, a, b).height({1.0F, 1.0F})));
            }
        }
        Heightfield broken{{.size = {2, 2}}, {a, a, a, 1.0F}};
        EXPECT_TRUE(std::isfinite(broken.height({0.3F, 0.3F})));
        broken.set({0, 0, 2, 1}, std::array{a, a});
        EXPECT_TRUE(std::isfinite(broken.height({0.3F, 0.3F})));
        EXPECT_TRUE(broken.raycast({{0.3F, 0.3F, 1e6F}, DOWN}).has_value());
    }

    // The ground is flat when it cannot be made.
    const std::vector<f32> four(4, 3.0F);
    for (const Heightfield::CI& ci : {Heightfield::CI{.cell = 0.0F},
                                      {.cell = -1.0F},
                                      {.cell = nan<f32>()},
                                      {.cell = inf<f32>()},
                                      {.origin = {nan<f32>(), 0.0F}},
                                      {.size = {4, 1}},
                                      {.size = {0, 0}},
                                      {.size = {3, 2}},
                                      {.size = {max<u32>(), max<u32>()}}}) {
        const Heightfield ground{ci, four};
        EXPECT_EQ(ground.height({0.5F, 0.5F}), 0.0F);
        EXPECT_EQ(ground.raycast({{0.5F, 0.5F, 2.0F}, DOWN}), 2.0F);
        EXPECT_EQ(Heightfield::rasterize(ci, {}).height({0.5F, 0.5F}), 0.0F);
    }
}

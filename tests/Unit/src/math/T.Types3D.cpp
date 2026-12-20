#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "TestUtils.h"
#include "mle/math/Types3D.h"
#include "mle/utils/RNG.h"

namespace {
void expectNear(vec3f a, vec3f b, f32 eps = 1e-4F) {
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
    EXPECT_NEAR(a.z, b.z, eps);
}

vec3f randomVec(RNG& rng, f32 range) {
    return {rng.rngf(-range, range), rng.rngf(-range, range), rng.rngf(-range, range)};
}

const AABB UNIT_BOX{vec3f{-1.0F}, vec3f{1.0F}};
}  // namespace

TEST(AABB, EmptyBecomesTheFirstPoint) {
    auto box = AABB::empty();
    EXPECT_FALSE(box.contains({0.0F, 0.0F, 0.0F}));
    EXPECT_FALSE(box.intersects(UNIT_BOX));
    EXPECT_FALSE((Ray3f{{0.0F, 0.0F, 0.0F}, {1.0F, 2.0F, 3.0F}}.intersect(box).has_value()));
    box = box.transformed(mat4f{1.0F});
    box.expand(vec3f{1.0F, 2.0F, 3.0F});
    EXPECT_EQ(box.min(), (vec3f{1.0F, 2.0F, 3.0F}));
    EXPECT_EQ(box.max(), (vec3f{1.0F, 2.0F, 3.0F}));
    box.expand(UNIT_BOX);
    EXPECT_EQ(box.min(), vec3f{-1.0F});
    EXPECT_EQ(box.max(), (vec3f{1.0F, 2.0F, 3.0F}));
    EXPECT_EQ(AABB::fromPoints(std::array{vec3f{1.0F}, vec3f{2.0F}}).min(), vec3f{1.0F}) << "without the origin";
}

TEST(AABB, OrdersItsCorners) {
    const auto corners = AABB{{1.0F, 2.0F, 3.0F}, {4.0F, 5.0F, 6.0F}}.corners();
    EXPECT_EQ(corners[1], (vec3f{4.0F, 2.0F, 3.0F}));
    EXPECT_EQ(corners[2], (vec3f{1.0F, 5.0F, 3.0F}));
    EXPECT_EQ(corners[4], (vec3f{1.0F, 2.0F, 6.0F}));
}

TEST(AABB, TransformedHoldsEveryCorner) {
    RNG rng{1};
    for (int i = 0; i < 100; ++i) {
        const auto box = AABB::fromPoints(std::array{randomVec(rng, 5.0F), randomVec(rng, 5.0F)});
        mat4f m = glm::translate(mat4f{1.0F}, randomVec(rng, 10.0F));
        m = glm::rotate(m, rng.rngf(-3.0F, 3.0F), glm::normalize(randomVec(rng, 1.0F)));
        m = glm::scale(m, randomVec(rng, 2.0F));

        auto expected = AABB::empty();
        for (const auto& corner : box.corners()) {
            expected.expand(vec3f{m * vec4f{corner, 1.0F}});
        }
        const auto got = box.transformed(m);
        expectNear(got.min(), expected.min());
        expectNear(got.max(), expected.max());
    }
}

TEST(AABB, MeetsBoxesAndSpheres) {
    EXPECT_TRUE(UNIT_BOX.intersects(AABB{vec3f{1.0F}, vec3f{2.0F}}));
    EXPECT_FALSE(UNIT_BOX.intersects(AABB{{1.1F, -1.0F, -1.0F}, vec3f{2.0F}}));
    EXPECT_TRUE(UNIT_BOX.intersects(Sphere{{2.0F, 0.0F, 0.0F}, 1.0F}));
    EXPECT_TRUE(UNIT_BOX.intersects(Sphere{{0.0F, 0.0F, 0.0F}, 0.1F}));
    EXPECT_FALSE(UNIT_BOX.intersects(Sphere{{2.0F, 2.0F, 0.0F}, 1.4F}));  // Past the edge

    const Sphere sphere{{0.0F, 0.0F, 0.0F}, 1.0F};
    EXPECT_TRUE(sphere.intersects(Sphere{{3.0F, 0.0F, 0.0F}, 2.0F}));
    EXPECT_FALSE(sphere.intersects(Sphere{{3.0F, 0.0F, 0.0F}, 1.9F}));
}

TEST(Ray, HitsABoxInFrontOfIt) {
    const Ray3f ray{{-5.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}};
    const auto hit = ray.intersect(UNIT_BOX);
    ASSERT_TRUE(hit.has_value());
    EXPECT_FLOAT_EQ(hit->near, 4.0F);
    EXPECT_FLOAT_EQ(hit->far, 6.0F);
}

TEST(Ray, StartsAtZeroInside) {
    const Ray3f ray{{0.5F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}};
    EXPECT_FLOAT_EQ(ray.intersect(UNIT_BOX)->near, 0.0F);
    EXPECT_FLOAT_EQ(ray.intersect(UNIT_BOX)->far, 0.5F);
    EXPECT_FLOAT_EQ(ray.intersect(Sphere{{0.0F, 0.0F, 0.0F}, 1.0F})->near, 0.0F);
    EXPECT_FLOAT_EQ(ray.intersect(Sphere{{0.0F, 0.0F, 0.0F}, 1.0F})->far, 0.5F);
}

TEST(Ray, HitsASmallSphereFarAway) {
    const vec3f eye{3000.0F, 2000.0F, 1000.0F};
    const Sphere sphere{{0.0F, 0.0F, 0.0F}, 1.0F};
    const vec3f side = glm::normalize(glm::cross(eye, {0.0F, 0.0F, 1.0F}));
    EXPECT_TRUE(Ray3f::fromTo(eye, side * 0.9F).intersect(sphere).has_value());
    EXPECT_FALSE(Ray3f::fromTo(eye, side * 1.1F).intersect(sphere).has_value());
}

TEST(Ray, MissesWhatIsBehindIt) {
    const Ray3f ray{{5.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}};
    EXPECT_FALSE(ray.intersect(UNIT_BOX).has_value());
    EXPECT_FALSE(ray.intersect(Sphere{{0.0F, 0.0F, 0.0F}, 1.0F}).has_value());
    EXPECT_FALSE(ray.intersect(Plane{{1.0F, 0.0F, 0.0F}, 1.0F}).has_value());
}

TEST(Ray, WithoutADirectionOnlyHitsWhereItIs) {
    const vec3f far_away{50.0F, 0.0F, 0.0F};
    const Sphere sphere{{0.0F, 0.0F, 0.0F}, 1.0F};
    EXPECT_FALSE(Ray3f::fromTo(far_away, far_away).intersect(UNIT_BOX).has_value());
    EXPECT_FALSE(Ray3f::fromTo(far_away, far_away).intersect(sphere).has_value());
    EXPECT_TRUE(Ray3f::fromTo(sphere.center(), sphere.center()).intersect(UNIT_BOX).has_value());
    EXPECT_TRUE(Ray3f::fromTo(sphere.center(), sphere.center()).intersect(sphere).has_value());
}

TEST(Ray, MayRunAlongTheSideOfABox) {
    EXPECT_TRUE((Ray3f{{-5.0F, 1.0F, 0.0F}, {1.0F, 0.0F, 0.0F}}.intersect(UNIT_BOX).has_value()));
    EXPECT_TRUE((Ray3f{{-5.0F, 1.0F, 0.0F}, {1.0F, -0.0F, 0.0F}}.intersect(UNIT_BOX).has_value())) << "-0 is parallel too";
    EXPECT_FALSE((Ray3f{{-5.0F, 1.01F, 0.0F}, {1.0F, 0.0F, 0.0F}}.intersect(UNIT_BOX).has_value()));
}

TEST(Ray, BoxAndSphereAgreeWithSmallSteps) {
    RNG rng{2};
    const Sphere sphere{{0.0F, 0.0F, 0.0F}, 1.0F};
    for (int i = 0; i < 300; ++i) {
        const auto ray = Ray3f::fromTo(randomVec(rng, 4.0F), randomVec(rng, 1.5F));
        bool box_hit = false;
        bool sphere_hit = false;
        for (f32 t = 0.0F; t < 12.0F; t += 0.002F) {
            box_hit |= UNIT_BOX.contains(ray.at(t));
            sphere_hit |= sphere.contains(ray.at(t));
        }
        // A step can jump over a corner, but it never finds something that is not there.
        if (box_hit) {
            EXPECT_TRUE(ray.intersect(UNIT_BOX).has_value());
        } else if (const auto hit = ray.intersect(UNIT_BOX)) {
            EXPECT_LT(hit->far - hit->near, 0.005F);
        }
        if (sphere_hit) {
            EXPECT_TRUE(ray.intersect(sphere).has_value());
        } else if (const auto hit = ray.intersect(sphere)) {
            EXPECT_LT(hit->far - hit->near, 0.005F);
        }
    }
}

TEST(Ray, HitsAPlaneFromBothSides) {
    const Plane ground{{0.0F, 1.0F, 0.0F}, 2.0F};
    EXPECT_FLOAT_EQ((*Ray3f{{0.0F, 5.0F, 0.0F}, {0.0F, -1.0F, 0.0F}}.intersect(ground)), 3.0F);
    EXPECT_FLOAT_EQ((*Ray3f{{0.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}}.intersect(ground)), 2.0F);
    EXPECT_FALSE((Ray3f{{0.0F, 5.0F, 0.0F}, {1.0F, 0.0F, 0.0F}}.intersect(ground).has_value()));
}

TEST(Ray, FindsTheClosestPointOnALine) {
    const Ray3f axis{{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}};
    const Ray3f mouse{{3.0F, 5.0F, 1.0F}, {0.0F, -1.0F, 0.0F}};
    expectNear(mouse.closestPointOnLine(axis).value(), {3.0F, 0.0F, 0.0F});
    // The line has no start, unlike the ray.
    expectNear((Ray3f{{-3.0F, 5.0F, 1.0F}, {0.0F, -1.0F, 0.0F}}.closestPointOnLine(axis).value()), {-3.0F, 0.0F, 0.0F});
    EXPECT_FALSE((Ray3f{{0.0F, 1.0F, 0.0F}, {-1.0F, 0.0F, 0.0F}}.closestPointOnLine(axis).has_value()));
    // Looks away from the line, which is closest behind it.
    EXPECT_FALSE((Ray3f{{0.0F, 5.0F, 0.0F}, {0.1F, 1.0F, 0.0F}}.closestPointOnLine(axis).has_value()));
}

TEST(Plane, DoesNotNeedAUnitNormal) {
    const Plane a{{0.0F, 2.0F, 0.0F}, 6.0F};
    EXPECT_FLOAT_EQ(a.signedDistance({7.0F, 5.0F, 7.0F}), 2.0F);
    EXPECT_FLOAT_EQ(a.signedDistance({0.0F, 0.0F, 0.0F}), -3.0F);
    const Plane b{{0.0F, 2.0F, 0.0F}, vec3f{1.0F, 3.0F, 1.0F}};
    EXPECT_FLOAT_EQ(b.distance(), 3.0F);
}

TEST(Plane, ThreeOfThemMeetInAPoint) {
    const vec3f point{1.0F, 2.0F, 3.0F};
    const Plane a{{1.0F, 0.2F, 0.0F}, point};
    const Plane b{{0.0F, 1.0F, 0.3F}, point};
    const Plane c{{0.1F, 0.0F, 1.0F}, point};
    expectNear(Plane::intersection(a, b, c).value(), point);
    EXPECT_FALSE(Plane::intersection(a, b, a).has_value());
}

namespace {
struct Projection {
    const char* name;
    mat4f proj;
    f32 far;  // 0: endless
};

/// Depth goes from 1 at the near plane to 0 at infinity.
mat4f reversedInfinite(f32 fov, f32 aspect, f32 near) {
    const f32 f = 1.0F / std::tan(fov * 0.5F);
    mat4f m{0.0F};
    m[0][0] = f / aspect;
    m[1][1] = f;
    m[2][3] = -1.0F;
    m[3][2] = near;
    return m;
}

mat4f reversed(f32 fov, f32 aspect, f32 near, f32 far) {
    return glm::perspectiveRH_ZO(fov, aspect, far, near);
}

std::vector<Projection> projections() {
    return {
        {.name = "normal", .proj = glm::perspectiveRH_ZO(1.0F, 1.5F, 0.5F, 50.0F), .far = 50.0F},
        {.name = "reversed", .proj = reversed(1.0F, 1.5F, 0.5F, 50.0F), .far = 50.0F},
        {.name = "reversed endless", .proj = reversedInfinite(1.0F, 1.5F, 0.5F), .far = 0.0F},
    };
}

bool inClipSpace(const mat4f& view_proj, vec3f p) {
    const vec4f c = view_proj * vec4f{p, 1.0F};
    return c.w > 0.0F && std::abs(c.x) <= c.w && std::abs(c.y) <= c.w && c.z >= 0.0F && c.z <= c.w;
}
}  // namespace

TEST(Frustum, ContainsWhatTheMatrixShows) {
    RNG rng{3};
    const mat4f view = glm::lookAtRH(vec3f{3.0F, 10.0F, 8.0F}, vec3f{0.0F, 0.0F, 0.0F}, vec3f{0.0F, 1.0F, 0.0F});
    for (const auto& p : projections()) {
        const mat4f view_proj = p.proj * view;
        const Frustum frustum{view_proj};
        int inside = 0;
        for (int i = 0; i < 5000; ++i) {
            const auto point = randomVec(rng, 40.0F);
            const bool expected = inClipSpace(view_proj, point);
            EXPECT_EQ(frustum.contains(point), expected) << p.name;
            inside += expected ? 1 : 0;
        }
        EXPECT_GT(inside, 100) << p.name;
    }
}

TEST(Frustum, KnowsItsNearAndFarPlane) {
    for (const auto& p : projections()) {
        const Frustum frustum{p.proj};  // Looks along -z
        EXPECT_FALSE(frustum.contains({0.0F, 0.0F, 1.0F})) << p.name;
        EXPECT_FALSE(frustum.contains({0.0F, 0.0F, -0.49F})) << p.name;
        EXPECT_TRUE(frustum.contains({0.0F, 0.0F, -0.51F})) << p.name;
        EXPECT_TRUE(frustum.contains({0.0F, 0.0F, -49.0F})) << p.name;
        EXPECT_EQ(frustum.contains({0.0F, 0.0F, -51.0F}), p.far == 0.0F) << p.name;
        EXPECT_FALSE(frustum.intersects(Sphere{{0.0F, 0.0F, 2.0F}, 1.0F})) << p.name;
        EXPECT_TRUE(frustum.intersects(Sphere{{0.0F, 0.0F, 0.0F}, 1.0F})) << p.name;
        EXPECT_TRUE(frustum.intersects(AABB{vec3f{-max<f32>()}, vec3f{max<f32>()}})) << p.name;
    }
}

TEST(Frustum, NeverHidesSomethingVisible) {
    RNG rng{4};
    const mat4f view = glm::lookAtRH(vec3f{3.0F, 10.0F, 8.0F}, vec3f{0.0F, 0.0F, 0.0F}, vec3f{0.0F, 1.0F, 0.0F});
    for (const auto& p : projections()) {
        const mat4f view_proj = p.proj * view;
        const Frustum frustum{view_proj};
        int hidden = 0;
        for (int i = 0; i < 2000; ++i) {
            const auto center = randomVec(rng, 40.0F);
            const auto half = glm::abs(randomVec(rng, 3.0F));
            const AABB box{center - half, center + half};
            const f32 radius = std::min({half.x, half.y, half.z});
            const vec3f in_both = center + (glm::normalize(randomVec(rng, 1.0F)) * radius * 0.99F);
            if (inClipSpace(view_proj, in_both)) {
                EXPECT_TRUE(frustum.intersects(box)) << p.name;
                EXPECT_TRUE(frustum.intersects(Sphere{center, radius})) << p.name;
            }
            hidden += frustum.intersects(box) ? 0 : 1;
        }
        EXPECT_GT(hidden, 500) << p.name;  // It does hide things
    }
}

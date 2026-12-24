#include <array>
#include <vector>

#include "TestUtils.h"
#include "mle/math/Types2D.h"

namespace {
void expectNear(vec2f a, vec2f b, f32 eps = 1e-5F) {
    EXPECT_NEAR(a.x, b.x, eps);
    EXPECT_NEAR(a.y, b.y, eps);
}

void expectRect(const Rectf& r, vec2f pos, vec2f size) {
    expectNear(r.pos(), pos);
    expectNear(r.size(), size);
}
}  // namespace

TEST(Rect, StartsAtZeroWithoutASize) {
    constexpr Rectf R;
    EXPECT_EQ(R.pos(), (vec2f{0.0F, 0.0F}));
    EXPECT_EQ(R.size(), (vec2f{0.0F, 0.0F}));
}

TEST(Rect, NegativeSizeMovesThePositionInstead) {
    Rectf r{10.0F, 20.0F, -5.0F, -8.0F};
    expectRect(r, {5.0F, 12.0F}, {5.0F, 8.0F});
    r.setWidth(-2.0F);
    r.setHeight(-3.0F);
    expectRect(r, {3.0F, 9.0F}, {2.0F, 3.0F});
}

TEST(Rect, MovingAnEdgeKeepsTheOthers) {
    Rectf r{1.0F, 2.0F, 10.0F, 20.0F};
    r.setLeft(4.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{2.0F, 22.0F, 4.0F, 11.0F}));
    r.setRight(6.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{2.0F, 22.0F, 4.0F, 6.0F}));
    r.setTop(-1.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{-1.0F, 22.0F, 4.0F, 6.0F}));
    r.setBottom(0.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{-1.0F, 0.0F, 4.0F, 6.0F}));
    r.move({1.0F, 2.0F});
    EXPECT_EQ(r.asTBLR(), (std::array{1.0F, 2.0F, 5.0F, 7.0F}));
}

TEST(Rect, EdgesMayPassEachOther) {
    Rectf r{0.0F, 0.0F, 10.0F, 10.0F};
    r.setLeft(12.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{0.0F, 10.0F, 10.0F, 12.0F}));
    r.setBottom(-3.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{-3.0F, 0.0F, 10.0F, 12.0F}));
}

TEST(Rect, LocalCoordinatesGoFromZeroToOne) {
    const Rectf r{10.0F, 20.0F, 8.0F, 12.0F};
    expectNear(r.center(), {14.0F, 26.0F});
    expectNear(r.localCoords({10.0F, 20.0F}), {0.0F, 0.0F});
    expectNear(r.localCoords({18.0F, 32.0F}), {1.0F, 1.0F});
    expectNear(r.localCoords({22.0F, 14.0F}), {1.5F, -0.5F});
    expectNear(r.clampPoint({9.0F, 50.0F}), {0.0F, 1.0F});
    expectRect(r.relativeTo({14.0F, 23.0F, 16.0F, 6.0F}), {0.5F, 0.25F}, {2.0F, 0.5F});
}

TEST(Rect, Expands) {
    const std::array points{vec2f{3.0F, 5.0F}, vec2f{-2.0F, 7.0F}, vec2f{4.0F, 1.0F}, vec2f{0.0F, 9.0F}};
    auto r = Rectf::fromPoints(points);
    expectRect(r, {-2.0F, 1.0F}, {6.0F, 8.0F});
    r.expand(vec2f{0.0F, 2.0F});  // Is inside already
    expectRect(r, {-2.0F, 1.0F}, {6.0F, 8.0F});
    r.expand(Rectf{0.0F, 0.0F, 10.0F, 1.0F});
    expectRect(r, {-2.0F, 0.0F}, {12.0F, 9.0F});
    r.expand(std::span<const vec2f>{});
    expectRect(r, {-2.0F, 0.0F}, {12.0F, 9.0F});
}

TEST(Rect, ExpandTBLRMovesEveryEdgeOutwards) {
    Rectf r{10.0F, 10.0F, 10.0F, 10.0F};
    r.expandTBLR(1.0F, 2.0F, 3.0F, 4.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{9.0F, 22.0F, 7.0F, 24.0F}));
    r.expandTBLR(-1.0F, -2.0F, -3.0F, -4.0F);
    EXPECT_EQ(r.asTBLR(), (std::array{10.0F, 20.0F, 10.0F, 20.0F}));
}

TEST(Rect, ScaledKeepsTheCenter) {
    const Recti r{10, 10, 5, 3};
    expectRect(r.scaled(3.0F), {5.0F, 7.0F}, {15.0F, 9.0F});
    expectRect(r.scaled(0.0F), {12.5F, 11.5F}, {0.0F, 0.0F});
}

TEST(Rect, ClampedToKeepsThePartInside) {
    const Rectf bounds{0.0F, 0.0F, 10.0F, 10.0F};
    expectRect(Rectf{-5.0F, 2.0F, 8.0F, 20.0F}.clampedTo(bounds), {0.0F, 2.0F}, {3.0F, 8.0F});
    expectRect(Rectf{2.0F, 3.0F, 4.0F, 5.0F}.clampedTo(bounds), {2.0F, 3.0F}, {4.0F, 5.0F});
    expectRect(Rectf{20.0F, -8.0F, 4.0F, 5.0F}.clampedTo(bounds), {10.0F, 0.0F}, {0.0F, 0.0F});
}

TEST(Rect, EdgesBelongToIt) {
    const Recti r{0, 0, 10, 10};
    EXPECT_TRUE(r.contains({0, 0}));
    EXPECT_TRUE(r.contains({10, 10}));
    EXPECT_FALSE(r.contains({11, 5}));
    EXPECT_FALSE(r.contains({5, -1}));
    EXPECT_TRUE(r.intersects({10, 10, 5, 5}));
    EXPECT_TRUE(r.intersects({2, 2, 1, 1}));
    EXPECT_FALSE(r.intersects({11, 0, 5, 5}));
    EXPECT_FALSE(r.intersects({0, -6, 5, 5}));
}

TEST(Rect, Converts) {
    const Rectf r{1.9F, -2.1F, 3.8F, 4.2F};
    EXPECT_EQ(r.asI32(), (Recti{1, -2, 3, 4}));
    EXPECT_TRUE(r.almostEqual({1.9F, -2.1F, 3.8F, 4.2F + 1e-6F}, 1e-5F));
    EXPECT_FALSE(r.almostEqual({1.9F, -2.1F, 3.8F, 4.3F}, 1e-5F));
    EXPECT_FALSE((Rectf{1000.0F, 0.0F, 1.0F, 1.0F}.almostEqual({1050.0F, 0.0F, 1.0F, 1.0F}, 0.1F)));
    EXPECT_FALSE(r.almostEqual({1.8F, -2.1F, 3.8F, 4.2F}, 1e-5F));
    EXPECT_TRUE((Rectf{0.0F, 0.0F, 1.0F, 1.0F}.almostEqual({1e-7F, 0.0F, 1.0F, 1.0F}, 1e-5F))) << "0 is a number like any other";
}

TEST(Circle, KnowsWhatIsInside) {
    const Circle c{{1.0F, 1.0F}, 2.0F};
    EXPECT_TRUE(c.contains({1.0F, 1.0F}));
    EXPECT_TRUE(c.contains({3.0F, 1.0F}));
    EXPECT_FALSE(c.contains({3.0F, 3.0F}));
    EXPECT_FLOAT_EQ(c.signedDistance({4.0F, 1.0F}), 1.0F);
    EXPECT_FLOAT_EQ(c.signedDistance({1.0F, 0.0F}), -1.0F);
}

TEST(Circle, ClosestPointIsOnTheLine) {
    const Circle c{{1.0F, 1.0F}, 2.0F};
    expectNear(c.closestPoint({5.0F, 1.0F}), {3.0F, 1.0F});
    expectNear(c.closestPoint({1.0F, 0.5F}), {1.0F, -1.0F});
    EXPECT_NEAR(c.signedDistance(c.closestPoint(c.center())), 0.0F, 1e-6F);
}

TEST(Circle, MeetsOthers) {
    const Circle c{{0.0F, 0.0F}, 2.0F};
    EXPECT_TRUE(c.intersects(Circle{{5.0F, 0.0F}, 3.0F}));
    EXPECT_FALSE(c.intersects(Circle{{5.0F, 0.0F}, 2.9F}));
    EXPECT_TRUE(c.intersects(Circle{{0.5F, 0.0F}, 0.1F}));

    EXPECT_TRUE(c.intersects(Rectf{2.0F, -1.0F, 5.0F, 2.0F}));
    EXPECT_TRUE(c.intersects(Rectf{-9.0F, -9.0F, 20.0F, 20.0F}));
    // The corner is outside, although the bounding boxes meet.
    EXPECT_FALSE(c.intersects(Rectf{1.5F, 1.5F, 5.0F, 5.0F}));
}

TEST(Polygon, SimplifyRemovesWhatNobodySees) {
    Polygon2f p{{{0.0F, 0.0F}, {1.0F, 0.001F}, {2.0F, 0.0F}, {2.0F, 1.0F}, {0.0F, 1.0F}}};
    p.simplify(0.01F);
    EXPECT_EQ(p.vertices(), (std::vector<vec2f>{{0.0F, 0.0F}, {2.0F, 0.0F}, {2.0F, 1.0F}, {0.0F, 1.0F}}));
}

TEST(Polygon, Prints) {
    EXPECT_EQ(fmt::format("{}", Polygon2f{{{0.0F, 0.0F}, {1.0F, 2.0F}}}), "[vertices:[0, 0] [1, 2]]");
}

TEST(Polygon, SimplifyKeepsBothEnds) {
    Polygon2f p{{{0.0F, 0.0F}, {5.0F, 2.0F}, {10.0F, 0.0F}}};
    p.simplify(1.0F);
    EXPECT_EQ(p.vertexCount(), 3U);
    p.simplify(100.0F);
    EXPECT_EQ(p.vertices(), (std::vector<vec2f>{{0.0F, 0.0F}, {10.0F, 0.0F}}));
}

TEST(Polygon, SimplifyKeepsASpikePastTheEnds) {
    Polygon2f p{{{0.0F, 0.0F}, {10.0F, 0.0F}, {5.0F, 0.0F}}};
    p.simplify(0.1F);
    EXPECT_EQ(p.vertexCount(), 3U);
}

TEST(Polygon, SimplifyWithNothingToDo) {
    Polygon2f line{{{0.0F, 0.0F}, {1.0F, 0.0F}, {2.0F, 0.0F}}};
    line.simplify(0.0F);
    line.simplify(-1.0F);
    EXPECT_EQ(line.vertexCount(), 3U);

    Polygon2f empty;
    empty.simplify(1.0F);
    EXPECT_EQ(empty.vertexCount(), 0U);
    EXPECT_EQ(empty.boundingBox().size(), (vec2f{0.0F, 0.0F}));
}

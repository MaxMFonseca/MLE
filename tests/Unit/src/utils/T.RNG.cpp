#include <algorithm>
#include <array>
#include <map>
#include <numeric>
#include <vector>

#include "TestUtils.h"
#include "mle/utils/RNG.h"

TEST(RNG, IsTheRealPCG32) {
    // The first numbers of the demo from pcg-random.org, which starts with 42 and 54.
    RNG rng{0};
    rng.setState({(54U << 1U | 1U) + 42U, 54U << 1U | 1U});
    rng.next();
    for (const u32 expected : {0xa15c02b7U, 0x7b47f409U, 0xba1d3330U, 0x83d2f293U, 0xbfa4784bU, 0xcbed606eU}) {
        EXPECT_EQ(rng.next(), expected);
    }
}

TEST(RNG, SameSeedSameNumbers) {
    RNG a{7};
    RNG b{7};
    RNG c{8};
    bool all_same = true;
    for (int i = 0; i < 100; ++i) {
        const auto v = a.next();
        EXPECT_EQ(v, b.next());
        all_same &= v == c.next();
    }
    EXPECT_FALSE(all_same);
    EXPECT_NE(RNG{}.state(), RNG{}.state());
}

// Computed with another program. A saved world or a replay depends on every single one of them.
TEST(RNG, RangesStayTheSame) {
    RNG rng{1};
    for (const u64 expected : {652'113U, 618'325U, 599'487U}) {
        EXPECT_EQ(rng.rngu(0, 999'999), expected);
    }
    // A quarter of all numbers is too large for this range, so they are thrown away. Here it is one of the seven.
    for (const u64 expected : {2'382'371'894'042'159'410ULL, 3'272'359'540'232'450'214ULL, 6'646'664'619'624'864'620ULL, 3'706'791'228'369'827'482ULL,
                               2'782'597'593'514'390'895ULL, 2'768'178'358'845'125'802ULL}) {
        EXPECT_EQ(rng.rngu(0, 3ULL << 62U), expected);
    }
    std::array items{0, 1, 2, 3, 4, 5};
    rng.shuffle(std::span<int>{items});
    EXPECT_EQ(items, (std::array{1, 2, 0, 5, 4, 3}));
    EXPECT_EQ(rng.rngf(), 0x1.9dd194p-2F);
}

TEST(RNG, GoesOnWhereASaveStopped) {
    RNG a{7};
    a.next();
    const auto saved = a.state();
    const auto expected = a.rngu(0, 1'000'000);
    RNG b{0};
    b.setState(saved);
    EXPECT_EQ(b.rngu(0, 1'000'000), expected);
}

TEST(RNG, WholeNumbersReachBothEnds) {
    RNG rng{1};
    std::map<i64, int> seen;
    for (int i = 0; i < 30'000; ++i) {
        ++seen[rng.rngi(-1, 1)];
    }
    ASSERT_EQ(seen.size(), 3U);
    for (const auto& [value, count] : seen) {
        EXPECT_NEAR(count, 10'000, 500) << value;
    }
    EXPECT_EQ(rng.rngi(5, 5), 5);
}

TEST(RNG, WorksWithTheLargestRanges) {
    RNG rng{1};
    bool negative = false;
    bool positive = false;
    bool large = false;
    for (int i = 0; i < 100; ++i) {
        const auto v = rng.rngi(min<i64>(), max<i64>());
        negative |= v < 0;
        positive |= v > 0;
        large |= rng.rngu(0, max<u64>()) > max<u64>() / 2;
    }
    EXPECT_TRUE(negative && positive && large);
    EXPECT_GE(rng.rngu(max<u64>() - 1, max<u64>()), max<u64>() - 1);
}

TEST(RNG, FractionsNeverReachTheUpperEnd) {
    RNG rng{1};
    f64 sum = 0.0;
    for (int i = 0; i < 100'000; ++i) {
        const auto v = rng.rngf();
        ASSERT_GE(v, 0.0F);
        ASSERT_LT(v, 1.0F);
        sum += v;
    }
    EXPECT_NEAR(sum / 100'000, 0.5, 0.01);

    const f32 above_one = std::nextafter(1.0F, 2.0F);
    for (int i = 0; i < 100; ++i) {
        EXPECT_EQ(rng.rngf(1.0F, above_one), 1.0F);
    }
    EXPECT_EQ(rng.rngf(2.0F, 2.0F), 2.0F);
}

TEST(RNG, MaybeKnowsNeverAndAlways) {
    RNG rng{1};
    int hits = 0;
    for (int i = 0; i < 10'000; ++i) {
        EXPECT_FALSE(rng.maybe(0.0F));
        EXPECT_TRUE(rng.maybe(1.0F));
        hits += rng.maybe(0.25F) ? 1 : 0;
    }
    EXPECT_NEAR(hits, 2'500, 200);
}

TEST(RNG, ShuffleKeepsEverything) {
    RNG rng{1};
    std::vector<int> v(50);
    std::iota(v.begin(), v.end(), 0);
    const auto sorted = v;
    rng.shuffle(std::span{v});
    EXPECT_NE(v, sorted);
    std::ranges::sort(v);
    EXPECT_EQ(v, sorted);

    std::map<int, int> picked;
    for (int i = 0; i < 5'000; ++i) {
        ++picked[rng.pick(std::span<const int>{v})];
    }
    EXPECT_EQ(picked.size(), v.size());
}

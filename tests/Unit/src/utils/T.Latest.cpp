#include <algorithm>
#include <array>
#include <thread>

#include "TestUtils.h"
#include "mle/utils/containers/Latest.h"

namespace {
/// Larger than anything the processor writes in one step. When a reader sees different numbers in it, two threads were in one buffer.
struct Packet {
    std::array<u64, 64> words{};

    void fill(u64 v) { words.fill(v); }
    [[nodiscard]] bool torn() const {
        return std::ranges::any_of(words, [&](u64 w) { return w != words[0]; });
    }
};
}  // namespace

TEST(Latest, StartsWithADefaultValue) {
    Latest<int> latest;
    EXPECT_FALSE(latest.hasNew());
    EXPECT_EQ(latest.read(), 0);
}

TEST(Latest, ReadsTheNewestValue) {
    Latest<int> latest;
    latest.write() = 1;
    EXPECT_EQ(latest.read(), 0) << "not published yet";
    EXPECT_TRUE(latest.publish());
    EXPECT_TRUE(latest.hasNew());
    EXPECT_EQ(latest.read(), 1);
    EXPECT_FALSE(latest.hasNew());
    EXPECT_EQ(latest.read(), 1) << "nothing new, so it stays";

    latest.write() = 2;
    EXPECT_TRUE(latest.publish());
    latest.write() = 3;
    EXPECT_FALSE(latest.publish()) << "nobody has read the 2";
    EXPECT_EQ(latest.read(), 3);
}

TEST(Latest, ReaderKeepsItsValueWhileTheWriterGoesOn) {
    Latest<int> latest;
    latest.write() = 1;
    latest.publish();
    const int& seen = latest.read();
    for (int i = 2; i < 10; ++i) {
        latest.write() = i;
        latest.publish();
        EXPECT_EQ(seen, 1);
    }
    EXPECT_EQ(latest.read(), 9);
}

TEST(Latest, TwoThreadsNeverMeetInOneBuffer) {
    // Many rounds find a torn packet. With that many TSan forgets what it needs to find a missing memory order, so it gets a few.
    for (const u64 count : {100U, 200'000U}) {
        Latest<Packet> latest;
        const std::jthread writer([&] {
            for (u64 i = 1; i <= count; ++i) {
                latest.write().fill(i);
                latest.publish();
            }
        });

        u64 last = 0;
        u64 torn = 0;
        u64 backwards = 0;
        while (last < count) {
            const auto& packet = latest.read();
            torn += packet.torn() ? 1 : 0;
            backwards += packet.words[0] < last ? 1 : 0;
            last = packet.words[0];
        }
        EXPECT_EQ(torn, 0U);
        EXPECT_EQ(backwards, 0U);
    }
}

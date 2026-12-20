#include <memory>
#include <thread>

#include "TestUtils.h"
#include "mle/utils/containers/SPSCQueue.h"

TEST(SPSCQueue, KeepsTheOrder) {
    SPSCQueue<int> queue{4};
    EXPECT_TRUE(queue.empty());
    EXPECT_EQ(queue.pop(), std::nullopt);
    EXPECT_TRUE(queue.push(1));
    EXPECT_FALSE(queue.empty());
    EXPECT_TRUE(queue.push(2));
    EXPECT_EQ(queue.pop(), 1);
    EXPECT_TRUE(queue.push(3));
    EXPECT_EQ(queue.pop(), 2);
    EXPECT_EQ(queue.pop(), 3);
    EXPECT_EQ(queue.pop(), std::nullopt);
}

TEST(SPSCQueue, RefusesWhatDoesNotFit) {
    SPSCQueue<std::unique_ptr<int>> queue{3};
    ASSERT_EQ(queue.capacity(), 4U) << "the next power of two";
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(queue.push(std::make_unique<int>(i)));
    }
    EXPECT_FALSE(queue.fits(1));

    auto fifth = std::make_unique<int>(4);
    EXPECT_FALSE(queue.push(std::move(fifth)));
    ASSERT_NE(fifth, nullptr) << "it still belongs to the caller";  // NOLINT(bugprone-use-after-move) that is the point

    EXPECT_EQ(*queue.pop().value(), 0);
    EXPECT_TRUE(queue.fits(1));
    EXPECT_FALSE(queue.fits(2));
    EXPECT_TRUE(queue.push(std::move(fifth)));
}

TEST(SPSCQueue, LetsGoOfWhatWasRead) {
    SPSCQueue<std::shared_ptr<int>> queue{4};
    const auto value = std::make_shared<int>(1);
    ASSERT_TRUE(queue.push(value));
    (void)queue.pop();
    EXPECT_EQ(value.use_count(), 1);
}

TEST(SPSCQueue, TwoThreadsLoseNothing) {
    constexpr u64 COUNT = 1'000'000;
    SPSCQueue<u64> queue{64};

    std::jthread writer([&] {
        for (u64 i = 0; i < COUNT; ++i) {
            while (!queue.push(i)) {
                std::this_thread::yield();
            }
        }
    });

    u64 wrong = 0;
    for (u64 expected = 0; expected < COUNT;) {
        if (const auto value = queue.pop()) {
            wrong += *value == expected ? 0 : 1;
            ++expected;
        } else {
            std::this_thread::yield();
        }
    }
    EXPECT_EQ(wrong, 0U);
    EXPECT_EQ(queue.pop(), std::nullopt);
}

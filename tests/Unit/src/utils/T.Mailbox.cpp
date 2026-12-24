#include <thread>
#include <vector>

#include "TestUtils.h"
#include "mle/utils/containers/Mailbox.h"

TEST(Mailbox, TakesEverythingAtOnce) {
    Mailbox<int> mailbox;
    EXPECT_TRUE(mailbox.empty());
    mailbox.send(1);
    mailbox.send(2);
    EXPECT_FALSE(mailbox.empty());
    EXPECT_EQ(mailbox.take(), (std::vector<int>{1, 2}));
    EXPECT_TRUE(mailbox.take().empty());

    std::vector<int> into{7, 7, 7};
    mailbox.send(3);
    mailbox.take(into);
    EXPECT_EQ(into, (std::vector<int>{3}));
    mailbox.take(into);
    EXPECT_TRUE(into.empty());
}

TEST(Mailbox, ManyThreadsLoseNothing) {
    constexpr int SENDERS = 4;
    constexpr int COUNT = 20'000;
    Mailbox<std::pair<int, int>> mailbox;

    std::vector<std::jthread> senders;
    senders.reserve(SENDERS);
    for (int s = 0; s < SENDERS; ++s) {
        senders.emplace_back([&mailbox, s] {
            for (int i = 0; i < COUNT; ++i) {
                mailbox.send({s, i});
            }
        });
    }

    // Each sender's values must come in the order it sent them.
    std::vector<int> next(SENDERS, 0);
    int received = 0;
    int wrong = 0;
    std::vector<std::pair<int, int>> items;
    for (int round = 0; received < SENDERS * COUNT; ++round) {
        if (round % 2 == 0) {
            mailbox.take(items);
        } else {
            items = mailbox.take();
        }
        for (const auto& [sender, i] : items) {
            wrong += next.at(as<usize>(sender)) == i ? 0 : 1;
            next.at(as<usize>(sender)) = i + 1;
        }
        received += as<int>(items.size());
        EXPECT_TRUE(mailbox.empty() || received < SENDERS * COUNT);
        std::this_thread::yield();
    }
    EXPECT_EQ(wrong, 0);
}

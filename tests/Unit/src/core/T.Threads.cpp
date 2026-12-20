#include <array>
#include <thread>

#include "TestUtils.h"
#include "mle/core/Threads.h"

TEST(Threads, TheFirstOneIsMain) {
    EXPECT_EQ(threads::currentRole(), ThreadRole::MAIN);
    EXPECT_STREQ(threads::currentName(), "main");
}

TEST(Threads, OthersSayWhatTheyAre) {
    auto before = ThreadRole::MAIN;
    auto after = ThreadRole::MAIN;
    std::string name;
    std::array<char, 16> for_debuggers{"a worker with a"};
    std::jthread([&] {
        before = threads::currentRole();
        threads::setCurrent(ThreadRole::WORKER, "a worker with a long name");
        after = threads::currentRole();
        name = threads::currentName();
#ifndef _WIN32
        pthread_getname_np(pthread_self(), for_debuggers.data(), for_debuggers.size());
#endif
    }).join();
    EXPECT_EQ(before, ThreadRole::OTHER);
    EXPECT_EQ(after, ThreadRole::WORKER);
    EXPECT_EQ(name, "a worker with a long name");
    EXPECT_STREQ(for_debuggers.data(), "a worker with a") << "15 letters are all that Linux allows";
    EXPECT_EQ(threads::currentRole(), ThreadRole::MAIN) << "only the calling thread changes";
}

TEST(Threads, CutLongNames) {
    std::string name;
    std::jthread([&] {
        threads::setCurrent(ThreadRole::OTHER, std::string(100, 'x'));
        name = threads::currentName();
    }).join();
    EXPECT_EQ(name, std::string(31, 'x'));
}

#ifdef MLE_IS_DEBUG_BUILD
TEST(ThreadsDeathTest, FindsCallsFromTheWrongThread) {
    MLE_ASSERT_THREAD(MAIN);
    EXPECT_DEATH(MLE_ASSERT_THREAD(RENDER), "called by thread 'main'");
}
#endif

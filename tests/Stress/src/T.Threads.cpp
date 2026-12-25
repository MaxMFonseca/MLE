#include <atomic>
#include <thread>

#include "World.h"

/// Several threads read, search and list, while files change on the disk and the main thread takes the changes. The thread sanitizer sees
/// what is wrong.
TEST(Threads, ReadWhileFilesChange) {
    constexpr int FILES = 100;
    World w;
    for (int i = 0; i < FILES; ++i) {
        w.write(fmt::format("game/a/f{}.txt", i), std::string(1000, 'a'));
    }
    w.mod("bob", "a/bob_x.txt", "bob");
    w.start();
    const Log log;

    std::atomic<bool> stop = false;
    std::atomic<u32> reads = 0;
    std::atomic<u32> failed = 0;
    std::atomic<u32> mixed = 0;  // Files with old and new content
    std::vector<std::thread> threads;
    threads.reserve(3);
    for (int t = 0; t < 3; ++t) {
        threads.emplace_back([&, t] {
            for (int i = t; !stop; i = (i + 1) % FILES) {
                const auto text = Files::i().readText(fmt::format("a/f{}.txt", i)).value_or("");
                failed += text.empty() ? 1 : 0;
                mixed += text.find_first_not_of(text[0]) != std::string::npos ? 1 : 0;
                ++reads;
                if (i % 50 == 0) {
                    EXPECT_GE(Files::i().list("a", ".txt").size(), as<usize>(FILES));
                    EXPECT_NE(Files::i().whyMissing("a/f1.tx"), "");
                    EXPECT_TRUE(Files::i().problems().empty());
                }
            }
        });
    }
    usize changed = 0;
    for (int round = 0; round < 20; ++round) {
        for (int i = 0; i < 20; ++i) {
            const auto name = fmt::format("game/a/f{}.txt", (round * 20 + i) % FILES);
            w.write("new.tmp", std::string(as<usize>(1001 + round), 'b'));
            std::error_code ec;
            do {  // On Windows nobody can replace a file while somebody reads it.
                std::filesystem::rename(w.dir / "new.tmp", w.dir / name, ec);
            } while (ec);
        }
        w.write(fmt::format("game/a/new{}.txt", round), "new");
        changed += World::takeChanged().size();
        while (reads < as<u32>(round) * 100) {
            std::this_thread::yield();
        }
    }
    stop = true;
    for (auto& thread : threads) {
        thread.join();
    }
    fmt::print("{} reads while {} files have changed\n", reads.load(), changed);
    EXPECT_EQ(changed, 20U * 21U);
    EXPECT_EQ(mixed, 0U);
#ifndef _WIN32  // There, nobody can open a file while somebody replaces it.
    EXPECT_EQ(failed, 0U);
#endif
}

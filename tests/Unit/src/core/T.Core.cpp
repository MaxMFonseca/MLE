#include <algorithm>
#include <array>

#include "TestUtils.h"
#include "mle/core/CVar.h"
#include "mle/core/Core.h"

TEST(Core, StartsAgainInTheSameProgramWithItsSettings) {
    const TempDir dir;
    const ScopedEnv no_user_dir{"MLE_USER_DIR", ""};
    for (int run = 1; run <= 3; ++run) {
        const Core core{{.user_dir = dir.path()}};
        CVar<int> runs{"test.runs", 0, "", {.saved = true}};
        EXPECT_EQ(runs.get(), run - 1);
        EXPECT_EQ(runs.set(run), Result::OK);
        int doubled = 0;
        Jobs::i().wait(Jobs::i().run({}, [&] { doubled = run * 2; }));
        EXPECT_EQ(doubled, run * 2);
    }
    EXPECT_FALSE(Jobs::running());
    EXPECT_FALSE(Paths::running());
    EXPECT_TRUE(std::filesystem::exists(dir / "settings.cfg"));
    EXPECT_TRUE(std::filesystem::exists(dir / "logs" / "2.log"));
}

TEST(Core, ReadsItsArguments) {
    const TempDir dir;
    const ScopedEnv no_user_dir{"MLE_USER_DIR", ""};
    std::array<std::string, 7> args{"program", "--test.v", "5", "--log.level.file", "error", "--jobs.workers", "3"};
    std::array<char*, 7> argv{};
    std::ranges::transform(args, argv.begin(), [](auto& arg) { return arg.data(); });
    {
        const CVar<int> v{"test.v", 1, ""};
        const Core core{{.argc = as<int>(argv.size()), .argv = argv.data(), .user_dir = dir.path()}};
        EXPECT_EQ(v.get(), 5);
        EXPECT_EQ(Jobs::i().worker_count_, 3U);
        MLE_W("not in the file");
        MLE_E("in the file");
        const auto log = readFileString(dir / "logs" / "latest.log").value();
        EXPECT_EQ(log.find("not in the file"), std::string::npos);
        EXPECT_NE(log.find("in the file"), std::string::npos);
    }
    const Core core{{.user_dir = dir.path()}};
    const CVar<int> v{"test.v", 1, ""};
    EXPECT_EQ(v.get(), 1);  // The arguments were for the first run only
}

TEST(CoreDeathTest, EveryGameHasItsOwnFolder) {
    const TempDir dir;
#ifdef _WIN32
    const ScopedEnv data{"APPDATA", dir.path().string()};
#else
    const ScopedEnv data{"XDG_DATA_HOME", dir.path().string()};
#endif
    const auto crash = [] {
        const ScopedEnv no_user_dir{"MLE_USER_DIR", ""};  // Not before, because Windows starts the test again for this, and it has to find the same folder.
        const Core core{{.org = "Somebody", .name = "Some Game"}};
        MLE_CRASH("gone");
    };
    EXPECT_DEATH(crash(), "Crash report");

    const auto files = getEntriesInDirectory(dir / "Somebody" / "Some Game" / "crash");
    ASSERT_TRUE(files.has_value() && !files->empty());
    const auto report = readFileString(files->back()).value();
    EXPECT_NE(report.find("Program: Some Game"), std::string::npos);
    EXPECT_NE(report.find(fmt::format("Engine: {}", ENGINE_VERSION)), std::string::npos);
}

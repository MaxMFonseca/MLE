#include <chrono>
#include <fstream>
#include <thread>

#include "TestUtils.h"
#include "mle/core/Console.h"
#include "mle/core/Logger.h"
#include "mle/core/Threads.h"

namespace {
class LoggerTest : public ::testing::Test {
  protected:
    TempDir dir_;

    [[nodiscard]] std::string logFile(const std::string& name) const {
        const auto path = dir_ / name;
        return std::filesystem::exists(path) ? readFileString(path).value_or("") : "";
    }

    static usize count(std::string_view text, std::string_view what) {
        usize n = 0;
        for (auto at = text.find(what); at != std::string_view::npos; at = text.find(what, at + what.size())) {
            ++n;
        }
        return n;
    }
};
}  // namespace

TEST_F(LoggerTest, KeepsTheLogsOfTheLastRuns) {
    for (int run = 1; run <= 7; ++run) {
        const ServiceScope<Logger> logger{dir_.path()};
        MLE_I("this is run {}", run);
    }
    EXPECT_EQ(count(logFile("latest.log"), "this is run 7"), 1U);
    EXPECT_EQ(count(logFile("1.log"), "this is run 6"), 1U);
    EXPECT_EQ(count(logFile("4.log"), "this is run 3"), 1U);
    EXPECT_FALSE(std::filesystem::exists(dir_ / "5.log"));
    EXPECT_EQ(spdlog::get("MLE"), nullptr) << "it would keep the last file open";
}

TEST_F(LoggerTest, KeepsTheLogOfAnotherRunningGame) {
    std::ofstream other{dir_ / "latest.log"};
    other << "the other game" << std::flush;
    {
        const ServiceScope<Logger> logger{dir_.path()};
        MLE_I("this game");
    }
    // Windows does not rename an open file, so both end up in the same one.
    EXPECT_EQ(count(logFile("latest.log") + logFile("1.log"), "the other game"), 1U);
    EXPECT_EQ(count(logFile("latest.log"), "this game"), 1U);
}

TEST_F(LoggerTest, HasEveryLineOnTheDiskRightAway) {
    const ServiceScope<Logger> logger{dir_.path()};
    MLE_I("this happened");
    const auto text = logFile("latest.log");
    EXPECT_EQ(count(text, "[main] this happened"), 1U);
    EXPECT_EQ(count(text, "T.Logger.cpp:"), 1U) << "a line says where it comes from";
}

TEST_F(LoggerTest, RemembersTheLastLinesInOrder) {
    const ServiceScope<Logger> logger{dir_.path()};
    for (int i = 0; i < 1000; ++i) {
        MLE_I("line {}", i);
    }
    const auto lines = Logger::i().recentLines(3);
    ASSERT_EQ(lines.size(), 3U);
    EXPECT_NE(lines[0].find("line 997"), std::string::npos);
    EXPECT_NE(lines[2].find("line 999"), std::string::npos);
}

TEST_F(LoggerTest, RemembersWhichThreadLogged) {
    const ServiceScope<Logger> logger{dir_.path()};
    std::jthread{[] {
        threads::setCurrent(ThreadRole::WORKER, "worker 7");
        MLE_I("from a worker");
    }}.join();
    EXPECT_NE(Logger::i().recentLines(1).at(0).find("[worker 7]"), std::string::npos);
}

TEST_F(LoggerTest, LeavesOutTheTextsOfLowerLevels) {
    int calls = 0;
    MLE_D("only in debug builds: {}", ++calls);
    EXPECT_EQ(calls, MAX_LOG_LEVEL <= LogLevel::DEBUG ? 1 : 0);
}

TEST_F(LoggerTest, FileHasAllAndTerminalOnlyWhatMatters) {
    ::testing::internal::CaptureStdout();
    {
        const ServiceScope<Logger> logger{dir_.path()};
        MLE_D("a detail");
        MLE_I("an event");
    }
    MLE_I("too late");
    const auto terminal = ::testing::internal::GetCapturedStdout();
    const auto file = logFile("latest.log");
    EXPECT_EQ(count(file, "a detail"), MAX_LOG_LEVEL <= LogLevel::DEBUG ? 1U : 0U);
    EXPECT_EQ(count(file, "an event"), 1U);
    EXPECT_EQ(count(file, "too late"), 0U);
    EXPECT_EQ(count(terminal, "a detail"), 0U);
    EXPECT_EQ(count(terminal, "an event"), 1U);
}

TEST_F(LoggerTest, LevelsChangeWhileItRuns) {
    ::testing::internal::CaptureStdout();
    {
        const ServiceScope<Logger> logger{dir_.path()};
        ASSERT_EQ(Console::i().run("log.level.file error"), Result::OK);
        Console::i().dispatchChanges();
        MLE_W("a warning");
        ASSERT_EQ(Console::i().run("log.level.stdout critical"), Result::OK);
        Console::i().dispatchChanges();
        MLE_E("an error");
    }
    const auto terminal = ::testing::internal::GetCapturedStdout();
    const auto file = logFile("latest.log");
    EXPECT_EQ(count(terminal, "a warning"), 1U);
    EXPECT_EQ(count(file, "a warning"), 0U);
    EXPECT_EQ(count(terminal, "an error"), 0U);
    EXPECT_EQ(count(file, "an error"), 1U);
}

TEST_F(LoggerTest, WorksWithoutAFile) {
    std::ofstream{dir_ / "file"} << "not a folder";
    const ServiceScope<Logger> logger{dir_ / "file"};
    MLE_I("still here");
    EXPECT_NE(Logger::i().recentLines(1).at(0).find("still here"), std::string::npos);
}

TEST_F(LoggerTest, OnceMeansOnce) {
    const ServiceScope<Logger> logger{dir_.path()};
    for (int i = 0; i < 5; ++i) {
        MLE_W_ONCE("only the first: {}", i);
        MLE_E_EVERY(std::chrono::hours{1}, "once an hour: {}", i);
    }
    const auto text = logFile("latest.log");
    static bool first_run = true;
    const usize expected = std::exchange(first_run, false) ? 1U : 0U;  // Once per program, also with --gtest_repeat.
    EXPECT_EQ(count(text, "only the first"), expected);
    EXPECT_EQ(count(text, "only the first: 0"), expected);
    EXPECT_EQ(count(text, "once an hour"), expected);
}

TEST_F(LoggerTest, LimiterPassesAgainAfterItsPeriod) {
    detail::LogLimiter limiter;
    EXPECT_TRUE(limiter.pass(std::chrono::milliseconds{20}));
    EXPECT_FALSE(limiter.pass(std::chrono::milliseconds{20}));
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
    EXPECT_TRUE(limiter.pass(std::chrono::milliseconds{20}));
}

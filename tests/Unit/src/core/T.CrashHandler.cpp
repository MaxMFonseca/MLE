#include <array>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <thread>
#include <vector>

#include "TestUtils.h"
#include "mle/core/CrashHandler.h"
#include "mle/core/Logger.h"
#include "mle/core/Threads.h"
#include "mle/utils/File.h"

namespace {
/// A test that ends the program runs in a child process. The report it writes stays for the test to read.
class CrashHandlerDeathTest : public ::testing::Test {
  protected:
    TempDir dir_;

    void crashWith(const std::function<void()>& how) const {
        std::filesystem::create_directories(dir_ / "logs");
        std::filesystem::create_directories(dir_ / "crash");
        const ServiceScope<Logger> logger{dir_ / "logs"};
        const ServiceScope<CrashHandler> crash_handler{dir_ / "crash", "Test"};
        CrashHandler::i().setInfo("Level", "Cave");
        CrashHandler::i().setInfo("Level", "Forest");
        MLE_I("the last line");
        how();
    }

    /// The only report there is.
    [[nodiscard]] std::string report() const {
        const auto files = getEntriesInDirectory(dir_ / "crash").value_or(std::vector<Path>{});
        std::string text;
        for (const auto& file : files) {
            if (file.extension() == ".txt") {
                EXPECT_TRUE(text.empty()) << "more than one report";
                text = readFileString(file).value_or("");
            }
        }
        return text;
    }
};
}  // namespace

// The crash handler allocates inside of a signal, on purpose. The thread sanitizer needs 10 seconds to complain about all of them.
extern "C" const char* __tsan_default_options() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "report_signal_unsafe=0";
}

TEST_F(CrashHandlerDeathTest, ReportsWhatHappened) {
    EXPECT_DEATH(crashWith([] { MLE_CRASH("It broke at {}", 42); }), "Crash report");

    const auto text = report();
    EXPECT_LT(text.find("It broke at 42"), text.find("Program:")) << "not only somewhere in the log lines";
    EXPECT_NE(text.find("T.CrashHandler.cpp"), std::string::npos);
    EXPECT_NE(text.find("Thread: main"), std::string::npos);
    EXPECT_NE(text.find("Program: Test ("), std::string::npos);
    EXPECT_NE(text.find("Level: Forest"), std::string::npos);
    EXPECT_EQ(text.find("Level: Cave"), std::string::npos);
    EXPECT_NE(text.find("Call stack:"), std::string::npos);
    EXPECT_NE(text.find("the last line"), std::string::npos);
}

TEST_F(CrashHandlerDeathTest, ReportsFailedChecks) {
    EXPECT_DEATH(crashWith([] {
                     const int hp = -5;
                     MLE_CHECK(hp > 0, "hp is {}", hp);
                 }),
                 "Crash report");
    EXPECT_NE(report().find("hp is -5 (Check failed: hp > 0)"), std::string::npos);
}

TEST_F(CrashHandlerDeathTest, CutsLongMessages) {
    EXPECT_DEATH(crashWith([] { MLE_CRASH("{}", std::string(10'000, 'x')); }), "Crash report");
    EXPECT_LT(report().find("Thread: main"), 5000);
}

TEST_F(CrashHandlerDeathTest, FinishesTheReportWhenOtherThreadsCrashToo) {
    EXPECT_DEATH(crashWith([] {
                     std::array<std::jthread, 4> threads;
                     for (auto& thread : threads) {
                         thread = std::jthread{[] {
                             // The address sanitizer gives a thread that the engine does not know too little stack for a report.
                             threads::setCurrent(ThreadRole::WORKER, "worker");
                             MLE_CRASH("one of many");
                         }};
                     }
                     MLE_CRASH("the first one");
                 }),
                 "Crash report");
    const auto text = report();
    EXPECT_NE(text.find("the last line"), std::string::npos) << "the log is the last part";
    EXPECT_EQ(text.find("the first one") < text.find("Thread:"), text.contains("Thread: main")) << "every thread has its own reason";
}

TEST_F(CrashHandlerDeathTest, ReportsExitWhileTheEngineRuns) {
    EXPECT_DEATH(crashWith([] { std::exit(0); }), "Crash report");
    EXPECT_NE(report().find("exit() was called"), std::string::npos);
}

TEST_F(CrashHandlerDeathTest, ReportsExitWhenTheLogCameLater) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");  // A new process, in which nobody has logged yet.
    const auto exit_later = [this] {
        {
            const ServiceScope<CrashHandler> crash_handler{dir_ / "crash", "Test"};
        }
        crashWith([] { std::exit(0); });
    };
    EXPECT_DEATH(exit_later(), "Crash report");
}

#ifndef _WIN32
TEST_F(CrashHandlerDeathTest, ReportsSignals) {
    EXPECT_EXIT(
        {
            std::signal(SIGSEGV, SIG_DFL);  // A sanitizer has a handler of its own, and that would come next.
            crashWith([] { std::raise(SIGSEGV); });
        },
        ::testing::KilledBySignal(SIGSEGV), "Crash report");
    EXPECT_NE(report().find("Segmentation fault"), std::string::npos);
}

TEST_F(CrashHandlerDeathTest, LeavesNothingBehind) {
    struct sigaction before{};
    struct sigaction after{};
    sigaction(SIGABRT, nullptr, &before);
    {
        const ServiceScope<CrashHandler> crash_handler{dir_ / "crash", "Test"};
    }
    sigaction(SIGABRT, nullptr, &after);
    EXPECT_EQ(after.sa_handler, before.sa_handler);
}
#endif

namespace {
// Stops at a depth that no stack has room for. Without the volatile array it would be a loop.
int recurse(int depth) {
    std::array<volatile char, 512> stack{};
    stack[0] = 1;
    return depth == 0 ? 0 : recurse(depth - 1) + stack[0];
}
}  // namespace

TEST_F(CrashHandlerDeathTest, ReportsAnEndlessRecursion) {
    EXPECT_DEATH(crashWith([] { recurse(max<int>()); }), "Crash report");
    EXPECT_NE(report().find("Call stack:"), std::string::npos);
}

TEST_F(CrashHandlerDeathTest, ReportsAnEndlessRecursionInAnotherThread) {
    EXPECT_DEATH(crashWith([] {
                     const std::jthread worker{[] {
                         threads::setCurrent(ThreadRole::WORKER, "worker 0");
                         recurse(max<int>());
                     }};
                 }),
                 "Crash report");
    const auto text = report();
    EXPECT_NE(text.find("Thread: worker 0"), std::string::npos);
    EXPECT_NE(text.find("the last line"), std::string::npos) << "the log is the last part";
}

#include <chrono>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Console.h"
#include "mle/server/Server.h"

namespace {
using Texts = std::vector<std::string>;
using namespace std::chrono_literals;

struct Log {
    std::vector<Step> steps;
    Texts files;
    int stops = 0;
};

class LoggingGame final : public ServerGame {
  public:
    explicit LoggingGame(Log& log, Result result = Result::OK) :
        log_(log),
        result_(result) {}

    Result start() override { return result_; }
    void step(const Step& step) override {
        log_.steps.push_back(step);
        if (step.number == 100) {
            Server::i().requestStop();
        }
    }
    void reload(const std::vector<std::string>& files) override { log_.files = files; }
    void stop() override { ++log_.stops; }

  private:
    Log& log_;
    const Result result_;
};

class ServerTest : public ::testing::Test {
  protected:
    TempDir dir_;
    ScopedEnv no_user_dir_{"MLE_USER_DIR", ""};
    Core core_{{.name = "Server", .user_dir = dir_ / "user", .layers = {{.name = "game", .path = makeDir(dir_ / "game"), .watched = true}}}};
    Log log_;
    Server::Clock::time_point now_{1h};

    static Path makeDir(const Path& path) {
        std::filesystem::create_directories(path);
        return path;
    }
    void turn(std::chrono::nanoseconds time) {
        now_ += time;
        Server::i().turn(now_);
    }
};
}  // namespace

TEST_F(ServerTest, RunsStepsAndStopsOnce) {
    {
        const ServiceScope<Server> server{std::make_unique<LoggingGame>(log_)};
        ASSERT_EQ(server.result(), Result::OK);
        turn(0ns);
        EXPECT_EQ(log_.steps.size(), 1);  // The first one is due at once.
        for (int i = 0; i < 10; ++i) {
            turn(50ms);
        }
        ASSERT_EQ(log_.steps.size(), 31);
        EXPECT_EQ(log_.steps.back().number, 31);
        EXPECT_FLOAT_EQ(log_.steps.back().dt, 1.0F / 60.0F);
        EXPECT_DOUBLE_EQ(log_.steps.back().time, 31.0 / 60.0);
        turn(10s);  // It does not try to catch up with all of it.
        EXPECT_LE(log_.steps.size(), 31 + 5);
        Server::i().clock().pause();
        turn(1s);
        EXPECT_LE(log_.steps.size(), 31 + 5);
    }
    EXPECT_EQ(log_.stops, 1);
}

TEST_F(ServerTest, AGameThatCannotStartHasNoEnd) {
    const ServiceScope<Server> server{std::make_unique<LoggingGame>(log_, Result::NOT_FOUND)};
    EXPECT_EQ(server.result(), Result::NOT_FOUND);
    EXPECT_FALSE(Server::running());
    EXPECT_EQ(log_.stops, 0);
}

TEST_F(ServerTest, RunEndsByTheGameItself) {
    const ServiceScope<Server> server{std::make_unique<LoggingGame>(log_)};
    const auto start = Server::Clock::now();
    Server::i().run();
    EXPECT_EQ(log_.steps.size(), 100);  // And not one more
    EXPECT_GT(Server::Clock::now() - start, 1500ms);
}

TEST_F(ServerTest, CommandsAndFilesWorkAsInAGame) {
    const ServiceScope<Server> server{std::make_unique<LoggingGame>(log_)};
    std::ofstream{dir_ / "game/rules.lua"} << "return { speed = 1 }";
    std::string value;
    for (int i = 0; i < 100 && value != "1"; ++i) {  // The watcher needs a moment.
        turn(20ms);
        std::this_thread::sleep_for(20ms);
        value = Files::i().has("rules.lua") ? lua::toString(Server::i().lua().run("return require('rules').speed").value_or(sol::object{})) : "";
    }
    EXPECT_EQ(value, "1");
    log_.files.clear();
    std::ofstream{dir_ / "game/rules.lua"} << "return { speed = 2 }";
    for (int i = 0; i < 100 && log_.files.empty(); ++i) {
        turn(20ms);
        std::this_thread::sleep_for(20ms);
    }
    EXPECT_NE(std::ranges::find(log_.files, "rules.lua"), log_.files.end());
    EXPECT_EQ(lua::toString(Server::i().lua().run("return require('rules').speed").value_or(sol::object{})), "2");

    EXPECT_FALSE(Server::i().stop_requested_);
    EXPECT_EQ(Console::i().run("stop"), Result::OK);
    EXPECT_TRUE(Server::i().stop_requested_);
}

TEST_F(ServerTest, ASeedGivesTheSameNumbers) {
    const auto numbers = [](u64 seed) {
        Lua lua;
        lua.init();
        lua.setSeed(seed);
        return lua::toString(lua.run("return math.random(1000000) .. ' ' .. math.random(1000000) .. tostring(Color.random())").value_or(sol::object{}));
    };
    EXPECT_EQ(numbers(5), numbers(5));
    EXPECT_NE(numbers(5), numbers(6));
    EXPECT_NE(numbers(5), numbers(5 + (u64{1} << 40U)));
}

TEST(Terminal, FindsLines) {
    std::string text = "stop\r\n\nsay hello\nhalf";
    EXPECT_EQ(Terminal::takeLines(text), (Texts{"stop", "", "say hello"}));
    EXPECT_EQ(text, "half");
    text += " a line\n";
    EXPECT_EQ(Terminal::takeLines(text), Texts{"half a line"});
    text = std::string(100'000, 'x');
    EXPECT_EQ(Terminal::takeLines(text), Texts{});
    EXPECT_TRUE(text.empty());
}

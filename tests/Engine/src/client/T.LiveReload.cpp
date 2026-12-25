#include <algorithm>
#include <filesystem>
#include <memory>
#include <thread>

#include "EngineTest.h"
#include "World.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/gpu/Pipelines.h"
#include "mle/utils/File.h"

namespace {
/// Hears about changed files.
class ToldLayer final : public Layer {
  public:
    explicit ToldLayer(int& reloads) :
        reloads_(reloads) {}

    void reload(const std::vector<std::string>& files) override { reloads_ += std::ranges::contains(files, "enemies/wolf.lua") ? 1 : 0; }

  private:
    int& reloads_;
};

class LiveReload : public EngineTest {
  protected:
    /// Like somebody with an editor next to the game: the next frame has the file as it is now.
    static void save(const std::string& file, std::string_view code) {
        const auto path = testDir() / "game" / file;
        std::filesystem::create_directories(path.parent_path());
        ASSERT_EQ(writeFileAtomic(path, code), Result::OK);
        // The second look sees that nobody writes it any more. The main loop takes what it has found.
        World::look();
        World::look();
        frames(1);
    }

    void TearDown() override {
        std::filesystem::remove_all(testDir() / "game/enemies");
        std::filesystem::remove_all(testDir() / "game/shaders");
        std::ignore = World::takeChanged();
        Client::i().lua().clearErrors();
        EngineTest::TearDown();
    }
};
}  // namespace

TEST_F(LiveReload, ATypoShowsAnErrorAndTheGameKeepsRunning) {
    int reloads = 0;
    open(std::make_unique<ToldLayer>(reloads));
    save("enemies/wolf.lua", "return { speed = 1 }");
    const auto wolf = Client::i().lua().require("enemies/wolf")->as<sol::table>();
    const auto speed = [&] { return wolf["speed"].get<int>(); };
    EXPECT_EQ(speed(), 1);
    EXPECT_EQ(reloads, 1);

    save("enemies/wolf.lua", "return { speed = }");
    const auto& errors = Client::i().lua().errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].starts_with("enemies/wolf.lua:1: unexpected symbol near '}'")) << errors[0];
    EXPECT_EQ(speed(), 1);
    EXPECT_EQ(reloads, 2);

    save("enemies/wolf.lua", "return { speed = 25 }");
    EXPECT_EQ(speed(), 25);
    EXPECT_EQ(reloads, 3);
}

TEST_F(LiveReload, ANewShaderIsCompiledWhileTheGameRuns) {
    EXPECT_EQ(Console::i().run("gpu.compile_shaders 1"), Result::OK);
    const auto pipeline = Pipelines::i().add(ComputeCI{.name = "Live", .shader = "shaders/live.comp"});
    EXPECT_EQ(pipeline.waitReady(), Result::FAILED_TO_CREATE);
    save("shaders/live.comp", "#version 460\nvoid main() {}\n");
    while (!pipeline.ready()) {  // CTest stops it when that never happens.
        std::this_thread::yield();
        frames(1);
    }
    EXPECT_EQ(Console::i().run(IS_DEBUG_BUILD ? "gpu.compile_shaders 1" : "gpu.compile_shaders 0"), Result::OK);
}

TEST_F(LiveReload, TheConsoleRunsLua) {
    EXPECT_EQ(Console::i().run("lua Answer = 42"), Result::OK);
    EXPECT_EQ(Client::i().lua().getGlobal("Answer").as<int>(), 42);
    EXPECT_EQ(Console::i().run("lua Answer = = 42"), Result::OK);
    ASSERT_EQ(Client::i().lua().errors().size(), 1U);
    EXPECT_TRUE(Client::i().lua().errors()[0].starts_with("console:1:"));
    Client::i().lua().setGlobal("Answer", sol::nil);
}

TEST_F(LiveReload, TheConsoleAnswersEachTime) {
    for (int i = 0; i < 2; ++i) {
        const Log log;
        EXPECT_EQ(Console::i().run("lua wepons"), Result::OK);
        EXPECT_TRUE(log.text().contains("there is no global \"wepons\"")) << i;
    }
    Client::i().lua().clearErrors();
}

/// on_click = C.stop() in a file of a mod, with () too much. Then nobody could start the game any more.
TEST_F(LiveReload, AFileCannotStopTheGame) {
    const auto file = testDir() / "game/quit.lua";
    ASSERT_EQ(writeFileAtomic(file, "return { on_click = C.stop() }\n"), Result::OK);
    std::ignore = World::takeChanged();
    auto& client = Client::i();
    client.stop_requested_ = false;
    EXPECT_EQ(client.lua().run("require(\"quit\")").error_or(Result::OK), Result::LUA_ERROR);
    EXPECT_FALSE(client.stop_requested_);
    ASSERT_FALSE(client.lua().errors().empty());
    EXPECT_TRUE(client.lua().errors()[0].starts_with("quit.lua:1: a file cannot stop the game while it is loading. For a button, use C.stop without ()"));
    client.lua().clearErrors();
    EXPECT_TRUE(client.lua().run("C.stop()").has_value());
    EXPECT_TRUE(client.stop_requested_);
    std::filesystem::remove(file);
}

TEST_F(LiveReload, TheConsoleSaysWhoHasMadeAValue) {
    const auto dir = testDir() / "game/weapons";
    std::filesystem::create_directories(dir);
    ASSERT_EQ(writeFileAtomic(dir / "bow.lua", "local damage = 10\nData.weapon.bow = {\n\tdamage = damage,\n}\nData.weapon[\"my-bow\"] = { damage = 5 }\n"),
              Result::OK);
    ASSERT_EQ(writeFileAtomic(dir / "bow.patch.lua", "local bow = Data.weapon.bow\nbow.damage = bow.damage + 2\n"), Result::OK);
    std::ignore = World::takeChanged();
    // The files run again for the answer, so there may be messages of a debug build in front of it.
    const auto expect_answer = [](std::string_view command, std::string_view answer) {
        const Log log;
        EXPECT_EQ(Console::i().run(command), Result::OK);
        EXPECT_TRUE(log.text().ends_with(answer)) << log.text();
    };
    expect_answer("why weapon.bow.damage weapons/bow", "weapons/bow.lua:3: 10\nweapons/bow.patch.lua:2: 12\n");
    expect_answer("why weapon[\"my-bow\"].damage weapons/bow", "weapons/bow.lua:5: 5\n");  // As messages write it
    expect_answer("why weapon.bow.damge weapons/bow", "there is no \"weapon.bow.damge\" in weapons/bow.lua\n");
    expect_answer("why weapon.bow.damage", "there is no file \"data.lua\"\n");
    std::filesystem::remove_all(dir);
}

#include <algorithm>
#include <filesystem>
#include <memory>

#include "TestUtils.h"
#include "World.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/gpu/Pipelines.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"

namespace {
struct Seen {
    int reloads = 0;  // How often the game was told about the file
    bool error = false;
    bool new_speed = false;
};

/// Writes its own Lua file while it runs, like somebody with an editor next to the game.
class EditedLayer final : public client::Layer {
  public:
    explicit EditedLayer(Seen& seen) :
        seen_(seen) {}

    void init() override {
        std::filesystem::create_directories(file_.parent_path());
        save("return { speed = 1 }");
    }

    void shutdown() override {
        std::filesystem::remove_all(file_.parent_path());
        Client::i().lua().clearErrors();
    }

    void update(const client::UpdateTiming& /*timing*/) override {
        ++updates_;
        // Another test may have left a module whose file is gone, and every reload says so.
        const auto& errors = Client::i().lua().errors();
        const auto error = std::ranges::find_if(errors, [](const std::string& text) { return text.starts_with("enemies/wolf.lua"); });
        if (!enemy_.valid() && Files::i().has("enemies/wolf.lua")) {
            enemy_ = Client::i().lua().require("enemies/wolf")->as<sol::table>();
            EXPECT_EQ(speed(), 1);
            save("return { speed = }");
        } else if (!seen_.error && error != errors.end()) {
            seen_.error = true;
            EXPECT_TRUE(error->starts_with("enemies/wolf.lua:1: unexpected symbol near '}'")) << *error;
            EXPECT_EQ(speed(), 1);
            updates_at_error_ = updates_;
        } else if (seen_.error && !is_fixed_ && updates_ > updates_at_error_ + 5) {
            is_fixed_ = true;
            save("return { speed = 25 }");
        }
        seen_.new_speed = seen_.new_speed || speed() == 25;
        if (seen_.new_speed || watch_.elapsedSec() > 20.0F) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
        }
    }

    void reload(const std::vector<std::string>& files) override { seen_.reloads += std::ranges::contains(files, "enemies/wolf.lua") ? 1 : 0; }

  private:
    [[nodiscard]] int speed() const { return enemy_.valid() ? enemy_["speed"].get<int>() : 0; }
    void save(std::string_view code) const { EXPECT_EQ(writeFileAtomic(file_, code), Result::OK); }

  private:
    Seen& seen_;
    Path file_ = testDir() / "game/enemies/wolf.lua";
    sol::table enemy_;
    Stopwatch watch_;
    int updates_ = 0;
    int updates_at_error_ = 0;
    bool is_fixed_ = false;
};

/// Has a pipeline before anybody has written its shader.
class ShaderLayer final : public client::Layer {
  public:
    explicit ShaderLayer(ComputePipeline<> pipeline) :
        pipeline_(pipeline) {}

    void init() override {
        std::filesystem::create_directories(file_.parent_path());
        EXPECT_EQ(writeFileAtomic(file_, "#version 460\nvoid main() {}\n"), Result::OK);
    }
    void shutdown() override {
        std::filesystem::remove_all(file_.parent_path());
        Client::i().lua().clearErrors();  // The test before this one has removed its files too.
    }

    void update(const client::UpdateTiming& /*timing*/) override {
        if (pipeline_.ready() || watch_.elapsedSec() > 20.0F) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
        }
    }

  private:
    ComputePipeline<> pipeline_;
    Path file_ = testDir() / "game/shaders/live.comp";
    Stopwatch watch_;
};
}  // namespace

TEST(LiveReload, ATypoShowsAnErrorAndTheGameKeepsRunning) {
    Seen seen;
    Client::i().pushGameLayer(std::make_unique<EditedLayer>(seen));
    Client::i().run();
    EXPECT_TRUE(seen.error);
    EXPECT_TRUE(seen.new_speed);
    EXPECT_EQ(seen.reloads, 3) << "The new file, the typo and the correction";
}

TEST(LiveReload, ANewShaderIsCompiledWhileTheGameRuns) {
    EXPECT_EQ(Console::i().run("gpu.compile_shaders 1"), Result::OK);
    const auto pipeline = Pipelines::i().add(ComputeCI{.name = "Live", .shader = "shaders/live.comp"});
    EXPECT_EQ(pipeline.waitReady(), Result::FAILED_TO_CREATE);
    Client::i().pushGameLayer(std::make_unique<ShaderLayer>(pipeline));
    Client::i().run();
    EXPECT_TRUE(pipeline.ready());
    EXPECT_EQ(Console::i().run(IS_DEBUG_BUILD ? "gpu.compile_shaders 1" : "gpu.compile_shaders 0"), Result::OK);
}

TEST(LiveReload, TheConsoleRunsLua) {
    EXPECT_EQ(Console::i().run("lua Answer = 42"), Result::OK);
    EXPECT_EQ(Client::i().lua().getGlobal("Answer").as<int>(), 42);
    EXPECT_EQ(Console::i().run("lua Answer = = 42"), Result::OK);
    ASSERT_EQ(Client::i().lua().errors().size(), 1U);
    EXPECT_TRUE(Client::i().lua().errors()[0].starts_with("console:1:"));
    Client::i().lua().clearErrors();
    Client::i().lua().setGlobal("Answer", sol::nil);
}

TEST(LiveReload, TheConsoleAnswersEachTime) {
    for (int i = 0; i < 2; ++i) {
        const Log log;
        EXPECT_EQ(Console::i().run("lua wepons"), Result::OK);
        EXPECT_TRUE(log.text().contains("there is no global \"wepons\"")) << i;
    }
    Client::i().lua().clearErrors();
}

/// on_click = C.stop() in a file of a mod, with () too much. Then nobody could start the game any more.
TEST(LiveReload, AFileCannotStopTheGame) {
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

TEST(LiveReload, TheConsoleSaysWhoHasMadeAValue) {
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
    Client::i().lua().clearErrors();
}

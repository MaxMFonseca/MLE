#include <SDL3/SDL_events.h>

#include <memory>

#include "TestUtils.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/core/Mods.h"

namespace {
struct Seen {
    int updates = 0;
    int inits = 0;
    int shutdowns = 0;
    bool updated_after_shutdown = false;
    int questions = 0;
};

/// Stops the game itself after a few updates.
class StoppingLayer final : public client::Layer {
  public:
    explicit StoppingLayer(Seen& seen) :
        seen_(seen) {}

    void init() override { ++seen_.inits; }
    void shutdown() override { ++seen_.shutdowns; }

    void update(const client::UpdateTiming& /*timing*/) override {
        seen_.updated_after_shutdown |= seen_.inits == seen_.shutdowns;
        if (++seen_.updates % 5 == 0) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
        }
    }

  private:
    Seen& seen_;
};

/// The player wants to close the window until it says yes.
class ClosedLayer final : public client::Layer {
  public:
    ClosedLayer(Seen& seen, int refusals) :
        seen_(seen),
        refusals_(refusals) {}

    void update(const client::UpdateTiming& /*timing*/) override {
        ++seen_.updates;
        if (seen_.questions <= refusals_) {
            SDL_Event event{.type = SDL_EVENT_QUIT};
            SDL_PushEvent(&event);
        }
    }

    bool mayClose() override { return ++seen_.questions > refusals_; }

  private:
    Seen& seen_;
    int refusals_;
};
}  // namespace

TEST(Client, RunsAGameUntilItStops) {
    Seen seen;
    Client::i().pushGameLayer(std::make_unique<StoppingLayer>(seen));
    Client::i().run();
    EXPECT_GE(seen.updates, 5);
    EXPECT_EQ(seen.inits, 1);
    EXPECT_EQ(seen.shutdowns, 1);
    EXPECT_FALSE(seen.updated_after_shutdown);
}

/// The client writes the time into the table C before every update, and no script can keep it from that.
TEST(Client, NoScriptLocksTheTableOfTheClient) {
    Seen seen;
    Client::i().pushGameLayer(std::make_unique<StoppingLayer>(seen));
    auto& lua = Client::i().lua();
    std::ignore = lua.run("C.time = nil setmetatable(C, { __newindex = function() error('no') end })");
    lua.clearErrors();  // As soon as the UI runs, this is a mistake.
    Client::i().run();
    EXPECT_GE(seen.updates, 5);
    EXPECT_TRUE(lua.run("C.time")->is<f32>());
    EXPECT_TRUE(lua.errors().empty());
}

TEST(Client, RunsASecondGame) {
    Seen seen;
    for (int i = 0; i < 2; ++i) {
        Client::i().pushGameLayer(std::make_unique<StoppingLayer>(seen));
        Client::i().run();
    }
    EXPECT_GE(seen.updates, 10);
    EXPECT_EQ(seen.inits, 2);
    EXPECT_EQ(seen.shutdowns, 2);
}

TEST(Client, ThePlayerClosesTheWindow) {
    Seen seen;
    Client::i().pushGameLayer(std::make_unique<ClosedLayer>(seen, 0));
    Client::i().run();
    EXPECT_EQ(seen.questions, 1);
}

TEST(Client, ALayerMayRefuseToClose) {
    Seen seen;
    Client::i().pushGameLayer(std::make_unique<ClosedLayer>(seen, 3));
    Client::i().run();
    EXPECT_EQ(seen.questions, 4);
    EXPECT_GE(seen.updates, 5);
}

TEST(Client, AStartWithModsHasWorkedAfterTenSeconds) {
    const auto marker = testDir() / "running_mod.txt";
    auto& mods = Mods::i();
    mods.marker_ = marker;
    mods.marker_file_.open(marker);
    auto& watch = Client::i().running_sw_;
    watch.reset();
    Client::i().reloadFiles();
    EXPECT_TRUE(std::filesystem::exists(marker));
    watch.start_ -= 11s;
    Client::i().reloadFiles();
    EXPECT_FALSE(std::filesystem::exists(marker));
}

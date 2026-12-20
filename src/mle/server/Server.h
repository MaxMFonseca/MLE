#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "StopSignals.h"
#include "Terminal.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Core.h"
#include "mle/core/Service.h"
#include "mle/game/GameClock.h"
#include "mle/lua/Lua.h"
#include "mle/lua/LuaCommands.h"

namespace mle {
/// A game without anything to see or hear: only its rules. It gets the players from a NetServer of its own, or from a SessionReader.
class ServerGame {
  public:
    MLE_NO_COPY_MOVE(ServerGame)

    ServerGame() = default;
    virtual ~ServerGame() = default;

    /// Server::i() is there, with Lua. When it cannot start, the program ends.
    virtual Result start() { return Result::OK; }
    virtual void step(const Step& step) = 0;
    /// These files are new, gone or have changed, and these modules of Lua have run again because of that.
    virtual void reload([[maybe_unused]] const std::vector<std::string>& files) {}
    /// The end, once after a start() that has worked. The place to save.
    virtual void stop() {}
};

/// The main loop of a program without a window: 60 steps per second, Lua, settings, and commands from the terminal. Main thread only.
class Server final {
    MLE_SERVICE(Server)

  public:
    using Clock = GameClock::Clock;

    Result init(std::unique_ptr<ServerGame> game);
    void shutdown();

    /// Until requestStop(), the command "stop", Ctrl+C, or until the system wants the program to end.
    void run();
    /// One turn of the main loop at this time. For tests.
    void turn(Clock::time_point now);
    void requestStop() { stop_requested_ = true; }

    [[nodiscard]] Lua& lua() { return lua_; }
    [[nodiscard]] GameClock& clock() { return clock_; }

  private:
    void readFiles(Clock::time_point now);
    void sayWhatIsLost(Clock::time_point now, i64 steps);
    static void sleepUntil(Clock::time_point time);

  private:
    bool stop_requested_ = false;
    Lua lua_;
    GameClock clock_;
    Terminal terminal_;
    std::unique_ptr<ServerGame> game_;  // After Lua, because it may have tables of it.
    u64 steps_ = 0;
    std::optional<Clock::time_point> first_turn_;
    i64 lost_steps_ = 0;
    std::optional<Clock::time_point> last_warning_;

    ConCmd stop_cmd_{"stop", "Ends the server", [this](const ConArgs&) { requestStop(); }};
    std::optional<LuaCommands> lua_cmds_;
    CVar<u32> gc_budget_us_{"lua.gc_budget_us", 300, "Microseconds per update to free memory of Lua", {.max = 10'000}};
};

/// Runs a game without a window until somebody stops it. Give it a name of its own: its settings, logs and mods are in another folder than those of the
/// game of the same person.
///
/// int main(int argc, char** argv) {
///     return mle::runServer({.argc = argc, .argv = argv, .org = "Me", .name = "MyGameServer"}, [] { return std::make_unique<MyServer>(); });
/// }
int runServer(const Core::CI& ci, const std::function<std::unique_ptr<ServerGame>()>& make);
}  // namespace mle

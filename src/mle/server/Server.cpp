#include "Server.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <thread>
#include <utility>

#include "mle/core/Console.h"
#include "mle/core/Files.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Mods.h"
#include "mle/core/Profiler.h"
#ifdef _WIN32
#include "mle/utils/Windows.h"
#endif

namespace mle {
Result Server::init(std::unique_ptr<ServerGame> game) {
    lua_.init();
    lua_cmds_.emplace(lua_);
    game_ = std::move(game);
    if (const Result result = game_->start(); isError(result)) {
        Jobs::i().stop();  // It may have begun some.
        game_.reset();
        return result;
    }
    clock_.restart();
    return Result::OK;
}

void Server::shutdown() {
    game_->stop();
    Jobs::i().stop();  // They may use everything until here.
    game_.reset();
}

void Server::run() {
    while (!stop_requested_ && !StopSignals::caught()) {
        const auto start = Clock::now();
        turn(start);
        constexpr auto LONGEST = std::chrono::milliseconds{50};  // While the game stands still, somebody may type something.
        sleepUntil(std::min(clock_.nextStep().value_or(start + LONGEST), start + LONGEST));
    }
    MLE_I("The server stops after {} steps", steps_);
}

void Server::turn(Clock::time_point now) {
    MLE_ASSERT_THREAD(MAIN);
    Profiler::i().collect();
    MLE_PERF_SCOPE("Update");
    sayWhatIsLost(now, clock_.advance(now));
    Jobs::i().runLane(JobLane::MAIN);
    Console::i().dispatchChanges();
    Console::i().runCommandLine();
    for (const std::string& line : terminal_.lines()) {
        if (!stop_requested_) {
            std::ignore = Console::i().run(line);  // It says itself what is wrong.
        }
    }
    readFiles(now);
    while (!stop_requested_ && clock_.next()) {
        MLE_PERF_SCOPE("Server.Step");
        game_->step(GameClock::makeStep(++steps_));
    }
    lua_.collectGarbage(std::chrono::microseconds{gc_budget_us_.get()});
}

void Server::readFiles(Clock::time_point now) {
    constexpr auto START = std::chrono::seconds{10};  // Whatever a mod breaks at the start, it does so before.
    first_turn_ = first_turn_.value_or(now);
    if (now - *first_turn_ > START) {
        Mods::i().startHasWorked();
    }
    auto files = Files::i().takeChanged();
    if (files.empty()) {
        return;
    }
    Mods::i().check(files);
    std::ranges::copy(lua_.reload(files), std::back_inserter(files));
    game_->reload(files);
}

void Server::sayWhatIsLost(Clock::time_point now, i64 steps) {
    constexpr auto OFTEN = std::chrono::seconds{10};
    lost_steps_ += steps;
    if (lost_steps_ > 0 && (!last_warning_ || now - *last_warning_ > OFTEN)) {
        MLE_W("The server is too slow: {} steps were lost", std::exchange(lost_steps_, 0));
        last_warning_ = now;
    }
}

void Server::sleepUntil(Clock::time_point time) {
#ifdef _WIN32
    // The usual one can be 15 ms late.
    const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(time - Clock::now()).count();
    LARGE_INTEGER due{.QuadPart = -left / 100};
    if (left > 0) {
        const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (timer == nullptr || SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) == 0) {
            std::this_thread::sleep_until(time);
        } else {
            WaitForSingleObject(timer, INFINITE);
        }
        if (timer != nullptr) {
            CloseHandle(timer);
        }
    }
#else
    std::this_thread::sleep_until(time);
#endif
}

int runServer(const Core::CI& ci, const std::function<std::unique_ptr<ServerGame>()>& make) {
    const StopSignals signals;  // Until everything is saved
    Core::CI server_ci = ci;
    server_ci.safe_start = false;  // A server without its mods would refuse everybody.
    const Core core{server_ci};
    const ServiceScope<Server> server{make()};
    if (isError(server.result())) {
        MLE_E("The server could not start: {}", server.result());
        return EXIT_FAILURE;
    }
    MLE_I("The server runs. \"stop\" or Ctrl+C ends it");
    Server::i().run();
    return EXIT_SUCCESS;
}
}  // namespace mle

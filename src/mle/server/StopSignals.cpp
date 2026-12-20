#include "StopSignals.h"

#include <chrono>

#ifdef _WIN32
#include "mle/utils/Windows.h"
#else
#include <array>
#include <csignal>
#endif

namespace mle {
bool StopSignals::isImpatient() {
    const i64 now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!caught_.exchange(true)) {
        first_ = now;
    }
    // A terminal that gets closed and the program timeout send the same thing twice.
    return now - first_ > 1000;
}

#ifdef _WIN32
int __stdcall StopSignals::onEvent(unsigned long type) {
    const bool is_impatient = isImpatient();
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        return is_impatient ? FALSE : TRUE;
    }
    // The window was closed, or the computer shuts down. Windows ends the program when this returns, or after some seconds.
    while (!has_ended_) {
        Sleep(10);
    }
    return TRUE;
}

StopSignals::StopSignals() {
    caught_ = false;
    has_ended_ = false;
    SetConsoleCtrlHandler(&onEvent, TRUE);
}

StopSignals::~StopSignals() {
    has_ended_ = true;
    SetConsoleCtrlHandler(&onEvent, FALSE);
}
#else
namespace {
constexpr std::array SIGNALS{SIGINT, SIGTERM, SIGHUP};
}  // namespace

void StopSignals::onSignal(int signal) {
    // Only what a handler of a signal may do
    if (isImpatient() && signal == SIGINT) {
        std::signal(SIGINT, SIG_DFL);
        std::raise(SIGINT);
    }
}

StopSignals::StopSignals() {
    caught_ = false;
    struct sigaction action{};
    action.sa_handler = &onSignal;
    action.sa_flags = SA_RESTART;
    for (const int signal : SIGNALS) {
        // nohup lets a program ignore this one, and that has to stay.
        struct sigaction before{};
        if (sigaction(signal, nullptr, &before) == 0 && before.sa_handler != SIG_IGN) {
            sigaction(signal, &action, nullptr);
        }
    }
    std::signal(SIGPIPE, SIG_IGN);  // Whoever has read our log has ended. That is no reason to end without saving.
}

StopSignals::~StopSignals() {
    for (const int signal : SIGNALS) {
        struct sigaction now{};
        if (sigaction(signal, nullptr, &now) == 0 && now.sa_handler != SIG_IGN) {
            std::signal(signal, SIG_DFL);
        }
    }
    std::signal(SIGPIPE, SIG_DFL);
}
#endif
}  // namespace mle

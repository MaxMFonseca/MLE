#include "Threads.h"

#include <array>
#include <memory>
#include <string>
#include <thread>

#include "mle/utils/Utils.h"

#ifdef _WIN32
#include "mle/utils/Windows.h"
#else
#include <pthread.h>

#include <csignal>
#endif

namespace mle::threads {
namespace {
std::thread::id mainId() {
    static const auto ID = std::this_thread::get_id();
    return ID;
}
// Statics are created on the main thread, so this is the first call.
[[maybe_unused]] const auto MAIN_ID = mainId();

// Not a std::string: that is gone when exit() writes a crash report.
using Name = std::array<char, 32>;

Name toName(std::string_view text) {
    Name ret{};
    text.copy(ret.data(), ret.size() - 1);
    return ret;
}

struct Current {
    ThreadRole role = std::this_thread::get_id() == mainId() ? ThreadRole::MAIN : ThreadRole::OTHER;
    Name name = toName(role == ThreadRole::MAIN ? "main" : "other");
};
thread_local Current current_;

void nameForDebugger(std::string_view name) {
#ifdef _WIN32
    SetThreadDescription(GetCurrentThread(), std::wstring{name.begin(), name.end()}.c_str());
#else
    constexpr usize MAX_LENGTH = 15;
    pthread_setname_np(pthread_self(), std::string{name.substr(0, MAX_LENGTH)}.c_str());
#endif
}

constexpr u32 CRASH_STACK_SIZE = 256 * 1024;

#ifndef _WIN32
/// The stack that signal handlers of this thread run on.
struct CrashStack {
    MLE_NO_COPY_MOVE(CrashStack)

    CrashStack() {
        const stack_t stack{.ss_sp = memory.get(), .ss_flags = 0, .ss_size = CRASH_STACK_SIZE};
        sigaltstack(&stack, &old);
    }
    ~CrashStack() { sigaltstack(&old, nullptr); }  // The address sanitizer has one of its own and wants it back.

    std::unique_ptr<char[]> memory = std::make_unique_for_overwrite<char[]>(CRASH_STACK_SIZE);
    stack_t old{};
};
#endif
}  // namespace

void reserveCrashStack() {
#ifdef _WIN32
    ULONG size = CRASH_STACK_SIZE;
    SetThreadStackGuarantee(&size);
#else
    thread_local const CrashStack STACK;
#endif
}

void setCurrent(ThreadRole role, std::string_view name) {
    reserveCrashStack();
    current_ = {.role = role, .name = toName(name)};
    // The name of the main thread is the name of the program in the task manager.
    if (role != ThreadRole::MAIN) {
        nameForDebugger(name);
    }
}

ThreadRole currentRole() {
    return current_.role;
}

const char* currentName() {
    return current_.name.data();
}
}  // namespace mle::threads

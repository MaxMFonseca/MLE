#pragma once

#include <string_view>

#include "Assert.h"
#include "mle/utils/Types.h"

namespace mle {
/// What a thread is there for.
enum class ThreadRole : u8 {
    OTHER,   ///< Not named yet, or not ours.
    MAIN,    ///< Window, input, layers, Lua and the UI. The thread that main() runs on, always.
    RENDER,  ///< Records and submits the work of the graphics card.
    AUDIO,   ///< Plays sounds.
    WORKER,  ///< Runs jobs.
};

namespace threads {
/// Names the calling thread in logs, crash reports and the profiler, with up to 31 letters, and in debuggers. Those of Linux show 15.
void setCurrent(ThreadRole role, std::string_view name);
/// A stack overflow leaves no stack for the crash report, so a thread keeps some in reserve. setCurrent() does this too.
void reserveCrashStack();

[[nodiscard]] ThreadRole currentRole();
[[nodiscard]] const char* currentName();
}  // namespace threads
}  // namespace mle

/// Catches calls from the wrong thread in debug builds: MLE_ASSERT_THREAD(MAIN)
#define MLE_ASSERT_THREAD(role) MLE_ASSERT(mle::threads::currentRole() == mle::ThreadRole::role, "called by thread '{}'", mle::threads::currentName())

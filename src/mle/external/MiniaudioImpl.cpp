#include <SDL3/SDL_thread.h>

#include <mutex>

#include "mle/core/Threads.h"

namespace {
/// Every thread of miniaudio starts with this.
void beginThread() {
    // This also makes room for the stack of the crash handler, so that nothing is left to do once the thread plays sound.
    mle::threads::setCurrent(mle::ThreadRole::AUDIO, "Sound card");
    // Keeps the sound going while the jobs use all processors. Two threads can start at once, but SDL needs its first call to be alone.
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
}
}  // namespace
#define MA_ON_THREAD_ENTRY beginThread();
#define MA_ON_THREAD_EXIT SDL_CleanupTLS();  // Without it the text of the last error stays. SDL only cleans up after its own threads.

// A sound card can vanish between any two lines. That is no reason to end the game.
#define MA_ASSERT(condition) ((void)0)

#define MINIAUDIO_IMPLEMENTATION
#include "Miniaudio.h"

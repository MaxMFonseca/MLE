#pragma once

#include <string>

#include "CrashHandler.h"
#include "Logger.h"
#include "Paths.h"
#include "PerfTracker.h"
#include "ThreadPool.h"
#include "mle/utils/Stopwatch.h"

namespace mle {
/// Everything that needs no window: folders, log, settings, crash reports and threads.
/// Tools and tests use it alone. The members start from top to bottom and stop in reverse.
///
/// mle::Core core{{.argc = argc, .argv = argv, .name = "MyTool"}};
class Core final {
  public:
    MLE_NO_COPY_MOVE(Core)

    struct CreateInfo {
        int argc = 0;
        char** argv = nullptr;
        std::string org{"MLE"};   ///< Folder of the developer in the user's data folder.
        std::string name{"MLE"};  ///< Folder of the game in it.
        Path user_dir{};          ///< Replaces both.
    };
    using CI = CreateInfo;

    explicit Core(const CI& ci);
    ~Core();

  private:
    /// The console exists before and after Core. This loads settings and arguments, and saves at the end.
    struct SettingsScope {
        MLE_NO_COPY_MOVE(SettingsScope)
        explicit SettingsScope(const CI& ci);
        ~SettingsScope();
    };

    Stopwatch running_time_;
    ServiceScope<Paths> paths_;
    ServiceScope<Logger> logger_;
    ServiceScope<CrashHandler> crash_handler_;
    SettingsScope settings_;
    ServiceScope<PerfTracker> perf_tracker_;
    ServiceScope<ThreadPool> thread_pool_;
};
}  // namespace mle

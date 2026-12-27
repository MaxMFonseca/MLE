#pragma once

#include <string>

#include "CrashHandler.h"
#include "Files.h"
#include "Jobs.h"
#include "Logger.h"
#include "Mods.h"
#include "Paths.h"
#include "Profiler.h"
#include "mle/utils/Stopwatch.h"

namespace mle {
/// Everything that needs no window: folders, log, crash reports, settings, profiler, jobs, files and mods.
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
        std::string version{};    ///< Of the game, like "1.2". Mods and crash reports use it.

        std::vector<Files::Layer> layers{};  ///< More layers than those in the layers.txt next to the program, above them. For tests.
        bool safe_start = true;              ///< When the last start with mods has not worked, this one has none. For players, who cannot look for the reason.
        std::vector<Path> mod_folders{};     ///< More folders with mods than the one of the player, for example of the Steam Workshop.
        /// Files that every mod may have in its root, each its own, because the game reads all of them: "control.lua". None of them replaces another.
        std::vector<std::string> mod_files{};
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
    ServiceScope<Profiler> profiler_;
    ServiceScope<Jobs> jobs_;
    ServiceScope<Mods> mods_;
    ServiceScope<Files> files_;
};
}  // namespace mle

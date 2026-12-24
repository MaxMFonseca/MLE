#include "Core.h"

#include "Console.h"

namespace mle {
Core::SettingsScope::SettingsScope(const CI& ci) {
    auto& console = Console::i();
    console.loadSettings(Paths::i().user() / "settings.cfg");
    console.parseArgs(ci.argc, ci.argv);
    console.dispatchChanges();
}

Core::SettingsScope::~SettingsScope() {
    (void)Console::i().saveSettings();  // Logs its own errors. Nothing else can be done here.
    Console::i().reset();
}

Core::Core(const CI& ci) :
    paths_(Paths::CI{.org = ci.org, .name = ci.name, .user_dir = ci.user_dir}),
    logger_(Paths::i().logs()),
    crash_handler_(Paths::i().crashes(), ci.name),
    settings_(ci),
    profiler_(Paths::i().user() / "traces") {
    MLE_I("Core started after {:.3f}s", running_time_.elapsedSecFloat());
}

Core::~Core() {
    MLE_I("Core stops after {:.1f}s", running_time_.elapsedSecFloat());
}
}  // namespace mle

#include "Core.h"

#include <algorithm>
#include <iterator>

#include "Console.h"
#include "Words.h"

namespace mle {
namespace {
Mods::CI modsOf(const Core::CI& ci) {
    Mods::CI ret{.folders = {Paths::i().mods()},
                 .game_version = ci.version,
                 .marker = ci.safe_start ? Paths::i().user() / Words::RUNNING_MOD_FILE : Path{},
                 .mod_files = ci.mod_files};
    std::ranges::copy(ci.mod_folders, std::back_inserter(ret.folders));
    return ret;
}

std::vector<Files::Layer> layersOf(const Core::CI& ci) {
    auto ret = Files::readLayers(Paths::i().exe() / Words::LAYERS_FILE);
    std::ranges::copy(ci.layers, std::back_inserter(ret));
    std::ranges::copy(Mods::i().layers(), std::back_inserter(ret));
    return ret;
}
}  // namespace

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
    profiler_(Paths::i().user() / "traces"),
    mods_(modsOf(ci)),
    files_(layersOf(ci)) {
    CrashHandler::i().setInfo("Version", ci.version);
    CrashHandler::i().setInfo("Mods", Mods::i().used());
    Mods::i().check(Files::i().list({}));
    MLE_I("Core started after {:.3f}s", running_time_.elapsedSecFloat());
}

Core::~Core() {
    MLE_I("Core stops after {:.1f}s", running_time_.elapsedSecFloat());
}
}  // namespace mle

#include "Paths.h"

#include <cstdlib>
#include <system_error>

#include "Logger.h"

#ifdef _WIN32
#include "mle/utils/Windows.h"
#endif

namespace mle {
namespace {
Path findExeDir() {
#ifdef _WIN32
    std::wstring name(32'768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), as<DWORD>(name.size())));
    return Path{name}.parent_path();
#else
    std::error_code ec;
    const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::current_path(ec) : exe.parent_path();
#endif
}

Path envPath(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? Path{value} : Path{};
}

Path userDataDir() {
#ifdef _WIN32
    return envPath("APPDATA");
#else
    if (auto dir = envPath("XDG_DATA_HOME"); dir.is_absolute()) {
        return dir;
    }
    const auto home = envPath("HOME");
    return home.empty() ? Path{} : home / ".local" / "share";
#endif
}

bool makeDir(const Path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    return std::filesystem::is_directory(path, ec);
}
}  // namespace

void Paths::init(const CI& ci) {
    exe_ = findExeDir();

    user_ = envPath("MLE_USER_DIR");
    if (user_.empty()) {
        user_ = ci.user_dir;
    }
    if (user_.empty()) {
        const auto data = userDataDir();
        user_ = data.empty() ? exe_ / "user" : data / ci.org / ci.name;
    }
    if (!makeDir(user_)) {
        MLE_E("Cannot create {}. Settings and saves go next to the executable.", user_);
        user_ = exe_ / "user";
        makeDir(user_);
    }

    saves_ = user_ / "saves";
    mods_ = user_ / "mods";
    logs_ = user_ / "logs";
    crashes_ = user_ / "crash";
    makeDir(saves_);
    makeDir(mods_);
    makeDir(logs_);
    makeDir(crashes_);
}
}  // namespace mle

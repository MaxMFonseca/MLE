#pragma once

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CVar.h"
#include "ConCmd.h"
#include "mle/utils/File.h"
#include "mle/utils/Utils.h"

namespace mle {
/// Knows every CVar and ConCmd by name. Not a service: they register before Core starts and may live longer.
class Console final {
    MLE_SINGLETON(Console)

  public:
    /// Reads "--name value", "--name=value" and "--name", which means 1 for a setting. Wins over the settings file.
    void parseArgs(int argc, char** argv);

    /// Runs a line as typed in the terminal: a command, "name value" to change a CVar, "name" to print it.
    Result run(std::string_view line);

    /// Calls the change callbacks. Main thread, once per update.
    void dispatchChanges();
    /// There is one place that hears of every change, with the name of the CVar, right after its own callback. An empty function ends that.
    void onAnyChange(std::function<void(const std::string& name)> cb) { on_any_change_ = std::move(cb); }

    /// Runs the commands from the command line that exist by now. Main thread, once per update, when everything has started.
    void runCommandLine();

    /// Loads settings and remembers the path for saveSettings(). A missing file is fine.
    void loadSettings(const Path& path);
    /// Writes changed CVars that have .saved. Names nobody knows stay in the file. Values from the command line don't get in.
    Result saveSettings();

    /// Forgets values that wait for a CVar and the settings file.
    void reset();

    /// The CVar with this name, or nullptr. For the main thread, because they come and go there.
    [[nodiscard]] CVarBase* find(std::string_view name) const;
    /// Names of all CVars and commands that match, like the terminal search does.
    [[nodiscard]] std::vector<std::string> search(std::string_view query) const;

  private:
    friend class CVarBase;
    friend class ConCmd;

    void add(CVarBase* var);
    void remove(CVarBase* var);
    void add(ConCmd* cmd);
    void remove(ConCmd* cmd);

    /// Applies what the settings file and the command line said about a CVar.
    void applyStored(CVarBase& var);
    /// Puts the value of a CVar into settings_, if it belongs there. Needs the lock.
    void storeSetting(const CVarBase& var);

    void list(std::string_view query) const;

  private:
    mutable std::mutex mutex_;  // Never held while a callback or command runs.
    std::map<std::string, CVarBase*, std::less<>> vars_;
    std::map<std::string, ConCmd*, std::less<>> cmds_;
    std::function<void(const std::string& name)> on_any_change_;

    using Values = std::map<std::string, std::string, std::less<>>;
    Values settings_;                                                      // Names that no CVar has are kept too.
    Values settings_in_file_;                                              // As they were loaded or saved last.
    std::map<std::string, std::optional<std::string>, std::less<>> args_;  // From the command line. Without a value, a setting is 1.
    Values args_result_;                                                   // The CVar's value right after that.
    std::vector<std::string> queued_;                                      // Commands from the command line, ready to run.
    Path settings_path_;
};
}  // namespace mle

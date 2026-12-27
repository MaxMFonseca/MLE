#pragma once

#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "CVar.h"
#include "Files.h"
#include "Service.h"

namespace mle {
/// A mod, as its file mod.txt describes it.
struct Mod {
    std::string id{};       ///< "bob_frost"
    std::string name{};     ///< "Frost Weapons", or the id
    std::string version{};  ///< "1.2"
    std::string author{};
    std::string about{};
    std::string game{};                          ///< The version of the game it was made for
    std::map<std::string, std::string> needs{};  ///< Mods that have to be there, with their lowest version
    std::vector<std::string> after{};            ///< Mods it lies above when they are there

    Path path{};            ///< Its folder or zip file. Empty when it is in the list of the player, but not there today.
    bool on = true;         ///< The player wants it.
    bool is_new = false;    ///< The player has not seen it in the list yet.
    std::string problem{};  ///< Why the game goes without it although it is on
};

/// Finds the mods of the player and puts them in order. That happens once, before the first file is read. What the player changes in the
/// list counts from the next start on.
///
/// Main thread only, except for setRunning().
class Mods final {
    MLE_SERVICE(Mods)

  public:
    struct CreateInfo {
        std::vector<Path> folders{};  ///< With mods in them. The first one that has a mod wins, so put the player's own folder in front.
        std::string game_version{};
        Path marker{};                         ///< This file is there from a start with mods until startHasWorked().
        std::vector<std::string> mod_files{};  ///< See Core::CreateInfo::mod_files.
    };
    using CI = CreateInfo;

    void init(const CI& ci);
    void shutdown() { startHasWorked(); }

    /// For Files: every mod of this run, the lowest first.
    [[nodiscard]] const std::vector<Files::Layer>& layers() const { return layers_; }
    /// Looks for files with these names that look like a mistake: changes of files that do not exist, and in mods also files that replace
    /// nothing and are not marked as new, and files that hide those of another mod. CreateInfo::mod_files may do both.
    void check(std::span<const std::string> names);

    /// The list for the menu, the lowest first, as the next start will use it. setOn() and move() replace it, so do not call them in a loop over it.
    [[nodiscard]] const std::vector<Mod>& all() const { return mods_; }
    void setOn(std::string_view id, bool on);
    /// To another place in all(). Mods that need each other stay in the right order.
    void move(std::string_view id, usize place);
    /// Something has changed that this run does not know.
    [[nodiscard]] bool needsRestart() const { return next_ != used_; }
    /// The mods of this run, for save games and crash reports: "bob_frost 1.2, carl_ice 1.0"
    [[nodiscard]] const std::string& used() const { return used_; }

    /// Everything that was wrong with mods and their files since the start, for the menu.
    [[nodiscard]] const std::vector<std::string>& problems() const { return problems_; }
    /// Of the running game, like "1.2"
    [[nodiscard]] const std::string& gameVersion() const { return game_version_; }
    /// Why all mods are off when the last start has not worked, or nothing.
    [[nodiscard]] const std::string& safeStart() const { return safe_start_; }

    /// Lua calls it before it runs a file, so that crash reports and safeStart() can name the last one of a mod. Every thread may do this.
    void setRunning(const std::string& label);
    /// Client calls it after some seconds. When the program ends in another way before that, the next start is one without mods.
    void startHasWorked();

  private:
    /// mods_[first] is the first one from this folder of mods.
    void findIn(const Path& folder, usize first, bool deeper);
    void add(const Path& path, usize first);
    /// Brings mods_ into the order of the player's list, and finds out what the next start will use.
    void update();
    void sort();
    void markProblems();
    /// Makes the player's list from mods_.
    void save();
    void addProblem(std::string text);

    [[nodiscard]] const Mod* find(std::string_view id) const;
    [[nodiscard]] const Mod* modOf(const Files::File& file) const;
    /// What the engine and the game have
    struct Known {
        std::set<std::string> folders;  // "weapons"
        std::set<std::string> endings;  // ".lua"
    };
    // They return what is wrong with files[i], or nothing. All files have the same name.
    [[nodiscard]] std::string checkFile(std::span<const Files::File> files, usize i, const Known& known, bool is_first) const;
    [[nodiscard]] std::string checkReplacement(std::span<const Files::File> files, usize i, const Mod& mod) const;
    [[nodiscard]] static std::string checkNewFile(const Files::File& file, const Mod& mod, const Known& known, bool is_first);

  private:
    CVar<std::string> list_{"mods.list", "", "The mods from the lowest to the highest. One with a - is off", {.saved = true}};
    CVar<bool> enabled_{"mods.enabled", true, "Whether the next start uses mods", {.saved = true}};
    std::string game_version_;
    std::vector<std::string> mod_files_;
    std::vector<Mod> mods_;
    std::vector<Files::Layer> layers_;
    std::string used_;
    std::string next_;  // What used() will be after a restart
    std::vector<std::string> problems_;

    std::string safe_start_;

    std::mutex marker_mutex_;  // For these two
    Path marker_;
    std::ofstream marker_file_;  // Open until the start has worked
};
}  // namespace mle

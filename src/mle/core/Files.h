#pragma once

#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "CVar.h"
#include "ConCmd.h"
#include "Jobs.h"
#include "Package.h"
#include "Service.h"

namespace mle {
/// All files of the engine, the game and the mods in one tree. The name of a file is its path in there:
///
///   weapons/bow.glb       a file of the game
///   mle/fonts/Mono.ttf    a file of the engine, which has all of its own in the folder mle
///
/// The tree consists of layers that lie on each other: the engine, the game, then every mod. When several have a file with the same name,
/// the highest one counts. Names are the same on every system, so capital letters matter on Windows too.
///
/// Every thread may read at any time. The tree only changes in takeChanged(), which belongs to the main thread.
class Files final {
    MLE_SERVICE(Files)

  public:
    static constexpr usize ALL_LAYERS = std::numeric_limits<usize>::max();

    struct Layer {
        std::string name{};    ///< "mods/bob_frost". Messages put it in front of a file, but not for mle, and for game only in the folder mle.
        Path path{};           ///< A folder or a zip file.
        bool watched = false;  ///< Somebody may work on it. When these are only mods, the setting files.live_reload has to be on too.
    };
    /// One file of one layer.
    struct File {
        std::string name;   ///< "weapons/bow.glb"
        std::string label;  ///< For messages: "mods/bob_frost/weapons/bow.glb". Every file has another one.
        usize layer = 0;    ///< The place in layers() of the folder it is in, 0 is the lowest. A layer may have several folders.
        PackedFile packed;

        /// This is not the file itself, but what a tool has made of it: ui/rect.frag.spv, weapons/bow.glb.cooked
        [[nodiscard]] bool isMadeByTool() const { return packed.path != name; }

        bool operator==(const File&) const = default;
    };

    /// The lowest layer comes first.
    void init(std::vector<Layer> layers);
    void shutdown();
    /// The layers in a file like the layers.txt next to every program. Each line is "name = folder or zip file", seen from this file. Those
    /// that start with / or C: belong to somebody who develops, and are watched. DLC that is not there is left out.
    [[nodiscard]] static std::vector<Layer> readLayers(const Path& file);

    /// Logs when it fails.
    [[nodiscard]] Expected<Bytes> read(std::string_view name) const;
    [[nodiscard]] Expected<std::string> readText(std::string_view name) const;
    /// For music and other files that are too large to read at once.
    [[nodiscard]] Expected<OpenFile> open(std::string_view name) const;
    [[nodiscard]] bool has(std::string_view name) const { return !find(name).empty(); }
    /// The names of all files in a folder and the folders in it: list("weapons", ".glb"). `below` leaves out this layer and the higher ones.
    [[nodiscard]] std::vector<std::string> list(std::string_view folder, std::string_view ending = {}, usize below = ALL_LAYERS) const;
    /// What to tell somebody who asks for a file that does not exist: there is no file "ui/Lgo.png", did you mean "ui/Logo.png"?
    [[nodiscard]] std::string whyMissing(std::string_view name, usize below = ALL_LAYERS) const;

    /// Every file with this name, the highest first, and in a layer the one that a tool has made. The others only take the first one.
    [[nodiscard]] std::vector<File> find(std::string_view name) const;
    [[nodiscard]] Expected<Bytes> read(const File& file) const;
    [[nodiscard]] Expected<OpenFile> open(const File& file) const;

    /// Looks for files that are new, gone or have changed, and returns their names. From then on, all functions see them like this. Client
    /// calls it once per update on the main thread, and tells everybody.
    [[nodiscard]] std::vector<std::string> takeChanged();

    [[nodiscard]] const std::vector<Layer>& layers() const { return layers_; }
    /// Files and folders that cannot be used, for example because of their name.
    [[nodiscard]] std::vector<std::string> problems() const { return tree()->problems; }

  private:
    /// Never changes, so whoever has one can read it without a lock.
    struct Tree {
        std::vector<File> files;  // By name, the highest layer first
        std::vector<std::string> problems;
    };
    using Look = std::vector<Package>;  // What is in the layers

    static std::shared_ptr<const Tree> makeTree(const std::vector<Layer>& layers, const Look& look);
    static Package settled(const Package& used, const Package& last, const Package& now);
    static std::vector<std::string> differences(const Tree& before, const Tree& after);

    /// Belongs to the job while that is running.
    struct Watch {
        Look used;  // The tree is made of this one.
        Look last;
        std::shared_ptr<const Tree> tree;  // A new one, or nothing
        std::vector<std::string> changed;
        std::chrono::steady_clock::time_point next{};  // When to look again

        void look(const std::vector<Layer>& layers, const Tree& before);
    };

    [[nodiscard]] std::shared_ptr<const Tree> tree() const;
    void print(std::string_view text) const;

  private:
    CVar<bool> live_reload_{"files.live_reload", false, "Loads files of the player's own mods again as soon as they change", {.saved = true}};
    ConCmd files_cmd_{"files", "Lists the files with this text in their name", [this](const ConArgs& args) { print(args.text()); }};

    std::vector<Layer> layers_;
    mutable std::mutex mutex_;  // For the pointer. Nobody has it for longer than it takes to copy that.
    std::shared_ptr<const Tree> tree_;

    bool developing_ = false;       // A layer that is no mod is watched.
    std::unique_ptr<Watch> watch_;  // Nothing when no layer is watched
    JobHnd job_;
};
}  // namespace mle

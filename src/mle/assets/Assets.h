#pragma once

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "AssetGroup.h"
#include "AssetHnd.h"
#include "Clip.h"
#include "Fronts.h"
#include "JobList.h"
#include "Material.h"
#include "MaterialReader.h"
#include "Model.h"
#include "Pool.h"
#include "Texture.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Service.h"

namespace mle {
struct AssetOptions {
    bool urgent = false;  ///< Before everything that nobody waits for
};

/// Models, clips, pictures and materials by the names of their files. Jobs load them, and nobody ever waits.
///
/// ModelHnd goblin = Assets::i().model("goblins/Pack1.glb#Goblin");  // The part after # is the name that it has in Blender.
/// ClipHnd run = Assets::i().clip("goblins/Pack1.glb#Run");
/// TextureHnd icon = Assets::i().texture("icons/fireball.png");
/// MaterialHnd blood = Assets::i().material("materials/goblin_blood");  // A Lua file, see mle/materials/standard.lua
///
/// goblin->bounds(), run->duration()  // Facts are there at once, but not when a file has to be cooked first. Then they are those of a stand-in.
/// goblin->geometry(), icon->tex()    // For drawing. As long as nothing is ready, it is that of a stand-in.
///
/// The same name always gives the same asset, and the same content in two files is only once on the card. Without a handle an asset stays until
/// something else needs the memory. A name that leads to nothing is reported once, and its handle shows the stand-in.
///
/// A file that no build has cooked, like one of a mod, is cooked by a job, and the result is kept in the folder of the player.
class Assets final {
    MLE_SERVICE(Assets)

  public:
    using Place = std::source_location;

    void init();
    /// The last handle has to be gone. The log names those that are left.
    void shutdown();

    // Any thread. Without a # they take the first one in the file.
    //
    // The facts about a file are read right here when nobody has asked for something in this file before. That takes about 0.03 ms, and much
    // longer when the disk is slow and has to look for it. So prepare() what a game may need in the middle of a fight.

    [[nodiscard]] ModelHnd model(std::string_view name, const AssetOptions& options = {}, Place place = Place::current()) {
        return ModelHnd{request({.kind = cook::Kind::MESH, .name = name, .is_urgent = options.urgent, .place = place})};
    }
    [[nodiscard]] ClipHnd clip(std::string_view name, const AssetOptions& options = {}, Place place = Place::current()) {
        return ClipHnd{request({.kind = cook::Kind::CLIP, .name = name, .is_urgent = options.urgent, .place = place})};
    }
    [[nodiscard]] TextureHnd texture(std::string_view name, const AssetOptions& options = {}, Place place = Place::current()) {
        return TextureHnd{request({.kind = cook::Kind::TEXTURE, .name = name, .is_urgent = options.urgent, .place = place})};
    }
    /// A model loads its own ones by itself. This is for another one in the place of one of them, see Model::findMaterial().
    [[nodiscard]] MaterialHnd material(std::string_view name, const AssetOptions& options = {}, Place place = Place::current()) {
        return MaterialHnd{request({.kind = cook::Kind::MATERIAL, .name = name, .is_urgent = options.urgent, .place = place})};
    }
    /// From now on the first one looks like the other one, for everybody who has it: ("goblins/Pack1.glb#Body", "materials/goblin_blood"). An
    /// empty name takes that back.
    void replaceMaterial(const std::string& name, const std::string& by);

    /// Loads all of these. The name of a whole file means all models and clips in it.
    [[nodiscard]] AssetGroup group(std::span<const std::string> names) { return startGroup(names, true); }
    /// Only reads the facts about these files, and keeps them until the end of the program. Some KB for each file. It goes on without the group too.
    AssetGroup prepare(std::span<const std::string> names) { return startGroup(names, false); }

    /// At the start of an update, on the main thread. From here on it sees what the render thread has seen before.
    void beginFrame();
    /// At the start of a picture, on the render thread, after Gpu::beginFrame(). What has arrived until then can be drawn in this one. Loading
    /// needs these: it stops when there is too much that no frame has taken yet.
    void beginDrawing();

    /// The array of all materials, for shaders. Its content only changes in beginDrawing(), and its address never does.
    [[nodiscard]] MaterialsPtr materials() const { return material_buffer_->address(); }

    /// These files have changed. Client calls it on the main thread. What comes from them is loaded again, and until then, or when something is
    /// wrong with a file, the old one stays.
    void reload(const std::vector<std::string>& files);

    struct Memory {
        u64 used = 0;   ///< By everything that is loaded, or on its way
        u64 limit = 0;  ///< When it is more, assets without a handle go, those that are unused for the longest time first.
    };
    [[nodiscard]] Memory memory() const;

  private:
    using Slot = assets::Slot;
    friend class Asset;
    friend class Model;
    friend class Texture;
    friend struct assets::Slot;
    friend const Asset* assets::standIn(cook::Kind kind);
    friend std::expected<Slot*, std::string> assets::fromLua(cook::Kind kind, const sol::object& v);

    static constexpr u32 MAX_MATERIALS = 16'384;

    struct Request {
        cook::Kind kind{};
        std::string_view name;
        bool is_urgent = false;
        bool is_needed = false;   // By something whose turn it is
        std::string_view user{};  // Whoever asks, or the place in the code
        Place place{};
    };
    /// A new version of an asset, until everything it needs is on the card
    struct Arriving {
        Slot* slot = nullptr;
        std::unique_ptr<Asset> version{};
        std::string error{};
        bool is_gone = false;  // The file is fine, but does not have this any more. So the old one goes too.
        u64 bytes = 0;         // That this one has sent, and that are still on their way
    };
    /// What has to go without the lock, because there may be handles in it. So it comes in front of the lock.
    struct Gone {
        MLE_NO_COPY_MOVE(Gone)
        Gone() = default;
        ~Gone();

        std::vector<std::unique_ptr<Slot>> slots;
        std::vector<std::unique_ptr<Asset>> versions;
        std::vector<AssetHnd<Asset>> handles;
        u64 unused_since = 0;  // For what only these have used
    };

    /// The one with this name, with one handle more
    [[nodiscard]] Slot* request(const Request& wish);
    void removeLastHandle(Slot& slot);

    /// Shows the facts and the stand-in. Without a front, or when there is no such part, these are the facts of the stand-in too.
    [[nodiscard]] std::unique_ptr<Asset> makeVersion(cook::Kind kind, const assets::FrontHnd& front, std::string_view part) const;
    [[nodiscard]] const cook::Part& standInFor(cook::Kind kind) const;
    /// What a stand-in for a model looks like
    [[nodiscard]] Geometry box(const AABB& bounds) const;

    // Loading
    void startLoading();
    void loadNext();
    /// Nothing when a file has to be cooked first.
    [[nodiscard]] std::optional<Arriving> load(Slot& slot, std::string& to_cook);
    [[nodiscard]] std::optional<Arriving> loadMaterial(Slot& slot, std::string& to_cook);
    /// Puts everything on the card that is not there yet. Returns what has gone wrong, or nothing.
    [[nodiscard]] std::string send(Arriving& to);
    /// Everything that comes from this file, except what is shown with the same content already.
    void loadAgain(const std::string& file);

    [[nodiscard]] AssetGroup startGroup(std::span<const std::string> names, bool load);
    /// Finds out what stands behind a name.
    void lookUp(const std::shared_ptr<AssetGroup::State>& group, usize number, bool load);

    // These need the lock.
    [[nodiscard]] bool hasArrived(Arriving& arriving);
    void show(Arriving& arriving, Gone& gone);
    void loadAgain(Slot& slot, Gone& gone);
    void loadLater(Slot& slot);
    /// Its file still has what is on the card, so it can be loaded once more.
    [[nodiscard]] bool canComeBack(const Slot& slot) const;
    /// Takes a picture from the card, and then loads it again.
    void replaceByStandIn(Slot& slot);
    /// A version gets one more part. Returns that when it is new on the card, and somebody has to send its data.
    [[nodiscard]] assets::CardPart* addPart(Arriving& to, const cook::Part& part);
    /// In on_card_
    [[nodiscard]] std::pair<u64, u32> keyOf(const cook::Part& part) const;
    void takeFromCard(Asset& version, Gone& gone);
    void addToUnused(Slot& slot);
    void remove(Slot& slot, Gone& gone);
    [[nodiscard]] bool takeRow(Slot& slot);
    void writeMaterials();

    /// The one that nobody has drawn for the longest time gets smaller, or the one that was drawn last gets larger, if it fits into so many bytes.
    [[nodiscard]] bool changeOnePicture(bool smaller, u64 free);

    // Memory. These take the lock themselves when they need it.

    /// Of the card, which the setting can make smaller
    [[nodiscard]] u64 cardMemory(u64 real) const;
    [[nodiscard]] u64 limit() const;
    /// Removes what is unused until everything else fits into the limit.
    void makeRoom();
    /// Returns whether there is more room now.
    bool dropUnused(u64 limit);
    /// When the card is full, makes pictures smaller until everything fits. Later they get large again.
    void relieveCard();
    /// Loads what has found no room before and fits into so many bytes. Returns whether something is left. Needs the lock.
    [[nodiscard]] bool loadWhatFits(u64 free);
    void print(std::string_view text) const;

  private:
    CVar<u32> memory_setting_{"assets.memory_mb", 0, "Memory of the graphics card for models and pictures. 0 is half of what it has", {.saved = true}};
    CVar<u32> card_setting_{"assets.card_mb", 0, "Acts as if the graphics card had only this much memory. 0 is what it really has"};
    ConCmd list_cmd_{"assets.list", "Lists the models, clips, pictures and materials with this text in their name",
                     [this](const ConArgs& args) { print(args.text()); }};

    assets::Pool pool_{u64{64} << 20U};
    // Set once by init()
    assets::FrontHnd stand_in_;  // A file with one of each kind
    assets::CardPartHnd box_;
    ImageHnd loading_picture_;
    ImageHnd failed_picture_;
    std::array<std::unique_ptr<Asset>, std::variant_size_v<cook::PartInfo>> nothing_;  // For empty handles, for each Kind
    std::unique_ptr<Asset> failed_material_;
    std::unique_ptr<Asset> plain_material_;  // For models without one
    BufferHnd material_buffer_;

    assets::JobList jobs_;
    assets::Fronts fronts_{jobs_, [this](const std::string& file) { loadAgain(file); }};
    assets::MaterialReader material_reader_{fronts_};
    std::atomic<u64> frame_ = 1;

    mutable std::mutex mutex_;  // For everything below, and for the slots
    std::array<std::map<std::string, std::unique_ptr<Slot>, std::less<>>, std::variant_size_v<cook::PartInfo>> slots_;  // For each Kind
    std::map<std::pair<u64, u32>, assets::CardPartHnd> on_card_;  // By the hash of the part, and how many of its mips are missing
    u64 used_ = 0;                                                // Bytes of on_card_
    std::set<std::pair<u64, Slot*>> unused_;                      // By unused_since
    u64 last_unused_ = 0;
    bool has_warned_ = false;  // About the limit

    std::deque<Slot*> queue_;  // To load, the next one first
    usize loading_ = 0;        // Jobs that do this
    u64 on_its_way_ = 0;       // Bytes in arriving_
    std::vector<Arriving> arriving_;
    std::vector<Slot*> for_main_;  // The render thread shows something new for these.
    std::atomic<bool> closing_ = false;

    std::map<std::string, std::string> replaced_;  // Materials
    std::vector<MaterialData> material_data_;      // By Slot::row
    std::vector<u32> free_rows_;
    bool materials_changed_ = true;

    std::vector<Slot*> no_room_;   // The card had no memory for these.
    std::map<u64, u32> skipped_;   // How many mips are missing, by the hash of a picture
    std::optional<u64> changing_;  // The hash of the picture that is on its way with another size
    bool has_made_room_ = false;   // For no_room_
    u64 next_look_ = 0;            // At the memory of the card, by frame_
    u64 last_smaller_ = 0;         // When a picture was made smaller
    u64 next_try_ = 0;             // For those that have failed without room, by frame_, or 0
};
}  // namespace mle

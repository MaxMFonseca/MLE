#pragma once

#include <array>
#include <atomic>
#include <expected>
#include <memory>
#include <sol/forward.hpp>
#include <string>
#include <utility>
#include <vector>

#include "Asset.h"
#include "mle/core/Threads.h"

namespace mle {
class Clip;
class Material;
class Model;
class Texture;

namespace assets {
/// Everything about one name. Handles point to it.
struct Slot {
    std::string name;
    cook::Kind kind{};
    std::atomic<u32> handles = 0;

    /// What the handles show on the render thread, and everywhere else. Each of the two threads changes its own between two frames.
    enum Side : u8 { MAIN, RENDER };
    std::array<std::atomic<const Asset*>, 2> shown{};
    [[nodiscard]] const Asset* get() const { return shown[threads::currentRole() == ThreadRole::RENDER ? RENDER : MAIN].load(std::memory_order_acquire); }

    // The rest belongs to Assets.
    std::vector<std::unique_ptr<Asset>> versions;  // All that have ever been shown
    bool is_loading = false;                       // Somebody works on it, or a thread does not show the newest version yet.
    bool is_stale = false;                         // Its file has changed since that has begun.
    bool has_failed_once = false;                  // Its data did not fit to its facts, so these are read again.
    u32 row = 0;                                   // Of a material in the array for shaders, or 0
    u64 unused_since = 0;                          // In no unit, but it grows. 0 as long as it cannot be removed
    u64 lacks = 0;                                 // Bytes that it has not found on the card
    bool is_left_over = false;                     // Assets has stopped before the last handle was gone.
    std::string first_user;                        // For messages
    std::vector<std::string> files;                // Of a material: all that it comes from

    void addHandle() { handles.fetch_add(1, std::memory_order_relaxed); }
    void removeHandle();
};

/// The one that an empty handle shows
[[nodiscard]] const Asset* standIn(cook::Kind kind);
/// One handle more for the name in a Lua file, or what is wrong with that name.
[[nodiscard]] std::expected<Slot*, std::string> fromLua(cook::Kind kind, const sol::object& v);
}  // namespace assets

/// Refers to a model, a clip, a texture or a material, see Assets. It is 8 bytes large, and every thread may copy and destroy one. The asset stays as long as
/// there is one.
///
/// -> always works, also with an empty handle: as long as nothing is ready it shows a stand-in, a grey box, picture or material, or a pose of rest.
/// What it shows only changes between two frames: on the render thread in Assets::beginDrawing(), and everywhere else in Assets::beginFrame().
/// So the render thread gives its jobs what get() returns, and not the handle.
///
/// In a struct for Lua data it is read from a name, and begins to load at once: r.req("model", model). For a list of everything in a game
/// take a FileName instead, and ask Assets for the handle when the thing is needed.
template <typename T>
class AssetHnd final {
  public:
    AssetHnd() = default;
    AssetHnd(const AssetHnd& other) :
        slot_(other.slot_) {
        if (slot_ != nullptr) {
            slot_->addHandle();
        }
    }
    AssetHnd(AssetHnd&& other) noexcept :
        slot_(std::exchange(other.slot_, nullptr)) {}
    AssetHnd& operator=(AssetHnd other) noexcept {
        std::swap(slot_, other.slot_);
        return *this;
    }
    ~AssetHnd() {
        if (slot_ != nullptr) {
            slot_->removeHandle();
        }
    }

    [[nodiscard]] const T* get() const { return as<const T*>(slot_ != nullptr ? slot_->get() : assets::standIn(T::KIND)); }
    const T* operator->() const { return get(); }
    const T& operator*() const { return *get(); }

    [[nodiscard]] AssetState state() const { return get()->state(); }
    [[nodiscard]] bool ready() const { return state() == AssetState::READY; }
    /// "goblins/Pack1.glb#Goblin", or nothing.
    [[nodiscard]] const std::string& name() const {
        static const std::string EMPTY;
        return slot_ != nullptr ? slot_->name : EMPTY;
    }

    /// It is not empty.
    explicit operator bool() const { return slot_ != nullptr; }
    bool operator==(const AssetHnd&) const = default;

    static std::expected<AssetHnd, std::string> fromLua(const sol::object& v) {
        return assets::fromLua(T::KIND, v).transform([](assets::Slot* slot) { return AssetHnd{slot}; });
    }

  private:
    friend class Assets;

    /// It has been counted already.
    explicit AssetHnd(assets::Slot* slot) :
        slot_(slot) {}

    assets::Slot* slot_ = nullptr;
};
using ClipHnd = AssetHnd<Clip>;
using MaterialHnd = AssetHnd<Material>;
using ModelHnd = AssetHnd<Model>;
using TextureHnd = AssetHnd<Texture>;
}  // namespace mle

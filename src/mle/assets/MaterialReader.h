#pragma once

#include <expected>
#include <memory>
#include <mutex>
#include <sol/forward.hpp>
#include <string>
#include <vector>

#include "Fronts.h"
#include "MaterialLook.h"

namespace mle {
class Lua;
}

namespace mle::assets {
/// Reads materials from Lua files and models. It has its own Lua, so a job can do this while the game runs scripts. Any thread, one after the
/// other.
class MaterialReader final {
  public:
    MLE_NO_COPY_MOVE(MaterialReader)
    explicit MaterialReader(Fronts& fronts);
    ~MaterialReader();

    /// "materials/goblin_blood", or "goblins/Pack1.glb#Body" for one that a model has
    [[nodiscard]] static bool isInModel(std::string_view name);
    /// Why nobody can read a material with this name, or nothing. Whether a model has one is only said when its facts are there.
    [[nodiscard]] static std::string mistakeIn(const std::string& name);

    struct Found {
        std::shared_ptr<const MaterialLook> look{};  ///< Null when it cannot be used.
        std::string error{};                         ///< Why, when nobody has said so yet
        bool is_gone = false;                        ///< The model is fine, but has no such material.
        std::string to_cook{};                       ///< Or it needs this file, and whoever wants to know has to ask again when it is cooked.
        std::vector<std::string> files{};            ///< All that it comes from. When one of them changes, it has to be read again.
    };
    [[nodiscard]] Found read(const std::string& name);

    /// Runs changed Lua files again. Returns all that have another content now.
    [[nodiscard]] std::vector<std::string> reload(const std::vector<std::string>& files);

  private:
    /// `place` is where somebody has written this name, and `way` are the materials that have led to it.
    [[nodiscard]] std::shared_ptr<const MaterialLook> lookOf(const std::string& name, const std::string& place, std::vector<std::string>& way, Found& found);
    /// The table that a file returns
    [[nodiscard]] Expected<sol::object> require(const std::string& name, Found& found);
    [[nodiscard]] std::shared_ptr<const Surface> surfaceOf(const std::string& name, Found& found);

    Fronts& fronts_;
    std::mutex mutex_;
    std::unique_ptr<Lua> lua_;  // From the first material in a Lua file on
};
}  // namespace mle::assets

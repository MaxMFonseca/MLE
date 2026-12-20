#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "CardPart.h"
#include "Front.h"

namespace mle {
template <typename T>
class AssetHnd;

enum class AssetState : u8 {
    LOADING,  ///< The stand-in is shown.
    READY,
    FAILED,  ///< The stand-in is shown, and the log says why.
};

/// What models, clips, textures and materials have in common.
///
/// The facts about one are there at once and never change. When a file changes, its handles show another Asset, but this one stays as long as
/// somebody has a handle. So every thread may keep a pointer to it for that long, and read its facts. What is on the card is another thing: ask
/// the handle again in every frame.
class Asset {
  public:
    MLE_NO_COPY_MOVE(Asset)
    static constexpr auto KIND = cook::Kind::MESH;  ///< Each class has its own. An empty handle to any kind of asset shows a box.
    virtual ~Asset();

    [[nodiscard]] AssetState state() const { return state_; }

  protected:
    Asset(assets::FrontHnd front, const cook::Part& part);

    template <typename Info>
    [[nodiscard]] const Info& facts() const {
        return std::get<Info>(part_->info);
    }
    /// It is part of this frame.
    void markDrawn() const;

    assets::FrontHnd front_;  // The file with the facts. When nobody knows them, that of the stand-in.
    const cook::Part* part_;
    std::vector<assets::CardPartHnd> on_card_;  // First that of part_, then that of alsoNeeds(). Empty when only the stand-in can be shown.
    std::vector<AssetHnd<Asset>> needs_;        // Other assets: the materials of a model, the pictures of a material. It is only ready with them.

  private:
    friend class Assets;

    /// Another part whose data has to be on the card, or nothing.
    [[nodiscard]] virtual const cook::Part* alsoNeeds() const { return nullptr; }
    /// Takes over what on_card_ has, or the stand-in.
    virtual void show() = 0;

    AssetState state_ = AssetState::LOADING;
    mutable std::atomic<u64> last_drawn_ = 0;  // The frame
};
}  // namespace mle

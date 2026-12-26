#pragma once

#include <memory>
#include <span>

#include "Asset.h"

namespace mle {
/// How the joints of a model move.
class Clip final : public Asset {
  public:
    static constexpr auto KIND = cook::Kind::CLIP;

    Clip(assets::FrontHnd front, const cook::Part& part) :
        Asset(std::move(front), part) {}

    // Facts. When there is no such clip, it is one of a second in which nothing happens.

    [[nodiscard]] f32 duration() const { return info().duration; }
    [[nodiscard]] bool loops() const { return info().loop; }
    /// Sorted by time
    [[nodiscard]] std::span<const cook::ClipInfo::Event> events() const { return info().events; }
    [[nodiscard]] const cook::ClipInfo& info() const { return facts<cook::ClipInfo>(); }
    /// What it moves. Another model can use it when its joints_hash is the same.
    [[nodiscard]] const cook::SkeletonInfo& skeleton() const { return std::get<cook::SkeletonInfo>(front_->file.parts()[info().skeleton].info); }

    /// Each joint relative to its parent, at a time from 0 to duration(). It is the pose of rest until the clip is ready. `out` may have any size:
    /// joints that the clip does not know do not move away from their parents.
    void sample(f32 time, std::span<cook::Transform> out) const;

  private:
    void show() override;

    std::shared_ptr<const Bytes> bytes_;  // For data_
    cook::ClipInfo::Data data_;
};
}  // namespace mle

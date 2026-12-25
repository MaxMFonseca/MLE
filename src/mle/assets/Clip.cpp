#include "Clip.h"

#include <algorithm>
#include <ranges>

namespace mle {
void Clip::sample(f32 time, std::span<cook::Transform> out) const {
    const auto& joints = skeleton().joints;
    if (data_.tracks.empty()) {
        std::ranges::transform(joints | std::views::take(out.size()), out.begin(), &cook::SkeletonInfo::Joint::rest);
    } else {
        info().sample(data_, time, out);
    }
    std::ranges::fill(out | std::views::drop(joints.size()), cook::Transform{});
}

void Clip::show() {
    if (on_card_.empty()) {
        tracks_ = 0;
        samples_ = 0;
        return;  // Somebody may still use data_.
    }
    const auto& clip = *on_card_.front();
    bytes_ = clip.copy;
    data_ = info().data(*bytes_);
    tracks_ = clip.place.address();
    if (!data_.samples.empty()) {  // Some clips are only a pose.
        samples_ = clip.place.address() + as<u64>(rAs<const u8*>(data_.samples.data()) - bytes_->data());
    }
}
}  // namespace mle

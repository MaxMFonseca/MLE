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
    if (!on_card_.empty()) {  // Without it, somebody may still use data_.
        bytes_ = on_card_.front()->copy;
        data_ = info().data(*bytes_);
    }
}
}  // namespace mle

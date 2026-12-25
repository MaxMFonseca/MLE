#pragma once

#include <vector>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::light {
/// One value for each pixel. The first row is the top one.
template <typename T>
class Picture final {
  public:
    Picture() = default;
    explicit Picture(vec2u size, const T& value = T{}) :
        size_(size),
        pixels_(as<usize>(size.x) * size.y, value) {}

    [[nodiscard]] vec2u size() const { return size_; }
    [[nodiscard]] bool contains(vec2i p) const { return p.x >= 0 && p.y >= 0 && p.x < as<i32>(size_.x) && p.y < as<i32>(size_.y); }

    [[nodiscard]] T& operator[](vec2u p) { return pixels_[(as<usize>(p.y) * size_.x) + p.x]; }
    [[nodiscard]] const T& operator[](vec2u p) const { return pixels_[(as<usize>(p.y) * size_.x) + p.x]; }

    /// Row by row.
    [[nodiscard]] const std::vector<T>& pixels() const { return pixels_; }

  private:
    vec2u size_{0U};
    std::vector<T> pixels_;
};
}  // namespace mle::light

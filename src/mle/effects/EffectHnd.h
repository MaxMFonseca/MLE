#pragma once

#include <memory>
#include <utility>

#include "mle/math/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// An effect that goes on for as long as this exists. Then nothing new comes from it, and what is there fades out. It may live longer than Effects.
class EffectHnd final {
  public:
    MLE_NO_COPY(EffectHnd)

    EffectHnd() = default;
    EffectHnd(EffectHnd&& other) noexcept :
        wish_(std::move(other.wish_)) {}
    EffectHnd& operator=(EffectHnd&& other) noexcept {
        std::swap(wish_, other.wish_);
        other.reset();
        return *this;
    }
    ~EffectHnd() { reset(); }

    /// Ends it now.
    void reset() {
        if (wish_) {
            wish_->ended = true;
            wish_.reset();
        }
    }
    /// It is there at the end of the next step, and trails lie along the straight way to it.
    void setPos(vec3f pos) const {
        if (wish_) {
            wish_->pos = pos;
        }
    }
    void setDir(vec3f dir) const {
        if (wish_) {
            wish_->dir = dir;
        }
    }
    /// How much of its light and of its new particles there is, 0 to 1
    void setStrength(f32 strength) const {
        if (wish_) {
            wish_->strength = strength;
        }
    }

    explicit operator bool() const { return wish_ != nullptr; }

  private:
    friend class Effects;
    struct Wish {
        vec3f pos{0.0F};
        vec3f dir{0.0F, 0.0F, 1.0F};
        f32 strength = 1.0F;
        bool ended = false;
    };
    explicit EffectHnd(std::shared_ptr<Wish> wish) :
        wish_(std::move(wish)) {}

  private:
    std::shared_ptr<Wish> wish_;
};
}  // namespace mle

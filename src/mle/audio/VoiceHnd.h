#pragma once

#include <utility>

#include "mle/math/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// A sound that goes on for as long as this exists, and then fades out. It may live longer than Audio.
class VoiceHnd final {
  public:
    MLE_NO_COPY(VoiceHnd)

    VoiceHnd() = default;
    VoiceHnd(VoiceHnd&& other) noexcept :
        id_(std::exchange(other.id_, 0)) {}
    VoiceHnd& operator=(VoiceHnd&& other) noexcept {
        std::swap(id_, other.id_);
        other.reset();
        return *this;
    }
    ~VoiceHnd() { reset(); }

    /// Ends it now.
    void reset();
    void setPos(vec2f pos) const;
    /// Takes the place of PlayCI::intensity.
    void setGain(f32 gain) const;
    void setPitch(f32 pitch) const;

    /// False only before a sound was started, and after reset(). A sound that nobody can hear is still one.
    explicit operator bool() const { return id_ != 0; }

  private:
    friend class Audio;
    explicit VoiceHnd(u64 id) :
        id_(id) {}

  private:
    u64 id_ = 0;
};
}  // namespace mle

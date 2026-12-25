#include "VoiceHnd.h"

#include "Audio.h"

namespace mle {
void VoiceHnd::reset() {
    if (const u64 id = std::exchange(id_, 0); id != 0 && Audio::running()) {
        Audio::i().events_.stop(id);
    }
}

void VoiceHnd::setPos(vec2f pos) const {
    if (Audio::running()) {
        Audio::i().events_.setPos(id_, pos);
    }
}

void VoiceHnd::setGain(f32 gain) const {
    if (Audio::running()) {
        Audio::i().events_.setGain(id_, gain);
    }
}

void VoiceHnd::setPitch(f32 pitch) const {
    if (Audio::running()) {
        Audio::i().events_.setPitch(id_, pitch);
    }
}
}  // namespace mle

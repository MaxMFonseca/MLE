#pragma once

#include <vector>

#include "Event.h"
#include "mle/utils/File.h"

namespace mle::input {
/// Everything the player did, update by update.
struct Recording {
    struct Update {
        f32 dt = 0.0F;
        std::vector<Event> events{};

        void fields(this auto& self, auto& archive) { archive(self.dt, self.events); }
    };

    vec2u window_size{};
    vec2f cursor{};  ///< At the start, when no key is held.
    bool cursor_inside = false;
    std::vector<Update> updates{};

    Result save(const Path& path) const;
    /// CORRUPTED when anything in the file is wrong.
    [[nodiscard]] static Expected<Recording> load(const Path& path);

    void fields(this auto& self, auto& archive) { archive(self.window_size, self.cursor, self.cursor_inside, self.updates); }
};
}  // namespace mle::input

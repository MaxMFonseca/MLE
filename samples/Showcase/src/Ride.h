#pragma once

#include <vector>

#include "mle/lua/TableReader.h"
#include "mle/math/Camera.h"

namespace showcase {
using namespace mle;

/// A way for the camera through some places, smooth in all that it does. It begins and ends slowly, or goes around for ever.
struct Ride {
    struct Key {
        vec3f from{};
        vec3f to{0.0F, 1.0F, 0.0F};  ///< What it looks at
        f32 fov = 41.0F;             ///< Degrees between the top and the bottom of the picture

        void read(lua::TableReader& r);
    };
    f32 seconds = 8.0F;
    bool loops = false;
    std::vector<Key> keys;

    void read(lua::TableReader& r);
    [[nodiscard]] Camera at(f32 second) const;
};

/// From 0 to 1, slow at both ends
[[nodiscard]] f32 easy(f32 t);
}  // namespace showcase

#include "Ride.h"

#include <algorithm>
#include <cmath>

namespace showcase {
void Ride::Key::read(lua::TableReader& r) {
    r.req("from", from);
    r.req("to", to);
    r.opt("fov", fov, {.min = 5, .max = 120});
    if (from == to) {
        r.fail("to", "the camera cannot look at the place where it is");
    }
}

void Ride::read(lua::TableReader& r) {
    r.opt("seconds", seconds, {.min = 0.1});
    r.opt("loops", loops);
    r.req("keys", keys);
    if (keys.empty()) {
        r.fail("keys", "there has to be at least one");
    }
}

Camera Ride::at(f32 second) const {
    if (keys.empty()) {
        return {};
    }
    const auto count = as<i32>(keys.size());
    const f32 part = second / seconds;
    const f32 way = loops ? (part - std::floor(part)) * as<f32>(count) : easy(part) * as<f32>(count - 1);
    const i32 first = std::min(as<i32>(way), loops ? count - 1 : std::max(count - 2, 0));
    const f32 t = way - as<f32>(first);
    const auto key = [&](i32 number) -> const Key& { return keys[as<usize>(loops ? (number + count) % count : std::clamp(number, 0, count - 1))]; };
    // A curve through all of them (Catmull and Rom)
    const auto curve = [&](auto Key::* what) {
        const auto a = key(first - 1).*what;
        const auto b = key(first).*what;
        const auto c = key(first + 1).*what;
        const auto d = key(first + 2).*what;
        return b + ((c - a) * (0.5F * t)) + ((a - (b * 2.5F) + (c * 2.0F) - (d * 0.5F)) * (t * t)) + (((b - c) * 1.5F) + ((d - a) * 0.5F)) * (t * t * t);
    };
    Camera ret = Camera::lookAt(curve(&Key::from), curve(&Key::to));
    ret.fov = glm::radians(curve(&Key::fov));
    return ret;
}

f32 easy(f32 t) {
    t = std::clamp(t, 0.0F, 1.0F);
    return t * t * (3.0F - (2.0F * t));
}
}  // namespace showcase

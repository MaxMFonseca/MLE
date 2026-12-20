#include "Heart.h"

#include <algorithm>
#include <cmath>

namespace showcase {
namespace {
constexpr f32 GOES = 0.7F;      // Seconds until a place is dark
constexpr f32 DARK = 2.6F;      // Seconds until the light comes back in the middle
constexpr f32 SPEED = 6.0F;     // Of the light, in meters per second
constexpr f32 COMES = 0.45F;    // Seconds until a place is bright
constexpr f32 FADES = 0.7F;     // Seconds in which a third of the flash is left
constexpr f32 INWARDS = 0.04F;  // The light goes out from the outside to the middle, so many seconds later for each meter.
constexpr f32 FAR = 20.0F;

f32 smooth(f32 t) {
    t = std::clamp(t, 0.0F, 1.0F);
    return t * t * (3.0F - (2.0F * t));
}
}  // namespace

bool Heart::touch() {
    if (!rests()) {
        return false;
    }
    since_ = 0.0F;
    return true;
}

void Heart::step(f32 dt) {
    dt_ = dt;
    since_ = std::min(since_ + dt, END);
}

f32 Heart::back(vec2f place) const {
    return since_ - DARK - (std::min(glm::distance(place, pos_), FAR) / SPEED);
}

f32 Heart::light(vec2f place) const {
    if (rests()) {
        return 1.0F;
    }
    const f32 left = 1.0F - smooth((since_ - (INWARDS * std::max(FAR - glm::distance(place, pos_), 0.0F))) / GOES);
    return std::max(left, smooth(back(place) / COMES));
}

f32 Heart::flash(vec2f place) const {
    const f32 since = back(place);
    return since > 0.0F && !rests() ? smooth(since / COMES) * std::exp(-since / FADES) : 0.0F;
}

bool Heart::returns(vec2f place) const {
    const f32 since = back(place);
    return !rests() && since >= 0.0F && since - dt_ < 0.0F;
}
}  // namespace showcase

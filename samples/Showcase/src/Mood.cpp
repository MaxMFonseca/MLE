#include "Mood.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace showcase {
namespace {
void addFog(Mood& mood, Params::Fog& fog) {
    mood.fog = {.color = fog.color.get(),
                .density = fog.density.get(),
                .height = fog.height.get(),
                .fade = fog.fade.get(),
                .patches = fog.patches.get(),
                .wind = fog.wind.get() * vec2f{0.9F, 0.4F},
                .haze = fog.haze.get(),
                .clear = fog.clear.get()};
    mood.edge = fog.edge.get();
}

void addPicture(Mood& mood, Params::Picture& picture) {
    mood.exposure *= picture.exposure.get();
    mood.grading = {.bloom = picture.bloom.get(),
                    .bloom_size = picture.bloom_size.get(),
                    .temperature = picture.temperature.get(),
                    .contrast = picture.contrast.get(),
                    .saturation = picture.saturation.get(),
                    .shadows = picture.shadows.get(),
                    .lights = picture.lights.get(),
                    .vignette = picture.vignette.get()};
    mood.blur = picture.blur.get();
}
}  // namespace

Mood Mood::at(Params::Sun& sun) {
    const f32 way = (sun.hour.get() - 6.0F) / 12.0F * std::numbers::pi_v<f32>;  // 0 when it comes up, and pi when it goes down
    const f32 side = glm::radians(sun.turn.get());
    const f32 height = std::sin(way);
    // As strong as at noon soon after it has come up. Between the two, there is a moment with no light at all, and nobody sees how it changes its place.
    const auto light = [](f32 above) { return std::clamp(above * 3.0F, 0.0F, 1.0F); };
    const f32 dusk = std::clamp((height + 0.15F) * 3.0F, 0.0F, 1.0F);
    const bool is_day = height >= 0.0F;
    const f32 across = std::cos(way) * (is_day ? 1.0F : -1.0F);  // The moon is where the sun is not.
    Mood ret;
    // Never quite above, so things always have a shadow.
    ret.day.sun_dir = {across * std::cos(side), (across * std::sin(side)) - 0.45F, std::max(std::abs(height), 0.08F)};
    ret.day.sun_color = is_day ? Color::mix(Color{"#ff8a45"}, Color{"#fff4e0"}, std::clamp(height * 1.8F, 0.0F, 1.0F)) : Color{"#8fb0ff"};
    ret.day.sun_power = is_day ? sun.power.get() * light(height) : sun.moon.get() * light(-height);
    ret.day.sky_color = Color::mix(Color{"#4060b0"}, Color{"#b8d4ff"}, dusk);
    ret.day.sky_power = sun.sky.get() * std::lerp(0.05F, 1.0F, dusk);
    ret.day.ground_color = Color{"#a09080"};
    ret.day.ground_power = ret.day.sky_power * 0.25F;
    ret.exposure = std::lerp(2.6F, 1.0F, dusk);  // Eyes get used to the dark.
    return ret;
}

Mood Mood::of(Params& params) {
    Mood ret = at(params.sun);
    addFog(ret, params.fog);
    addPicture(ret, params.picture);
    return ret;
}

void Mood::show(SceneView& view, vec2f player) const {
    view.day = day;
    view.fog = fog;
    if (edge < NO_EDGE - 0.5F) {
        view.fog.edge = {.center = player, .size = vec2f{edge}, .radius = edge, .width = edge * 0.6F};
    }
    view.grading = grading;
    view.exposure = exposure;
}
}  // namespace showcase

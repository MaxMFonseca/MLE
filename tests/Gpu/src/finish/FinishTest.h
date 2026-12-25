#pragma once

#include <functional>
#include <utility>
#include <vector>

#include "../lighting/Stage.h"
#include "mle/finish/Finish.h"

/// What comes out at the end of some steps, as it would be in a file: sRGB numbers from 0 to 1 when it is a finished picture
struct Seen {
    vec2u size{};
    std::vector<vec4f> pixels;

    [[nodiscard]] vec4f at(vec2u pixel) const { return pixels.at((usize{pixel.y} * size.x) + pixel.x); }
    /// The same in linear numbers
    [[nodiscard]] vec3f light(vec2u pixel) const { return vec3f{Color{at(pixel)}.toLinear()}; }
    [[nodiscard]] vec3f sumOfLight() const;
};

/// Runs steps in a frame of their own. They return the image that is looked at.
Seen look(const std::function<GraphImage(Graph&)>& steps);
/// The same for steps that begin with an image from fromLight() or fromPicture()
Seen look(Image& from, const std::function<GraphImage(Graph&, const GraphImage&)>& steps);

using LightFn = std::function<vec4f(vec2u pixel)>;
/// Light as DirectLight makes it. Without a function of its own, alpha is 1.
ImageHnd fromLight(vec2u size, const LightFn& light);
/// A finished picture from sRGB numbers
ImageHnd fromPicture(vec2u size, const LightFn& color);

/// A view of this size that changes nothing
ViewData flatView(vec2u visible, u32 guard = 0, f32 exposure = 1.0F);

/// No bloom, and nothing else that develop() can be without
inline const Grading PLAIN{.bloom = 0.0F};
/// The tone curve once more
vec3f referenceCurve(vec3f light);

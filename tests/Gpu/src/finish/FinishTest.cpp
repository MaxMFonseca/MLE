#include "FinishTest.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/packing.hpp>

vec3f Seen::sumOfLight() const {
    vec3d sum{0.0};
    for (const auto& pixel : pixels) {
        sum += vec3d{Color{pixel}.toLinear()};
    }
    return sum;
}

Seen look(const std::function<GraphImage(Graph&)>& steps) {
    GraphCache cache;
    Pixels pixels;
    Seen ret;
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto image = steps(g);
        pixels = {g, image};
        ret.size = image.extent();
    });
    ret.pixels = pixels.read(point);
    return ret;
}

Seen look(Image& from, const std::function<GraphImage(Graph&, const GraphImage&)>& steps) {
    return look([&](Graph& g) { return steps(g, g.import(from)); });
}

ImageHnd fromLight(vec2u size, const LightFn& light) {
    return halfImage({.name = "Light", .extent = size}, [&](u32 x, u32 y, u32, u32) { return light({x, y}); });
}

ImageHnd fromPicture(vec2u size, const LightFn& color) {
    std::vector<u32> pixels;
    for (u32 y = 0; y < size.y; ++y) {
        for (u32 x = 0; x < size.x; ++x) {
            pixels.push_back(glm::packUnorm4x8(color({x, y})));
        }
    }
    auto ret = unwrap(Gpu::i().upload(ImageCI{.name = "Picture", .format = Finish::PICTURE, .extent = size}, toBytes(pixels)));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([](GpuFrame&) {});
    return ret;
}

ViewData flatView(vec2u visible, u32 guard, f32 exposure) {
    return viewData(gameCamera(), {.visible = visible, .guard = guard, .exposure = exposure});
}

vec3f referenceCurve(vec3f light) {
    const f32 peak = std::max({light.r, light.g, light.b});
    if (peak <= 0.76F) {
        return light;
    }
    // A hyperbola that goes on without a bend and gets to 1 in the end
    const f32 most = 1.0F - (0.24F * 0.24F / (peak - 0.52F));
    const f32 colored = 1.0F / (1.0F + (0.08F * (peak - most)));
    return (light / peak * most * colored) + (most * (1.0F - colored));
}

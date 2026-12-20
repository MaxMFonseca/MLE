#include "Sky.h"

#include <cmath>
#include <numbers>
#include <vector>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 RADIUS = 240.0F;
constexpr u32 AROUND = 32;
constexpr u32 UP = 8;
}  // namespace

Sky::Sky() {
    std::vector<LiveMesh::Point> points;
    std::vector<u16> triangles;
    for (u32 y = 0; y <= UP; ++y) {
        const f32 up = as<f32>(y) / as<f32>(UP) * std::numbers::pi_v<f32> / 2.0F;
        for (u32 x = 0; x <= AROUND; ++x) {
            const f32 angle = as<f32>(x) / as<f32>(AROUND) * 2.0F * std::numbers::pi_v<f32>;
            const vec3f way{std::cos(angle) * std::cos(up), std::sin(angle) * std::cos(up), std::sin(up)};
            points.push_back({.pos = way * RADIUS, .normal = -way});
            if (x > 0 && y > 0) {
                const u32 a = ((y - 1) * (AROUND + 1)) + x - 1;
                const u32 above = a + AROUND + 1;
                for (const u32 i : {a, above + 1, a + 1, a, above, above + 1}) {  // Seen from inside
                    triangles.push_back(as<u16>(i));
                }
            }
        }
    }
    dome_ = std::make_shared<const LiveMesh>(
        LiveMesh::CI{.name = "Sky", .material = Assets::i().material("materials/sky"), .points = points, .indices = triangles});
}

void Sky::show(SceneView& view) const {
    const vec3f eye = view.camera.now.pos;
    view.models.push_back({.live = dome_, .place = cook::Transform{.position = {vec2f{eye}, 0.0F}}, .occluder = OCCLUDER_NONE, .order = -2});
}
}  // namespace showcase

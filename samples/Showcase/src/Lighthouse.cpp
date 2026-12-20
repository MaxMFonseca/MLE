#include "Lighthouse.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "Clock.h"
#include "Houses.h"
#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 REACH = 60.0F;  // Meters
constexpr f32 WARMS = 2.0F;   // Seconds until it is as bright as it gets
const Color LIGHT{"#ffe2a8"};
// Of what is seen of the beams
constexpr f32 LONG = 42.0F;   // Meters
constexpr f32 START = 0.22F;  // Radius
constexpr f32 END = 4.6F;
constexpr f32 DOWN = 0.13F;    // Radians
constexpr f32 USUAL = 600.0F;  // Power of the lamp for which they are as bright as their material says

/// A cone along x, open at both ends
LiveMeshPtr makeBeam() {
    constexpr u32 AROUND = 32;
    constexpr u32 ALONG = 12;
    std::vector<LiveMesh::Point> points;
    std::vector<u16> triangles;
    for (u32 x = 0; x <= ALONG; ++x) {
        const f32 part = as<f32>(x) / as<f32>(ALONG);
        for (u32 i = 0; i <= AROUND; ++i) {
            const f32 angle = as<f32>(i) / as<f32>(AROUND) * 2.0F * std::numbers::pi_v<f32>;
            const vec3f out{0.0F, std::cos(angle), std::sin(angle)};
            points.push_back({.pos = (out * std::lerp(START, END, part)) + vec3f{part * LONG, 0.0F, 0.0F},
                              .normal = glm::normalize(out - vec3f{(END - START) / LONG, 0.0F, 0.0F}),
                              .uv = {part, 0.0F}});
            if (x > 0 && i > 0) {
                const u32 a = ((x - 1) * (AROUND + 1)) + i - 1;
                const u32 next = a + AROUND + 1;
                for (const u32 k : {a, next, next + 1, a, next + 1, a + 1}) {
                    triangles.push_back(as<u16>(k));
                }
            }
        }
    }
    return std::make_shared<const LiveMesh>(
        LiveMesh::CI{.name = "Beam", .material = Assets::i().material("materials/beam"), .points = points, .indices = triangles});
}
}  // namespace

Lighthouse::Lighthouse(const Place& place) :
    case_(Assets::i().model("island/lighthouse_case.glb")),
    lens_(Assets::i().model("island/lighthouse_lens.glb")),
    beam_(makeBeam()) {
    const auto tower = std::ranges::find(place.things, Place::Role::LIGHTHOUSE, &Place::Thing::role);
    if (tower != place.things.end()) {
        base_ = tower->place();
        tower_ = Assets::i().model(tower->model.text);
    }
}

std::vector<std::string> Lighthouse::assets() const {
    return base_ ? std::vector<std::string>{tower_.name(), case_.name(), lens_.name()} : std::vector<std::string>{};
}

void Lighthouse::step(f32 dt, f32 hour, const Land& land, Params::Village& params) {
    if (!base_) {
        return;
    }
    const f32 height = land.field().height(vec2f{base_->position});
    const f32 goal = isBetween(hour, 17.8F, 6.2F) ? 1.0F : 0.0F;
    if (!has_begun_) {
        lift_ = height;
        light_ = goal;
        has_begun_ = true;
    }
    lift_.move(height);
    light_.move(std::clamp(goal, light_.now - (dt / WARMS), light_.now + (dt / WARMS)));
    turn_.move(turn_.now + (glm::radians(params.beam_speed.get()) * dt));
    if (constexpr f32 ROUND = 2.0F * std::numbers::pi_v<f32>; turn_.now > ROUND) {
        turn_.now -= ROUND;
        turn_.before -= ROUND;
    }
}

Moving<cook::Transform> Lighthouse::at(vec3f place, bool turns) const {
    const auto now = [&](f32 lift, f32 turn) {
        return cook::Transform{.position = vec3f{base_->matrix() * vec4f{place, 1.0F}} + vec3f{0.0F, 0.0F, lift},
                               .rotation = base_->rotation * glm::angleAxis(turns ? turn : 0.0F, vec3f{0, 0, 1}),
                               .scale = base_->scale};
    };
    Moving<cook::Transform> ret{now(lift_.before, turn_.before)};
    ret.now = now(lift_.now, turn_.now);
    return ret;
}

void Lighthouse::show(SceneView& view, Params::Village& params) const {
    if (!base_) {
        return;
    }
    const auto number = as<u32>(view.models.size());
    // It holds the lamp: the glass around it throws no shadow in its light, and the case does.
    view.models.push_back({.model = tower_, .place = at({}, false), .holds_lamp = true});
    for (Color& window : view.models.back().colors) {
        const f32 light = light_.now * params.windows.get() / Houses::MOST;
        window = Color{light, light, light};
    }
    const auto* const lamp = tower_.ready() ? tower_->socket("lamp") : nullptr;
    if (lamp == nullptr) {
        return;
    }
    const vec3f place = lamp->transform.position;
    view.models.push_back({.model = case_, .place = at(place, true), .occluder = OCCLUDER_NONE});
    if (light_.now > 0.0F) {
        view.models.push_back({.model = lens_, .place = at(place, true), .is_lamp = true});
        view.held_lamps.push_back(
            {.lamp = {.pos = place, .color = LIGHT, .power = params.beam.get() * light_.now, .reach = REACH, .size = 0.15F, .shadow = true},
             .held_by = number});
        const f32 much = light_.now * std::min(params.beam.get() / USUAL, 1.0F);
        for (const f32 side : {0.0F, std::numbers::pi_v<f32>}) {
            Moving<cook::Transform> beam = at(place, true);
            const quat way = glm::angleAxis(side, vec3f{0, 0, 1}) * glm::angleAxis(DOWN, vec3f{0, 1, 0});
            beam.before.rotation = beam.before.rotation * way;
            beam.now.rotation = beam.now.rotation * way;
            view.models.push_back({.live = beam_, .place = beam, .occluder = OCCLUDER_NONE});
            view.models.back().colors[0] = Color{much, much, much};
        }
    }
}
}  // namespace showcase

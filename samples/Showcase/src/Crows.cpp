#include "Crows.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 CLOSE = 3.2F;   // Meters
constexpr f32 FLIGHT = 3.5F;  // Seconds until nobody sees it
constexpr f32 FLAP = 9.0F;    // Times per second that the wings change

f32 angleOf(vec2f way) {
    return std::atan2(way.x, -way.y);
}
}  // namespace

Crows::Crows(const Place& place) :
    sits_(Assets::i().model("graveyard/crow_sit.glb")),
    up_(Assets::i().model("graveyard/crow_up.glb")),
    down_(Assets::i().model("graveyard/crow_down.glb")) {
    for (const vec3f& perch : place.perches) {
        One one{.perch = perch, .angle = rng_.rngf(-1.5F, 1.5F), .seconds = rng_.rngf(1.0F, 6.0F)};
        one.place = placeOf(one);
        all_.push_back(one);
    }
}

std::vector<std::string> Crows::assets() const {
    return {sits_.name(), up_.name(), down_.name()};
}

usize Crows::sitting() const {
    return as<usize>(std::ranges::count(all_, Does::SITS, &One::does));
}

cook::Transform Crows::placeOf(const One& one) {
    vec3f pos = one.perch;
    f32 angle = one.angle;
    if (one.does != Does::SITS) {
        const f32 t = one.does == Does::IS_AWAY ? FLIGHT : one.seconds;
        // It comes the same way back, with the head in front.
        pos += vec3f{one.away * ((2.0F * t) + (1.1F * t * t)), (1.9F * t) + (0.25F * t * t)};
        angle = angleOf(one.does == Does::COMES ? -one.away : one.away);
    }
    return {.position = pos, .rotation = glm::angleAxis(angle, vec3f{0, 0, 1})};
}

void Crows::leave(One& one, vec2f from) {
    const vec2f way = vec2f{one.perch} - from;
    const f32 angle = std::atan2(way.y, way.x) + rng_.rngf(-0.6F, 0.6F);
    one.away = {std::cos(angle), std::sin(angle)};
    one.does = Does::LEAVES;
    one.seconds = 0.0F;
    Audio::i().play("show.crow", {.pos = vec2f{one.perch}});
}

void Crows::scare() {
    for (One& one : all_) {
        if (one.does == Does::SITS) {
            leave(one, vec2f{one.perch} - vec2f{rng_.rngf(-1.0F, 1.0F), rng_.rngf(-1.0F, 1.0F)});
        }
    }
}

void Crows::step(f32 dt, vec2f player) {
    for (One& one : all_) {
        const f32 distance = glm::distance(vec2f{one.perch}, player);
        switch (one.does) {
            case Does::SITS:
                one.seconds -= dt;
                if (one.seconds <= 0.0F) {  // It looks around.
                    one.angle += rng_.rngf(-0.9F, 0.9F);
                    one.seconds = rng_.rngf(1.0F, 6.0F);
                }
                if (distance < CLOSE) {
                    leave(one, player);
                }
                break;
            case Does::LEAVES:
                one.seconds += dt;
                if (one.seconds >= FLIGHT) {
                    one.does = Does::IS_AWAY;
                    one.seconds = rng_.rngf(6.0F, 14.0F);
                }
                break;
            case Does::IS_AWAY:
                one.seconds -= dt;
                if (one.seconds <= 0.0F && distance > CLOSE * 1.7F) {
                    one.does = Does::COMES;
                    one.seconds = FLIGHT;
                }
                break;
            case Does::COMES:
                one.seconds -= dt;
                if (one.seconds <= 0.0F) {
                    one.does = Does::SITS;
                    one.angle = angleOf(-one.away);
                    one.seconds = rng_.rngf(1.0F, 6.0F);
                }
                break;
        }
        one.place.move(placeOf(one));
    }
}

void Crows::show(SceneView& view) const {
    for (const One& one : all_) {
        if (one.does == Does::IS_AWAY) {
            continue;
        }
        const bool is_up = std::fmod(one.seconds * FLAP, 2.0F) < 1.0F;
        const ModelHnd& flies = is_up ? up_ : down_;
        view.models.push_back({.model = one.does == Does::SITS ? sits_ : flies, .place = one.place, .occluder = OCCLUDER_NONE});
    }
}
}  // namespace showcase

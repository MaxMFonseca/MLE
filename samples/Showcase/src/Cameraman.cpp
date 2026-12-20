#include "Cameraman.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace showcase {
namespace {
constexpr f32 JOINS = 2.5F;    // Seconds at the end of a ride in which it goes over to the camera that follows
constexpr f32 SMOOTH = 0.07F;  // Seconds in which a flight makes half of its way
constexpr vec2f PITCH{-0.2F, 1.55F};
constexpr vec2f HEIGHT{0.4F, 60.0F};
constexpr vec2f FOV{8.0F, 100.0F};
}  // namespace

void Cameraman::step(f32 dt, vec3f focus, vec2f ahead, Params::Camera& params, const Heightfield* land) {
    const std::array numbers{params.pitch.get(),      params.distance.get(),   params.fov.get(),       params.follow.get(),
                             params.look_ahead.get(), params.shake_size.get(), params.shake_time.get()};
    if (numbers_ != numbers) {
        numbers_ = numbers;
        above_ = TopDownCamera{{.pitch = glm::radians(numbers[0]),
                                .distance = numbers[1],
                                .fov = glm::radians(numbers[2]),
                                .follow_half_life = numbers[3],
                                .look_ahead = numbers[4],
                                .shake_size = numbers[5],
                                .shake_time = numbers[6]}};
    }
    above_.follow(focus);
    above_.lookAhead(ahead);
    above_.update(dt, land);
    following_.move(above_.camera());
}

void Cameraman::begin(Kind kind, f32 glide) {
    from_ = shown_.now;
    kind_ = kind;
    glide_ = has_shown_ ? glide : 0.0F;
    glided_ = 0.0F;
}

void Cameraman::follow(f32 glide) {
    begin(Kind::FOLLOW, glide);
}

void Cameraman::ride(const Ride& ride, f32 glide, bool then_follows) {
    begin(Kind::RIDE, glide);
    ride_ = ride;
    second_ = 0.0F;
    then_follows_ = then_follows && !ride.loops;
}

void Cameraman::fly() {
    begin(Kind::FREE, 0.0F);
    const vec3f way = from_.turn * vec3f{0.0F, 1.0F, 0.0F};
    pos_ = from_.pos;
    angles_ = {std::atan2(-way.x, way.y), -std::asin(std::clamp(way.z, -1.0F, 1.0F))};
    fov_ = glm::degrees(from_.fov);
    smooth_ = from_;
}

Camera Cameraman::flying() const {
    return {.pos = pos_, .turn = glm::angleAxis(angles_.x, vec3f{0, 0, 1}) * glm::angleAxis(-angles_.y, vec3f{1, 0, 0}), .fov = glm::radians(fov_)};
}

void Cameraman::move(vec3f way, vec2f look, f32 zoom) {
    angles_ = {std::remainder(angles_.x + look.x, 2.0F * std::numbers::pi_v<f32>), std::clamp(angles_.y + look.y, PITCH.x, PITCH.y)};
    const vec2f forward{-std::sin(angles_.x), std::cos(angles_.x)};
    pos_ += vec3f{(forward * way.y) + (vec2f{forward.y, -forward.x} * way.x), way.z};
    pos_.z = std::clamp(pos_.z, HEIGHT.x, HEIGHT.y);
    fov_ = std::clamp(fov_ + zoom, FOV.x, FOV.y);
}

void Cameraman::update(f32 dt) {
    has_shown_ = true;
    Camera to = following_.now;
    if (kind_ == Kind::RIDE) {
        second_ += dt;
        const f32 left = ride_.seconds - second_;
        to = ride_.at(ride_.loops ? second_ : std::min(second_, ride_.seconds));
        if (then_follows_ && left < JOINS) {
            to = between(to, following_.now, easy(1.0F - (left / JOINS)));
        }
        if (then_follows_ && left <= 0.0F) {
            kind_ = Kind::FOLLOW;
        }
    } else if (kind_ == Kind::FREE) {
        smooth_ = between(smooth_, flying(), 1.0F - std::exp2(-dt / SMOOTH));
        to = smooth_;
    }
    glided_ += dt;
    if (glided_ < glide_) {
        shown_ = between(from_, to, easy(glided_ / glide_));
    } else if (kind_ == Kind::FOLLOW) {
        shown_ = following_;
    } else {
        shown_ = to;
    }
}
}  // namespace showcase

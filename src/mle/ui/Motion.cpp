#include "Motion.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "mle/math/Easing.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
namespace {
u32 mixed(u32 from, u32 to, f32 amount) {
    u32 color = 0;
    for (u32 shift = 0; shift < 32; shift += 8) {
        const auto a = as<f32>(from >> shift & 0xFFU);
        const auto b = as<f32>(to >> shift & 0xFFU);
        color |= as<u32>(std::lround(std::lerp(a, b, amount))) << shift;
    }
    return color;
}

const Change* find(const Spec& spec, Change::When when) {
    const auto it = std::ranges::find(spec.changes, when, &Change::when);
    return it != spec.changes.end() ? &*it : nullptr;
}
}  // namespace

void mix(Look& look, const Look& other, LookKeyFlags keys, f32 amount) {
    using enum LookKeyFlagBits;
    const auto color = [&](LookKeyFlagBits key, u32 Look::* value) { look.*value = keys.have(key) ? mixed(look.*value, other.*value, amount) : look.*value; };
    const auto number = [&](LookKeyFlagBits key, f32& value, f32 to) { value = keys.have(key) ? std::lerp(value, to, amount) : value; };
    for (usize i = 0; keys.have(BACKGROUND) && i < look.background.size(); ++i) {
        look.background[i] = mixed(look.background[i], other.background[i], amount);
    }
    color(COLOR, &Look::color);
    color(TINT, &Look::tint);
    color(BORDER_COLOR, &Look::border_color);
    color(OUTLINE_COLOR, &Look::outline_color);
    number(BORDER, look.border, other.border);
    number(RADIUS, look.radius, other.radius);
    number(SHADOW, look.shadow, other.shadow);
    number(OUTLINE, look.outline, other.outline);
    number(OPACITY, look.opacity, other.opacity);
    number(SCALE, look.scale, other.scale);
    number(X, look.shift.x, other.shift.x);
    number(Y, look.shift.y, other.shift.y);
    number(FILLED, look.filled, other.filled);
}

bool Motion::isNeededFor(const Spec& spec) {
    using enum Change::When;
    return spec.transition > 0.0F || spec.glide > 0.0F || spec.typed > 0.0F ||
           std::ranges::any_of(spec.changes, [](const Change& change) { return change.when == ENTER || change.when == FLASH || change.when == LOOP; });
}

Look Motion::step(const Spec& spec, const Look& look, vec2f place, bool is_leaving, f32 dt) {
    using enum Change::When;
    const Change* const enter = find(spec, ENTER);
    const Change* const exit = find(spec, EXIT);
    const Change* const flash = find(spec, FLASH);
    const Change* const loop = find(spec, LOOP);
    is_moving_ = false;
    if (!std::exchange(has_begun_, true)) {
        goal_ = from_ = now_ = look;
        place_goal_ = place_from_ = place_ = place;
        flash_on_ = flash != nullptr && !was_seen_ ? flash->on : 0;  // Which is never 0.
    }
    if (flash != nullptr && flash->on != std::exchange(flash_on_, flash->on)) {
        flashed_ = 0.0F;
    }

    Look now = look;
    follow(spec, now, dt);
    if (is_leaving && exit != nullptr) {
        const f32 part = advance(left_, exit->time, dt);
        has_left_ = part >= 1.0F;
        mix(now, exit->look, exit->look.given, part);
    } else {
        glide(spec, place, dt);
    }
    is_entering_ = false;
    if (enter != nullptr) {
        const f32 part = advance(entered_, enter->time, dt);
        is_entering_ = part < 1.0F;
        mix(now, enter->look, enter->look.given, 1.0F - part);
    }
    if (flash != nullptr) {
        mix(now, flash->look, flash->look.given, 1.0F - advance(flashed_, flash->time, dt));
    }
    if (loop != nullptr && loop->time > 0.0F) {
        swayed_ = std::fmod(swayed_ + dt, 2.0F * loop->time);
        mix(now, loop->look, loop->look.given, 0.5F - 0.5F * std::cos(std::numbers::pi_v<f32> * swayed_ / loop->time));
    }
    type(spec, dt);
    return now;
}

f32 Motion::advance(f32& seconds, f32 all, f32 dt) {
    if (seconds == OVER) {
        return 1.0F;
    }
    seconds += dt;
    if (seconds >= all) {
        seconds = OVER;
        return 1.0F;
    }
    is_moving_ = true;
    return ease::outQuad(seconds / all);
}

/// `transition`: from what was seen at the last change to what is right now
void Motion::follow(const Spec& spec, Look& look, f32 dt) {
    // A color that comes from the parent has its movement already.
    const bool had_color = goal_.given.have(LookKeyFlagBits::COLOR);
    const bool has_color = look.given.have(LookKeyFlagBits::COLOR);
    Look same = look;
    same.given = goal_.given;
    same.color = has_color || had_color ? look.color : goal_.color;
    if (same != goal_ || has_color != had_color) {
        from_ = now_;
        changed_ = 0.0F;
    }
    goal_ = look;
    const f32 part = advance(changed_, spec.transition, dt);
    if (part < 1.0F) {
        LookKeyFlags keys{max<u16>()};
        keys.set(LookKeyFlagBits::COLOR, has_color || from_.given.have(LookKeyFlagBits::COLOR));
        now_ = from_;
        now_.color = keys.have(LookKeyFlagBits::COLOR) ? from_.color : look.color;
        mix(now_, look, keys, part);
        now_.given = look.given;
        look = now_;
        now_.given.set(LookKeyFlagBits::COLOR, keys.have(LookKeyFlagBits::COLOR));
    } else {
        now_ = look;
    }
}

void Motion::glide(const Spec& spec, vec2f place, f32 dt) {
    if (place != place_goal_) {
        place_goal_ = place;
        place_from_ = place_;
        moved_ = 0.0F;
    }
    place_ = glm::mix(place_from_, place_goal_, advance(moved_, spec.glide, dt));
}

void Motion::type(const Spec& spec, f32 dt) {
    const auto all = as<u32>(spec.letters.size());
    if (spec.typed <= 0.0F) {
        letters_ = all;
        return;
    }
    const bool was_over = typed_ == OVER;
    typed_ += dt;
    // The frame around the name of a key counts nothing.
    const auto counts = [](const Letter& letter) { return letter.kind == Letter::Kind::LETTER || letter.kind == Letter::Kind::IMAGE; };
    constexpr f64 TOLERANCE = 0.001;  // So that a letter comes at the same time, however the seconds were added up
    auto left = as<f64>(typed_) * spec.typed + TOLERANCE;
    letters_ = 0;
    while (letters_ < all && (left >= 1.0 || !counts(spec.letters[letters_]))) {
        left -= counts(spec.letters[letters_]) ? 1.0 : 0.0;
        ++letters_;
    }
    if (letters_ < all) {
        is_moving_ = true;
    } else {
        typed_ = OVER;
        has_typed_ = has_typed_ || !was_over;
    }
}
}  // namespace mle::ui

#include "Effects.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

#include "mle/assets/Assets.h"
#include "mle/core/CVar.h"
#include "mle/lua/Lua.h"
#include "mle/lua/TableReader.h"
#include "mle/scene/Scene.h"

namespace mle {
namespace {
CVar<u32> most_setting_{"gfx.particles", 4096, "The most particles at a time", {.saved = true, .min = 16, .max = 32768}};

vec3f normalOr(vec3f v, vec3f other) {
    const f32 length = glm::length(v);
    return length > 1e-6F && std::isfinite(length) ? v / length : other;
}

/// Somewhere in a cone around `dir`, everywhere as likely
vec3f inCone(RNG& rng, vec3f dir, f32 degrees) {
    const f32 z = 1.0F - (rng.rngf() * (1.0F - std::cos(glm::radians(degrees))));
    const f32 turn = rng.rngf(0.0F, 2.0F * std::numbers::pi_v<f32>);
    const f32 side = std::sqrt(std::max(1.0F - (z * z), 0.0F));
    const vec3f x = glm::normalize(glm::cross(dir, std::abs(dir.z) < 0.9F ? vec3f{0, 0, 1} : vec3f{1, 0, 0}));
    return (x * (side * std::cos(turn))) + (glm::cross(dir, x) * (side * std::sin(turn))) + (dir * z);
}

/// Takes the whole ones out of a sum that grows.
u32 wholeOf(f32& rest) {
    constexpr f32 MOST = 4096.0F;  // Something has jumped very far.
    if (!(rest < MOST)) {
        rest = std::isnan(rest) ? 0.0F : MOST;
    }
    const f32 whole = std::max(std::floor(rest + 1e-4F), 0.0F);
    rest -= whole;
    return as<u32>(whole);
}
f32 strengthOf(f32 wish) {
    return wish > 0.0F ? std::min(wish, 1.0F) : 0.0F;  // Not a number is 0 too.
}
}  // namespace

Particle::Moment Particle::at(f32 seconds) const {
    const vec3f up{0.0F, 0.0F, part->gravity * size};
    const f64 t = seconds;
    const f64 k = part->drag;
    if (k * t < 1e-6) {
        return {.pos = pos + (vel * seconds) + (up * (0.5F * seconds * seconds)), .vel = vel + (up * seconds)};
    }
    // The air takes speed until gravity gives as much back. In f64, because with little air both parts are nearly the same.
    const f64 way = -std::expm1(-k * t) / k;
    const auto left = as<f32>(std::exp(-k * t));
    return {.pos = pos + (vel * as<f32>(way)) + (up * as<f32>((t - way) / k)), .vel = (vel * left) + (up * as<f32>(way))};
}

Effects::Effects(Lua& lua) :
    lua_(&lua),
    most_(most_setting_.get()) {
}

Effects::Look Effects::read(const std::string& name) {
    const auto table_r = lua_->require("effects/" + name);
    if (!table_r) {
        return nullptr;
    }
    auto look = lua::read<EffectLook>(*table_r, name);
    return look ? std::make_shared<const EffectLook>(std::move(*look)) : nullptr;
}

Effects::Look Effects::find(std::string_view name) {
    const auto known = looks_.find(name);
    if (known != looks_.end()) {
        return known->second;
    }
    const auto& ret = looks_.emplace(std::string{name}, read(std::string{name})).first->second;
    if (ret) {
        all_looks_.push_back(ret);
    }
    return ret;
}

void Effects::load(const std::vector<std::string>& names) {
    std::ranges::for_each(names, [this](const std::string& name) { std::ignore = find(name); });
}

AssetGroup Effects::assets() const {
    std::vector<std::string> pictures;
    for (const auto& [name, look] : looks_) {
        for (const EffectPart& part : look ? std::span{look->parts} : std::span<const EffectPart>{}) {
            if (part.image) {
                pictures.push_back(part.image->text);
            }
        }
    }
    return pictures.empty() ? AssetGroup{} : Assets::i().group(pictures);
}

void Effects::reload(const std::vector<std::string>& files) {
    for (auto& [name, look] : looks_) {
        if (std::ranges::contains(files, fmt::format("effects/{}.lua", name))) {
            if (auto changed = read(name)) {
                all_looks_.push_back(changed);
                look = std::move(changed);
            }
        }
    }
    for (Running& one : running_) {  // Those that go on take the new look, so somebody who changes a torch sees it.
        if (const auto now = std::ranges::find_if(looks_, [&](const auto& known) { return known.first == one.name; });
            now != looks_.end() && now->second && now->second != one.look) {
            one.look = now->second;
            one.rests.assign(one.look->parts.size() * 3, 0.0F);
        }
    }
}

std::shared_ptr<EffectHnd::Wish> Effects::begin(std::string_view name, const EffectCI& ci, bool is_once) {
    auto look = find(name);
    if (!look) {
        return nullptr;
    }
    auto wish = std::make_shared<EffectHnd::Wish>(EffectHnd::Wish{.pos = ci.pos, .dir = ci.dir});
    const usize parts = look->parts.size();
    running_.push_back({.name = std::string{name},
                        .look = std::move(look),
                        .wish = wish,
                        .pos = ci.pos,
                        .color = vec3f{ci.color.toLinear()},
                        .size = ci.size,
                        .is_once = is_once,
                        .rng = RNG{ci.seed != 0 ? ci.seed : (as<u64>(seeds_.next()) << 32U) | seeds_.next()},
                        .rests = std::vector<f32>(parts * 3, 0.0F)});
    return wish;
}

void Effects::play(std::string_view name, const EffectCI& ci) {
    std::ignore = begin(name, ci, true);
}

EffectHnd Effects::start(std::string_view name, const EffectCI& ci) {
    return EffectHnd{begin(name, ci, false)};
}

void Effects::clear() {
    running_.clear();
    alive_.clear();
    counts_.clear();
    lights_.clear();
}

f32 Effects::share(const Running& one) const {
    u32 count = 0;
    for (const auto& [importance, so_many] : counts_) {
        count += importance >= one.look->importance ? so_many : 0;
    }
    return std::clamp((1.0F - (as<f32>(count) / as<f32>(most_))) * 2.0F * one.look->importance, 0.0F, 1.0F);
}

bool Effects::bear(Running& one, const EffectPart& part, vec3f pos, f32 ago) {
    const f32 importance = one.look->importance;
    if (alive_.size() >= most_) {
        if (std::ranges::none_of(counts_, [&](const auto& count) { return count.first < importance && count.second > 0; })) {
            return false;
        }
        // From somewhere in the middle on, so not always the same ones go
        const auto from = alive_.begin() + as<isize>(one.rng.rngu(0, alive_.size() - 1));
        const auto less = [&](const Particle& other) { return other.importance < importance; };
        auto place = std::find_if(from, alive_.end(), less);
        place = place != alive_.end() ? place : std::find_if(alive_.begin(), from, less);
        --std::ranges::find(counts_, place->importance, &std::pair<f32, u32>::first)->second;
        *place = alive_.back();
        alive_.pop_back();
    }
    if (const auto count = std::ranges::find(counts_, importance, &std::pair<f32, u32>::first); count != counts_.end()) {
        ++count->second;
    } else {
        counts_.emplace_back(importance, 1);
    }
    RNG& rng = one.rng;
    const vec3f dir = normalOr(one.wish->dir, {0, 0, 1});
    const vec3f off = part.radius > 0.0F ? inCone(rng, dir, 180.0F) * (part.radius * std::cbrt(rng.rngf())) : vec3f{0.0F};
    const f32 speed = rng.rngf(part.speed.x, part.speed.y);
    alive_.push_back({.pos = pos + (off * one.size),
                      .vel = inCone(rng, dir, part.cone) * (speed * one.size),
                      .age = ago,
                      .life = rng.rngf(part.life.x, part.life.y),
                      .size = one.size,
                      .turn = glm::radians(rng.rngf(part.turn.x, part.turn.y)),
                      .spin = glm::radians(rng.rngf(part.spin.x, part.spin.y)),
                      .importance = one.look->importance,
                      .color = one.color,
                      .part = &part});
    return true;
}

void Effects::emit(Running& one, f32 dt) {
    const bool is_first = one.seconds == 0.0F;
    const vec3f from = one.pos;
    const vec3f to = one.wish->pos;
    if (!std::isfinite(to.x + to.y + to.z)) {
        return;
    }
    const f32 strength = strengthOf(one.wish->strength);
    const f32 goes_on = one.is_once ? std::clamp(one.look->lasts - one.seconds, 0.0F, dt) : dt;
    for (usize i = 0; i < one.look->parts.size(); ++i) {
        const EffectPart& part = one.look->parts[i];
        const std::span rest{&one.rests[i * 3], 3};
        const f32 share = this->share(one);
        const auto thin = [&] {
            rest[2] += share;
            return wholeOf(rest[2]) > 0;
        };
        if (is_first && part.burst > 0) {
            const u32 count = std::max(as<u32>(std::round(as<f32>(part.burst) * share)), 1U);
            for (u32 k = 0; k < count && bear(one, part, to, 0.0F); ++k) {
            }
        }
        if (const f32 rate = part.per_second * strength; rate > 0.0F && goes_on > 0.0F) {
            const f32 before = rest[0];
            rest[0] += rate * goes_on;
            const u32 count = wholeOf(rest[0]);
            for (u32 k = 1; k <= count; ++k) {
                const f32 when = std::clamp((as<f32>(k) - before) / rate, 0.0F, dt);
                if (thin() && !bear(one, part, glm::mix(from, to, when / dt), dt - when)) {
                    break;
                }
            }
        }
        if (const f32 way = glm::distance(from, to); part.per_meter > 0.0F && way > 0.0F) {
            const f32 before = rest[1];
            rest[1] += way * part.per_meter * strength;
            const u32 count = std::min(wholeOf(rest[1]), 1024U);
            for (u32 k = 1; k <= count; ++k) {
                const f32 at = std::clamp((as<f32>(k) - before) / (way * part.per_meter * strength), 0.0F, 1.0F);
                if (thin() && !bear(one, part, glm::mix(from, to, at), (1.0F - at) * dt)) {
                    break;
                }
            }
        }
    }
    one.pos = to;
}

GlowingLight Effects::lightOf(const Running& one) const {
    const auto& light = one.look->light;
    if (!light) {
        return {.center = one.pos};
    }
    const f32 left = std::max(1.0F - (one.since_end / light->fades), 0.0F);
    const f32 size = light->size * one.size;
    // A white card shows a part of 1 / pi of what this gives, and `power` is what it shows.
    const f32 power = std::numbers::pi_v<f32> * light->power * one.size * one.size * left * left * strengthOf(one.wish->strength);
    return {.center = one.pos, .half_width = size, .half_height = size, .intensity = vec3f{light->color.toLinear()} * one.color * power};
}

void Effects::step(f32 dt) {
    dt_ = dt;
    if (!(dt > 0.0F)) {
        return;
    }
    most_ = most_setting_.get();
    // Whoever dies in this step is still seen in the pictures before.
    std::erase_if(alive_, [](const Particle& one) { return one.age >= one.life; });
    std::ranges::for_each(counts_, [](auto& count) { count.second = 0; });
    for (Particle& one : alive_) {
        one.age += dt;
        ++std::ranges::find(counts_, one.importance, &std::pair<f32, u32>::first)->second;
    }
    lights_.clear();
    std::erase_if(running_, [&](Running& one) {
        const bool is_over = one.wish->ended || (one.is_once && one.seconds > 0.0F && one.seconds >= one.look->lasts);
        if (!is_over) {
            emit(one, dt);
        }
        // Like particles, light begins at the end of its first step. That of a burst fades from then on.
        GlowingLight light = lightOf(one);
        if (one.seconds == 0.0F) {
            one.light = light;
            one.light.now.intensity = vec3f{0.0F};
        }
        one.light.move(light);
        const bool is_bright = one.light.before.intensity != vec3f{0.0F} || light.intensity != vec3f{0.0F};
        if (is_bright) {
            lights_.push_back(one.light);
        }
        one.seconds += dt;
        one.since_end += one.wish->ended || (one.is_once && one.seconds > one.look->lasts) ? dt : 0.0F;
        return is_over && !is_bright;
    });
    if (all_looks_.size() > looks_.size()) {  // After files have changed
        std::erase_if(all_looks_, [&](const Look& look) {
            const auto is_part = [&](const Particle& one) {
                return std::ranges::any_of(look->parts, [&](const EffectPart& part) { return &part == one.part; });
            };
            return std::ranges::none_of(looks_, [&](const auto& known) { return known.second == look; }) && std::ranges::none_of(alive_, is_part);
        });
    }
}

void Effects::draw(SceneView& view) const {
    view.particles.alive.assign(alive_.begin(), alive_.end());
    view.particles.looks.assign(all_looks_.begin(), all_looks_.end());
    view.particles.dt = dt_;
    view.glows.assign(lights_.begin(), lights_.end());
}
}  // namespace mle

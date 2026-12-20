#include "Villagers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "Clock.h"
#include "Lantern.h"
#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 PI = std::numbers::pi_v<f32>;
constexpr f32 RADIUS = 0.3F;
constexpr f32 PACE = 1.35F;        // Meters per second
constexpr f32 FEET = 1.4F;         // The same, of the clip
constexpr f32 TALK = 0.62F;        // Meters from the middle of those who stand together
constexpr f32 SWIMS = -0.75F;      // Meters. Nobody sinks deeper.
constexpr f32 WET = 0.12F;         // Nobody wants to walk on land as low as this,
constexpr f32 STEEP = 0.57F;       // or where a normal points up less than this.
constexpr f32 EVERYWHERE = 31.0F;  // Meters from the middle to the end of the land
constexpr f32 CELL = 0.5F;         // Of the map for their ways, in meters
constexpr u32 EFFORT = 20'000;     // Cells. A way around everything can be long.
constexpr i32 SHADOWS = 4;         // So many lanterns throw some.

/// Characters look to -y when they are not turned.
f32 angleOf(vec2f way) {
    return std::atan2(way.x, -way.y);
}
}  // namespace

Villagers::Villagers(const Place& place) :
    spots_(place.spots),
    obstacles_(place.obstacles()),
    walls_(place.walls()),
    solid_(place.paths({0.0F, 0.0F}, vec2f{2.0F * EVERYWHERE})),
    trunks_(vec2i{glm::floor(vec2f{-EVERYWHERE} / CELL)}, vec2i{glm::ceil(vec2f{2.0F * EVERYWHERE} / CELL)}, CELL),
    paths_(solid_),
    models_{Assets::i().model("characters/villager_a.glb"), Assets::i().model("characters/villager_b.glb")},
    lantern_(Assets::i().model("graveyard/lantern.glb")),
    stand_{Assets::i().clip("characters/villager_clips.glb#stand"), Assets::i().clip("characters/villager_clips.glb#stand_lantern")},
    walk_{Assets::i().clip("characters/villager_clips.glb#walk"), Assets::i().clip("characters/villager_clips.glb#walk_lantern")} {
}

std::vector<std::string> Villagers::assets() const {
    std::vector<std::string> ret{std::string{lantern_.name()}};
    for (const auto& clips : {stand_, walk_}) {
        for (const ClipHnd& clip : clips) {
            ret.emplace_back(clip.name());
        }
    }
    for (const ModelHnd& model : models_) {
        ret.emplace_back(model.name());
    }
    return ret;
}

usize Villagers::outside() const {
    return as<usize>(std::ranges::count_if(all_, [](const One& one) { return one.does != Does::INSIDE; }));
}

void Villagers::blockCell(vec2i cell, const Land& land) {
    const vec2f middle = paths_.middle(cell);
    paths_.block(cell, solid_.isBlocked(cell) || trunks_.isBlocked(cell) || land.field().height(middle) < WET || land.field().normal(middle).z < STEEP);
}

void Villagers::blockCells(const Land& land, const Rectf& area) {
    const vec2i from = paths_.cellAt(area.pos());
    const vec2i to = paths_.cellAt(area.max());
    for (i32 y = from.y; y <= to.y; ++y) {
        for (i32 x = from.x; x <= to.x; ++x) {
            blockCell({x, y}, land);
        }
    }
}

void Villagers::resize(usize count, const Houses& houses) {
    if (houses.homes() == 0) {
        return;
    }
    // Clothes of people who have to work, and nothing that shines.
    static constexpr std::array<std::string_view, 8> CLOTHES{"#b5533c", "#4f7ea8", "#6f8f4a", "#c99a3f", "#8a5a83", "#4d8f86", "#a8693c", "#7a7f94"};
    all_.resize(std::min(all_.size(), count));
    while (all_.size() < count) {
        const usize i = all_.size();
        One one{.home = i % houses.homes(),
                .model = models_[i % models_.size()],
                .color = Color{CLOTHES[(i * 3) % CLOTHES.size()]},
                .pace = rng_.rngf(0.85F, 1.15F),
                .leaves = rng_.rngf(6.3F, 7.5F),
                .returns = rng_.rngf(17.9F, 19.2F)};
        one.pos = houses.inside(one.home);
        all_.push_back(one);
    }
}

void Villagers::begin(One& one, Does does) {
    one.does = does;
    one.since = 0.0F;
    one.stuck = 0.0F;
    one.looks = one.looks && does != Does::ENTERS && does != Does::INSIDE;
}

void Villagers::goOut(One& one, bool is_out) {
    if (is_out != one.is_out) {
        one.is_out = is_out;
        one.has_shadow = is_out && std::ranges::count_if(all_, &One::has_shadow) < SHADOWS;
    }
}

void Villagers::chooseGoal(One& one, bool goes_home, const Land& land, const Houses& houses) {
    one.goes_home = goes_home;
    one.looks = true;
    if (goes_home || spots_.empty()) {
        one.goal = houses.door(one.home);
        one.faces = houses.inside(one.home);
        return;
    }
    // Where somebody already is, or goes to, it is more fun, but only for three of them.
    std::vector<f32> weights(spots_.size(), 1.0F);
    std::vector<usize> guests(spots_.size());
    for (const One& other : all_) {
        for (usize i = 0; i < spots_.size(); ++i) {
            guests[i] += &other != &one && other.does != Does::INSIDE && glm::distance(other.goal, spots_[i]) < 2.0F * TALK ? 1 : 0;
        }
    }
    f32 sum = 0.0F;
    for (usize i = 0; i < spots_.size(); ++i) {
        const bool was_there = glm::distance(one.pos, spots_[i]) < 2.0F;
        const bool is_wet = land.field().height(spots_[i]) < WET;
        weights[i] = guests[i] >= 3 || was_there || is_wet ? 0.0F : 1.0F + (2.0F * as<f32>(guests[i]));
        sum += weights[i];
    }
    f32 rest = rng_.rngf(0.0F, std::max(sum, 0.001F));
    usize spot = 0;
    while (spot + 1 < spots_.size() && (rest -= weights[spot]) >= 0.0F) {
        ++spot;
    }
    // Around the middle, a third of a turn from one to the next
    const f32 angle = (as<f32>(guests[spot]) * 2.0F * PI / 3.0F) + (as<f32>(spot) * 1.7F);
    one.goal = spots_[spot] + (TALK * vec2f{std::cos(angle), std::sin(angle)});
    one.faces = spots_[spot];
}

std::optional<vec2f> Villagers::shore(vec2f pos) const {
    const vec2i cell = paths_.cellAt(pos);
    std::optional<vec2f> ret;
    f32 best = std::numeric_limits<f32>::infinity();
    constexpr i32 FAR = 40;
    for (i32 y = -FAR; y <= FAR; ++y) {
        for (i32 x = -FAR; x <= FAR; ++x) {
            const vec2f middle = paths_.middle(cell + vec2i{x, y});
            if (const f32 distance = glm::distance(middle, pos); distance < best && !paths_.isBlocked(cell + vec2i{x, y})) {
                best = distance;
                ret = middle;
            }
        }
    }
    return ret;
}

void Villagers::lookForWay(One& one, const Land& land) {
    one.looks = false;
    one.corner = 0;
    const vec2i here = paths_.cellAt(one.pos);
    if (land.field().height(one.pos) < WET && paths_.isBlocked(here)) {
        // The sea is where he stood. First of all he gets out of it, and then he looks again.
        if (const auto dry = shore(one.pos)) {
            one.way = {*dry};
            one.goal = *dry;
            begin(one, Does::WALKS);
            return;
        }
    }
    if (paths_.find(one.pos, one.goal, RADIUS, one.way, EFFORT) && glm::distance(one.way.back(), one.goal) < 1.0F) {
        if (one.does != Does::WALKS) {
            begin(one, Does::WALKS);
        }
    } else {
        begin(one, Does::WAITS);
    }
}

void Villagers::turnTo(f32 dt, One& one, vec2f way) {
    if (glm::length(way) > 0.01F) {
        one.angle += std::clamp(std::remainder(angleOf(way) - one.angle, 2.0F * PI), -6.0F * dt, 6.0F * dt);
    }
}

bool Villagers::walk(f32 dt, One& one) {
    vec2f way = one.way[one.corner] - one.pos;
    while (glm::length(way) < 0.3F && one.corner + 1 < one.way.size()) {
        way = one.way[++one.corner] - one.pos;
    }
    const f32 length = glm::length(way);
    if (length < 0.08F) {
        return true;
    }
    const f32 speed = PACE * one.pace;
    one.move = way * std::min(speed * dt / length, 1.0F);
    turnTo(dt, one, way);
    one.anim.play(walk_[hasLanterns()], {.fade = 0.2F, .speed = speed / FEET});
    // Somebody stands there already.
    return one.corner + 1 == one.way.size() && length < 0.6F && one.stuck > 0.7F;
}

void Villagers::stepOne(f32 dt, f32 hour, One& one, const Land& land, const Houses& houses) {
    one.since += dt;
    one.move = {};
    const bool is_late = !isBetween(hour, one.leaves, one.returns);
    const bool is_out = one.does != Does::INSIDE && one.does != Does::LEAVES && one.does != Does::ENTERS;
    if (is_out && is_late != one.goes_home) {
        chooseGoal(one, is_late, land, houses);
    }
    switch (one.does) {
        case Does::INSIDE:
            if (!is_late) {
                begin(one, Does::LEAVES);
            }
            break;
        case Does::LEAVES:
        case Does::ENTERS: {
            const bool leaves = one.does == Does::LEAVES;
            const vec2f in = houses.inside(one.home);
            const vec2f out = houses.door(one.home);
            const f32 part = std::min(one.since * PACE / std::max(glm::distance(in, out), 0.1F), 1.0F);
            one.pos = glm::mix(leaves ? in : out, leaves ? out : in, part);
            turnTo(dt * 2.0F, one, leaves ? out - in : in - out);
            one.anim.play(walk_[hasLanterns()], {.fade = 0.2F, .speed = PACE / FEET});
            if (part >= 1.0F) {
                begin(one, leaves ? Does::STANDS : Does::INSIDE);
                one.until = 0.0F;
                one.goes_home = false;
            }
            break;
        }
        case Does::STANDS:
            turnTo(dt, one, one.faces - one.pos);
            one.anim.play(stand_[hasLanterns()], {.fade = 0.3F});
            if (one.since > one.until && !one.looks) {
                chooseGoal(one, is_late, land, houses);
            }
            break;
        case Does::WALKS:
            if (walk(dt, one)) {
                const bool is_there = glm::distance(one.pos, one.goal) < 0.8F;
                const bool is_home = one.goes_home && glm::distance(one.pos, houses.door(one.home)) < 0.8F;
                begin(one, is_home ? Does::ENTERS : Does::STANDS);
                one.until = is_there && land.field().height(one.pos) > WET && !one.goes_home ? rng_.rngf(5.0F, 16.0F) : 0.0F;
            } else if (one.stuck > 1.2F) {
                one.stuck = 0.0F;
                one.looks = true;
            }
            break;
        case Does::WAITS:
            // He looks over the water.
            turnTo(dt, one, one.goal - one.pos);
            one.anim.play(stand_[hasLanterns()], {.fade = 0.3F});
            if (one.since > 1.0F && !one.looks) {
                chooseGoal(one, is_late, land, houses);
            }
            break;
    }
}

void Villagers::push(const CircleBody& player, const Woods& woods) {
    bodies_.clear();
    // Bit 1 is one of them, and bit 2 all that they cannot push away.
    for (const One& one : all_) {
        const bool is_solid = one.does == Does::WALKS || one.does == Does::STANDS || one.does == Does::WAITS;
        bodies_.push_back({.id = bodies_.size(),
                           .pos = one.pos,
                           .move = one.move,
                           .radius = RADIUS,
                           .weight = one.does == Does::WALKS ? 1.0F : 4.0F,
                           .layers = is_solid ? 1U : 0U,
                           .stops_at = is_solid ? 3U : 0U});
    }
    const auto add_firm = [this](CircleBody body) {
        body.id = bodies_.size();
        body.move = {};
        body.weight = std::numeric_limits<f32>::infinity();
        body.layers = 2;
        body.stops_at = 1;
        bodies_.push_back(body);
    };
    std::vector<CircleBody> firm = obstacles_;
    woods.addTrunks(firm);
    std::ranges::for_each(firm, add_firm);
    add_firm(player);
    separate(bodies_, walls_);
}

void Villagers::step(f32 dt, f32 hour, const Land& land, const Woods& woods, Houses& houses, const CircleBody& player, Params::Village& params) {
    for (const Woods::Turn& turn : woods.turns()) {
        trunks_.block(trunks_.cellAt(turn.pos), turn.stands);
    }
    if (!has_begun_) {
        blockCells(land, land.area());
    } else {
        for (const Woods::Turn& turn : woods.turns()) {
            blockCell(paths_.cellAt(turn.pos), land);
        }
        if (const auto& changed = land.changed()) {
            blockCells(land, *changed);
            for (One& one : all_) {
                one.looks = one.looks || one.does == Does::WALKS;
            }
        }
    }
    resize(params.people.get(), houses);
    if (!has_begun_) {
        for (One& one : all_) {
            if (isBetween(hour, one.leaves, one.returns)) {  // He is out since the morning.
                chooseGoal(one, false, land, houses);
                one.pos = one.goal;
                one.looks = false;
                one.until = rng_.rngf(1.0F, 12.0F);
                one.angle = angleOf(one.faces - one.pos);
                begin(one, Does::STANDS);
            }
        }
    }
    for (One& one : all_) {
        stepOne(dt, hour, one, land, houses);
    }
    // One of them in each step, so a change of the land costs no picture.
    for (usize i = 0; i < all_.size(); ++i) {
        if (One& one = all_[(turn_ + i) % all_.size()]; one.looks) {
            lookForWay(one, land);
            turn_ += i + 1;
            break;
        }
    }

    push(player, woods);
    std::vector<usize> at_home(houses.homes());
    for (usize i = 0; i < all_.size(); ++i) {
        One& one = all_[i];
        if (one.does == Does::WALKS) {
            const f32 wanted = glm::length(one.move);
            one.stuck = glm::distance(bodies_[i].pos, one.pos) < 0.4F * wanted ? one.stuck + dt : std::max(one.stuck - dt, 0.0F);
        }
        one.pos = bodies_[i].pos;
        const f32 up = one.does == Does::LEAVES || one.does == Does::ENTERS ? houses.stairs(one.home, one.pos) : 0.0F;
        const cook::Transform now{.position = {one.pos, std::max(land.field().height(one.pos), SWIMS) + up},
                                  .rotation = glm::angleAxis(one.angle, vec3f{0, 0, 1})};
        if (one.does == Does::INSIDE || !has_begun_ || (one.does == Does::LEAVES && one.since <= dt)) {
            one.place = now;  // He was never anywhere else.
        } else {
            one.place.move(now);
        }
        one.anim.advance(dt);
        goOut(one, one.does != Does::INSIDE);
        at_home[one.home] += one.does == Does::INSIDE ? 1 : 0;
    }
    for (usize i = 0; i < at_home.size(); ++i) {
        houses.setPeople(i, at_home[i]);
    }
    const f32 goal = isBetween(hour, 17.9F, 6.4F) ? 1.0F : 0.0F;
    lantern_light_ = has_begun_ ? std::clamp(goal, lantern_light_ - dt, lantern_light_ + dt) : goal;
    has_begun_ = true;
}

void Villagers::show(SceneView& view) const {
    for (const One& one : all_) {
        if (one.does == Does::INSIDE) {
            continue;
        }
        view.models.push_back({.model = one.model, .place = one.place, .anim = one.anim, .occluder = OCCLUDER_NORMAL});
        view.models.back().colors[0] = one.color;
        if (lantern_light_ > 0.0F) {
            holdLantern(view, lantern_, {.power = 2.2F * lantern_light_, .reach = 9.0F, .shadow = one.has_shadow});
        }
    }
}
}  // namespace showcase

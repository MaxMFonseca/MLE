#include "Woods.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 HALF = 29.0F;     // Meters from the middle to where nothing grows any more
constexpr f32 TRUNK = 0.28F;    // Radius
constexpr f32 CROWN = 0.9F;     // Radius. No tree hangs over a way.
constexpr f32 ROOTS = 1.1F;     // Radius
constexpr f32 CLEARING = 6.5F;  // Meters from one wood to the next

/// From 0 to 1, and about the same for places that are close to each other
f32 noise(vec2f pos) {
    const auto wave = [&](f32 x, f32 y, f32 shift) { return std::sin((pos.x * x) + (pos.y * y) + shift); };
    constexpr f32 ONCE = 2.0F * std::numbers::pi_v<f32> / CLEARING;
    const f32 sum = wave(ONCE, ONCE * 0.3F, 0.4F) + wave(-ONCE * 0.45F, ONCE * 0.8F, 2.0F) + wave(ONCE * 0.55F, -ONCE * 0.6F, 4.1F);
    return 0.5F + (sum / 6.0F);
}
}  // namespace

Woods::Woods(const Place& place) {
    const auto all = [](std::initializer_list<std::string_view> names) {
        std::vector<ModelHnd> ret;
        for (const auto name : names) {
            ret.push_back(Assets::i().model(fmt::format("island/{}.glb", name)));
        }
        return ret;
    };
    sow(place, Kind::TREE, all({"tree_A", "tree_B", "tree_A"}), 1.35F);
    sow(place, Kind::BUSH, all({"bush"}), 3.1F);
    sow(place, Kind::GRASS, all({"grass_1", "grass_2"}), 1.5F);
    sow(place, Kind::FLOWER, all({"flowers_red", "flowers_white", "flowers_yellow"}), 2.3F);
}

void Woods::sow(const Place& place, Kind kind, std::span<const ModelHnd> models, f32 distance) {
    const auto first = as<std::ptrdiff_t>(sites_.size());
    const bool is_large = kind == Kind::TREE || kind == Kind::BUSH;
    const auto is_free = [&](vec2f pos) {
        const f32 needs = is_large ? CROWN : 0.25F;
        const f32 way = place.hills.way_width / 2.0F;
        return std::ranges::none_of(place.hills.ways,
                                    [&](const vec4f& one) {
                                        const vec2f from{one.x, one.y};
                                        const vec2f along = vec2f{one.z, one.w} - from;
                                        const f32 part = std::clamp(glm::dot(pos - from, along) / std::max(glm::dot(along, along), 1e-6F), 0.0F, 1.0F);
                                        return glm::distance(pos, from + (along * part)) < way + needs;
                                    }) &&
               std::ranges::none_of(place.things,
                                    [&](const Place::Thing& one) {
                                        const f32 reach = std::max({one.plot, one.radius, one.wall / 2.0F});
                                        return reach > 0.0F && glm::distance(pos, one.pos()) < reach + needs;
                                    }) &&
               std::ranges::none_of(place.spots, [&](vec2f one) { return glm::distance(pos, one) < 1.2F + needs; });
    };
    const u32 count = as<u32>(std::ceil(2.0F * HALF / distance));
    for (u32 y = 0; y < count; ++y) {
        for (u32 x = 0; x < count; ++x) {
            const vec2f pos = vec2f{-HALF} + (distance * vec2f{as<f32>(x) + rng_.rngf(), as<f32>(y) + rng_.rngf()});
            const f32 wood = noise(pos);
            // Trees stand together, flowers have places of their own, and grass is everywhere where it is not dark.
            f32 chance = 0.0F;
            switch (kind) {
                case Kind::TREE:
                    chance = (wood - 0.5F) * 5.0F;
                    break;
                case Kind::BUSH:
                    chance = wood > 0.45F ? 0.6F : 0.15F;
                    break;
                case Kind::GRASS:
                    chance = wood < 0.55F ? 0.75F : 0.2F;
                    break;
                case Kind::FLOWER:
                    chance = (0.42F - wood) * 6.0F;
                    break;
            }
            const usize which = kind == Kind::FLOWER ? as<usize>(noise(pos + 40.0F) * 2.99F) : rng_.rngu(0, models.size() - 1);
            const Site site{.kind = kind,
                            .model = models[which],
                            .pos = pos,
                            .angle = rng_.rngf(0.0F, 2.0F * std::numbers::pi_v<f32>),
                            .size = rng_.rngf(0.8F, 1.25F),
                            .patience = is_large ? rng_.rngf(1.5F, 5.0F) : rng_.rngf(0.4F, 2.0F)};
            if (rng_.maybe(std::clamp(chance, 0.0F, 1.0F)) && is_free(pos)) {
                sites_.push_back(site);
            }
        }
    }
    rng_.shuffle(std::span{sites_.begin() + first, sites_.end()});
}

std::vector<std::string> Woods::assets() const {
    std::vector<std::string> ret;
    for (const Site& site : sites_) {
        if (std::ranges::find(ret, site.model.name()) == ret.end()) {
            ret.emplace_back(site.model.name());
        }
    }
    return ret;
}

bool Woods::isGood(const Site& site, const Heightfield& field) {
    const bool is_tree = site.kind == Kind::TREE;
    // What grows somewhere stays there a bit longer.
    const f32 less = site.grows ? 0.12F : 0.0F;
    const auto is_good = [&](vec2f pos) {
        return field.height(pos) > (is_tree ? 0.75F : 0.6F) - less && field.normal(pos).z > (is_tree ? 0.72F : 0.8F) - less;
    };
    // A tree needs land on all sides. So a narrow bridge that somebody has made stays free for those who want to cross it.
    return is_good(site.pos) && (!is_tree || (is_good(site.pos + vec2f{ROOTS, 0.0F}) && is_good(site.pos - vec2f{ROOTS, 0.0F}) &&
                                              is_good(site.pos + vec2f{0.0F, ROOTS}) && is_good(site.pos - vec2f{0.0F, ROOTS})));
}

bool Woods::spring(f32 dt, Site& site) {
    const f32 goal = site.grows ? 1.0F : 0.0F;
    if (site.part == goal && site.speed == 0.0F) {
        return false;
    }
    site.speed += ((goal - site.part) * 140.0F - (site.speed * 13.0F)) * dt;
    site.part += site.speed * dt;
    if ((std::abs(site.part - goal) < 0.003F && std::abs(site.speed) < 0.03F) || (!site.grows && site.part <= 0.0F)) {
        site.part = goal;
        site.speed = 0.0F;
    }
    return true;
}

void Woods::step(f32 dt, const Land& land, Params::Land& params) {
    turns_.clear();
    const usize limit = params.trees.get();
    std::optional<Rectf> changed = land.changed();
    if (changed) {
        changed->expandTBLR(ROOTS, ROOTS, ROOTS, ROOTS);
    }
    usize trees = 0;
    trees_ = 0;
    for (Site& site : sites_) {
        const bool is_tree = site.kind == Kind::TREE;
        const bool moves = !has_begun_ || (changed && changed->contains(site.pos));
        if (moves) {
            site.is_good = isGood(site, land.field());
        }
        const bool wants = site.is_good && (!is_tree || trees < limit);
        trees += is_tree && wants ? 1 : 0;
        if (!wants) {
            site.until = site.patience;
        } else {
            site.until -= dt;
        }
        const bool grows = wants && (site.grows || site.until <= 0.0F || !has_begun_);
        if (grows != site.grows) {
            site.grows = grows;
            if (is_tree) {
                turns_.push_back({.pos = site.pos, .stands = grows});
            }
        }
        trees_ += is_tree && grows ? 1 : 0;

        if (!has_begun_) {
            site.part = grows ? 1.0F : 0.0F;
        }
        if (spring(dt, site) || moves || !(site.place.before == site.place.now)) {
            const cook::Transform now{.position = {site.pos, land.field().height(site.pos) - 0.04F},
                                      .rotation = glm::angleAxis(site.angle, vec3f{0, 0, 1}),
                                      .scale = vec3f{site.size * std::max(site.part, 0.001F)}};
            if (has_begun_) {
                site.place.move(now);
            } else {
                site.place = now;
            }
        }
    }
    has_begun_ = true;
}

void Woods::addTrunks(std::vector<CircleBody>& bodies) const {
    for (const Site& site : sites_) {
        if (site.kind != Kind::TREE) {
            break;
        }
        if (site.grows) {
            bodies.push_back({.id = bodies.size(), .pos = site.pos, .radius = TRUNK});
        }
    }
}

void Woods::show(SceneView& view) const {
    for (const Site& site : sites_) {
        if (site.part > 0.01F) {
            const bool is_large = site.kind == Kind::TREE || site.kind == Kind::BUSH;
            view.models.push_back({.model = site.model, .place = site.place, .occluder = is_large ? OCCLUDER_SOLID : OCCLUDER_NONE});
        }
    }
}
}  // namespace showcase

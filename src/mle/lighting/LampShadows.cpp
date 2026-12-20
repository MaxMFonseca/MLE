#include "LampShadows.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <utility>

#include "mle/core/CVar.h"
#include "mle/gpu/Gpu.h"
#include "mle/math/Types3D.h"

namespace mle {
namespace {
constexpr u32 MOST = 32;  // Every card can have the layers for these.
CVar<u32> count_setting_{
    "gfx.lamp_shadows", 16, "So many lamps have shadows at the same time. 0: none", {.saved = true, .max = MOST, .choices = {"0", "4", "8", "16"}}};
CVar<u32> size_setting_{"gfx.lamp_shadow_size",
                        512,
                        "Pixels on each side of the maps with the shadows of a lamp. More makes them sharper",
                        {.saved = true, .min = 64, .max = 1024, .choices = {"256", "512", "1024"}}};
}  // namespace

void LampShadows::begin(Graph& g, std::span<const Lamp> lamps, const ViewData& view, f32 dt) {
    ++picture_;
    drawn_ = 0;
    sides_.clear();
    map_.reset();
    const u32 most = count_setting_.get();
    if (most == 0) {
        places_.clear();
        known_.clear();
        image_.reset();
    }
    choose(lamps, view, most, dt);
    settle(lamps);
    if (wishes_.empty()) {
        return;
    }

    const u32 size = size_setting_.get();
    const u32 layers = as<u32>(places_.size()) * SIDES;
    const bool is_new = image_ == nullptr || image_->extent() != vec2u{size} || image_->layers() != layers;
    if (is_new) {
        image_ = unwrap(
            Gpu::i().create(ImageCI{.name = "LampShadows", .format = Fmt::D32F, .extent = vec2u{size}, .layers = layers, .use = ImageUseFlagBits::TARGET}));
        std::ranges::for_each(places_, [](Place& place) { place.things.fill(ALWAYS); });
    }
    map_ = g.import(*image_);
    if (is_new) {  // Nobody can read an image in which something was never drawn.
        for (u32 i = 0; i < layers; ++i) {
            g.graphics("LampShadows.New", i).depth(map_->layer(i), Clear{});
        }
    }
    const Frustum seen{view.view_proj};
    for (const Wish& wish : wishes_) {
        const Lamp& lamp = lamps[wish.lamp];
        for (u32 i = 0; i < SIDES; ++i) {
            vec3f min = lamp.pos - lamp.reach;
            vec3f max = lamp.pos + lamp.reach;
            const auto axis = as<glm::length_t>(i / 2);
            (i % 2 == 0 ? min : max)[axis] = lamp.pos[axis];
            if (seen.intersects(AABB{min, max})) {
                const u32 layer = (wish.place * SIDES) + i;
                sides_.push_back({.lamp = lamp, .layer = layer, .map = map_->layer(layer), .view_proj = sideOf(lamp.pos, i, size)});
            }
        }
    }
}

bool LampShadows::change(const Side& side, u64 things) {
    const bool ret = std::exchange(places_.at(side.layer / SIDES).things.at(side.layer % SIDES), things) != things || things == ALWAYS;
    drawn_ += ret ? 1 : 0;
    return ret;
}

mat4f LampShadows::sideOf(vec3f lamp, u32 side, u32 size) {
    // lampSide() in mle/light.glsl does the same.
    const auto axis = as<glm::length_t>(side / 2);
    const f32 sign = side % 2 == 0 ? 1.0F : -1.0F;
    const f32 wide = 1.0F - (2.0F * (SHADOW_RADIUS + 1.0F) / as<f32>(size));
    mat4f ret{0.0F};
    ret[(axis + 1) % 3][0] = wide;
    ret[(axis + 2) % 3][1] = wide;
    ret[axis][3] = sign;
    ret[3] = {-wide * lamp[(axis + 1) % 3], -wide * lamp[(axis + 2) % 3], LAMP_NEAR, -sign * lamp[axis]};
    return ret;
}

LampShadows::Known* LampShadows::recall(vec3f lamp) {
    if (const auto same = std::ranges::find_if(known_, [&](const Known& known) { return !known.is_found && known.lamp == lamp; }); same != known_.end()) {
        return &*same;
    }
    // Somebody carries it.
    constexpr f32 STEP = 1.0F;
    const auto way = [&](const Known& known) { return known.is_found ? inf<f32>() : glm::distance(known.lamp, lamp); };
    const auto closest = std::ranges::min_element(known_, {}, way);
    return closest != known_.end() && way(*closest) < STEP ? &*closest : nullptr;
}

void LampShadows::choose(std::span<const Lamp> lamps, const ViewData& view, u32 most, f32 dt) {
    constexpr f32 FADE = 0.5F;      // Seconds
    constexpr f32 BETTER = 1.5F;    // So much more another lamp has to matter. The light of a fire changes by a tenth.
    constexpr f32 NOTHING = 0.02F;  // Nobody sees the shadow of a lamp that matters so little beside the others.
    wishes_.clear();
    lamps_.assign(lamps.size(), {});
    for (u32 i = 0; i < lamps.size(); ++i) {
        if (const f32 weight = lamps[i].shadow ? LampTiles::lightIn(lamps[i], view) : 0.0F; weight > 0.0F) {
            Wish wish{.weight = weight, .lamp = i, .strength = 1.0F};  // A new one has its shadow at once.
            if (Known* const known = recall(lamps[i].pos); known != nullptr) {
                known->is_found = true;
                wish.has_shadow = known->has_shadow;
                wish.strength = known->strength;
            }
            wishes_.push_back(wish);
        }
    }
    std::ranges::sort(wishes_, std::greater{}, [](const Wish& wish) { return wish.weight * (wish.has_shadow ? BETTER : 1.0F); });

    // Those who have to go do so first, because the others need their places.
    const f32 step = dt / FADE;
    const auto wanted = std::span{wishes_}.first(std::min<usize>(wishes_.size(), most));
    for (Wish& wish : std::span{wishes_}.subspan(wanted.size())) {
        const bool is_seen = !wanted.empty() && wish.weight > NOTHING * wanted.back().weight;
        wish.strength = wish.has_shadow && is_seen ? std::max(wish.strength - step, 0.0F) : 0.0F;
        wish.has_shadow = wish.strength > 0.0F;
    }
    auto used = as<u32>(std::ranges::count(wishes_, true, &Wish::has_shadow));
    for (Wish& wish : wanted) {
        if (wish.has_shadow || used < most) {
            used += wish.has_shadow ? 0 : 1;
            wish.has_shadow = true;
            wish.strength = std::min(wish.strength + step, 1.0F);
        } else {
            wish.strength = 0.0F;
        }
    }

    known_.clear();
    for (const Wish& wish : wishes_) {
        known_.push_back({.lamp = lamps[wish.lamp].pos, .has_shadow = wish.has_shadow, .strength = wish.strength});
        lamps_[wish.lamp].strength = wish.strength;
    }
    std::erase_if(wishes_, [](const Wish& wish) { return !wish.has_shadow; });
}

void LampShadows::settle(std::span<const Lamp> lamps) {
    if (wishes_.size() > places_.size()) {
        places_.resize(std::bit_ceil(std::max<usize>(wishes_.size(), 4)));
    }
    for (Wish& wish : wishes_) {
        const auto same = [&](const Place& place) { return place.picture != 0 && place.picture != picture_ && place.lamp == lamps[wish.lamp].pos; };
        if (const auto it = std::ranges::find_if(places_, same); it != places_.end()) {
            it->picture = picture_;
            wish.place = as<u32>(it - places_.begin());
        }
    }
    for (Wish& wish : wishes_) {
        if (wish.place == NO_INDEX) {  // The one that nobody has needed for the longest time
            const auto it = std::ranges::min_element(places_, {}, &Place::picture);
            *it = {.lamp = lamps[wish.lamp].pos, .picture = picture_};
            wish.place = as<u32>(it - places_.begin());
        }
        lamps_[wish.lamp].layer = wish.place * SIDES;
    }
}
}  // namespace mle

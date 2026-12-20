#include "Cave.h"

#include <algorithm>
#include <utility>

#include "mle/audio/Audio.h"

namespace showcase {
namespace {
vec2f heartOf(const Place& place) {
    const auto heart = std::ranges::find(place.things, Place::Role::HEART, &Place::Thing::role);
    return heart != place.things.end() ? heart->pos() : place.middle;
}
}  // namespace

Cave::Cave(const Place& place, Effects& effects) :
    cavern_(place),
    heart_(heartOf(place)),
    lake_(cavern_.field()),
    crystals_(place, cavern_.field(), effects),
    glimmer_(place, cavern_.field()) {
}

std::vector<std::string> Cave::assets() const {
    std::vector<std::string> ret = crystals_.assets();
    std::ranges::copy(glimmer_.assets(), std::back_inserter(ret));
    return ret;
}

void Cave::touch(const Hand& hand) {
    // One for each click, in the next step
    grows_ = grows_ || (hand.pulls && !hand_.pulls);
    breaks_ = breaks_ || (hand.digs && !hand_.digs);
    hand_ = hand;
}

void Cave::addObstacles(std::vector<CircleBody>& bodies) const {
    cavern_.addObstacles(bodies);
    crystals_.addObstacles(bodies, size_);
}

void Cave::step(f32 dt, vec2f player, f32 radius, Params& params) {
    const auto& ground = cavern_.field();
    size_ = params.cave.size.get();
    if (std::exchange(grows_, false) && hand_.ray) {
        if (const auto distance = ground.raycast(*hand_.ray)) {
            crystals_.grow(vec2f{hand_.ray->at(*distance)}, ground, player);
        }
    }
    if (std::exchange(breaks_, false) && hand_.ray) {
        crystals_.shatter(*hand_.ray);
    }
    heart_.step(dt);
    lake_.step(dt, ground, player, heart_, params.cave);
    crystals_.step(dt, player, radius, heart_, lake_, params.cave);
    glimmer_.step(dt, ground, player, heart_, params.cave);
    for (const vec2f drop : lake_.drops()) {
        Audio::i().play("show.drop", {.pos = drop});
    }
}

void Cave::show(SceneView& view, vec2f /*player*/, Params& params) const {
    cavern_.show(view);
    lake_.show(view, params.cave);
    crystals_.show(view, params.cave);
    glimmer_.show(view, params.cave);
}

void Cave::act(Act what, Params& /*params*/) {
    if (what == Act::HEART && heart_.touch()) {
        Audio::i().play("show.heart", {.pos = heart_.pos()});
    }
}

void Cave::perform(Params& params) {
    act(Act::HEART, params);
}

void Cave::tell(lua::TableWriter& w) const {
    w.put("crystals", crystals_.count());
    w.put("grown", crystals_.grown());
}
}  // namespace showcase

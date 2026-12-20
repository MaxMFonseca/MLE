#include "Lantern.h"

#include "mle/utils/Color.h"

namespace showcase {
void holdLantern(SceneView& view, const ModelHnd& lantern, const LanternLight& light) {
    const auto number = as<u32>(view.models.size() - 1);
    const ModelHnd holder = view.models.back().model;
    const auto* const hand = holder.ready() ? holder->socket("right_hand") : nullptr;
    if (hand == nullptr) {
        return;
    }
    view.models.push_back({.model = lantern, .place = hand->transform, .held_by = number, .joint = hand->joint, .occluder = OCCLUDER_NONE, .holds_lamp = true});
    view.held_lamps.push_back(
        {.lamp = {.pos = {-0.45F, -0.3F, 0.7F}, .color = Color{"#ffb060"}, .power = light.power, .reach = light.reach, .size = 0.12F, .shadow = light.shadow},
         .held_by = number});
}
}  // namespace showcase

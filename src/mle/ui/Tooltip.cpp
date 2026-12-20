#include "Tooltip.h"

#include <tuple>

#include "LuaCore.h"

namespace mle::ui {
namespace {
constexpr f32 DELAY = 0.25F;  // Seconds
}  // namespace

void Tooltip::findElement() {
    if (element_.birth != 0 && !tree_->has(element_)) {
        const auto node = core_->call<i32>("tooltip_node").value_or(-1);
        element_ = node >= 0 ? tree_->idOf(as<u32>(node)) : Id{};
    }
}

void Tooltip::update(const Pointing::TooltipOwner& owner, u32 runs, f32 dt) {
    const bool is_open = tree_->has(element_);
    since_closed_ = is_open ? 0.0F : since_closed_ + dt;
    const bool is_other = owner.id != owner_.id || owner.is_cut != owner_.is_cut;
    if (is_other) {
        owner_ = owner;
        waited_ = since_closed_ < DELAY ? DELAY : 0.0F;
    }
    if (!tree_->has(owner_.id)) {
        if (is_open) {
            std::ignore = core_->call("tooltip");
        }
        element_ = {};
        return;
    }
    waited_ += dt;
    if (waited_ >= DELAY && (is_other || !is_open || runs != runs_)) {
        const auto node = core_->call<i32>("tooltip", owner_.id.node, owner_.id.birth, owner_.is_cut).value_or(-1);
        element_ = node >= 0 ? tree_->idOf(as<u32>(node)) : Id{};
        runs_ = core_->call<u32>("update").value_or(runs);
    } else if (is_other && is_open) {
        std::ignore = core_->call("tooltip");
        element_ = {};
    }
}
}  // namespace mle::ui

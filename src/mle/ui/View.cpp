#include "View.h"

#include <algorithm>
#include <utility>

#include "LuaCore.h"
#include "Stage.h"

namespace mle::ui {
const View* Views::find(std::string_view name, LuaCore& core) {
    const auto it = std::ranges::find_if(views_, [&](const Seen& seen) { return tree_->has(seen.id) && (*tree_)[seen.id.node].spec.view == name; });
    if (it == views_.end()) {
        return nullptr;
    }
    // Nobody tells when it is another one, because it belongs to the game.
    it->view.data = core.call<sol::object>("view_data", it->id.node, it->id.birth).value_or(sol::object{});
    return &it->view;
}

Views::Seen* Views::find(Id id) {
    const auto it = std::ranges::find(views_, id, &Seen::id);
    return it != views_.end() ? &*it : nullptr;
}

void Views::collect(const Stage& stage, f32 pixels) {
    std::swap(views_, before_);
    views_.clear();
    for (const auto* const part : stage.parts()) {
        for (const auto& item : part->items) {
            const bool is_view = item.kind == Stage::Item::Kind::ELEMENT && tree_->has(item.id) && !(*tree_)[item.id.node].spec.view.empty();
            if (!is_view || item.seen.isEmpty() || item.look.opacity <= 0.0F) {
                continue;
            }
            const auto old = std::ranges::find(before_, item.id, &Seen::id);
            Seen seen{.id = item.id, .view = old != before_.end() ? std::move(old->view) : View{}};
            seen.view.size = (*tree_)[item.id.node].size;
            seen.view.pixels = vec2u{glm::round(item.box.size * pixels)};
            views_.push_back(std::move(seen));
        }
    }
    before_.clear();
}

void Views::point(Id pointed, Id held, vec2f cursor) {
    for (auto& [id, view] : views_) {
        view.pointed = id == pointed;
        view.held = id == held;
        if ((view.pointed || view.held) && tree_->has(id)) {
            const Box& box = (*tree_)[id.node].box;
            view.mouse = (cursor - box.pos) / std::max(box.scale, 0.001F);
        }
    }
}

void Views::forget() {
    for (auto& [_, view] : views_) {
        view.pulled = vec2f{0.0F};
        view.wheel = 0.0F;
    }
}

void Views::pull(Id view, vec2f units) {
    if (Seen* const seen = find(view); seen != nullptr) {
        seen->view.pulled += units;
    }
}

void Views::wheel(Id view, f32 steps) {
    if (Seen* const seen = find(view); seen != nullptr) {
        seen->view.wheel += steps;
    }
}

Id Views::firstIn(u32 modal) const {
    const auto it = std::ranges::find_if(views_, [&](const Seen& seen) { return tree_->has(seen.id) && tree_->isInside(seen.id.node, modal); });
    return it != views_.end() ? it->id : Id{};
}
}  // namespace mle::ui

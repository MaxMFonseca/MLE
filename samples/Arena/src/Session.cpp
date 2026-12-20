#include "Session.h"

#include <algorithm>
#include <utility>

namespace arena {
std::optional<Content> Content::read(Lua& lua) {
    const auto rules_r = lua.require("rules");
    const auto room_r = lua.require("room");
    if (!rules_r || !room_r) {
        return std::nullopt;
    }
    auto rules = lua::read<Rules>(*rules_r, "rules");
    auto room = lua::read<Room>(*room_r, "room");
    if (!rules || !room) {
        return std::nullopt;
    }
    return Content{.rules = std::move(*rules), .room = std::move(*room)};
}

Session::Session(Content content, u64 seed) :
    content_(std::move(content)),
    seed_(seed) {
    begin();
}

void Session::begin() {
    fight_ = std::make_unique<Fight>(content_.rules, content_.room, seed_++, fight_ ? fight_->lastId() : 0);
    for (Guest& guest : guests_) {
        guest.player = fight_->join();
    }
}

void Session::step(std::span<const NetEvent> events) {
    ++steps_;
    std::ranges::for_each(events, [this](const NetEvent& event) { hear(event); });
    std::vector<Order> orders;
    for (Guest& guest : guests_) {
        if (const auto order = guest.orders.next()) {
            guest.last = *order;
            guest.silent = 0;
        } else {
            // For a moment they go on. Then something is wrong there, and they stand.
            guest.last = {.move = ++guest.silent < 15 ? guest.last.move : vec2f{0.0F}, .aim = guest.last.aim};
        }
        orders.push_back(guest.last);
    }
    fight_->step(orders);
}

void Session::hear(const NetEvent& event) {
    if (event.type == NetEvent::Type::JOINED) {
        if (guests_.empty()) {
            begin();  // Nobody has seen what is there.
        }
        const auto about = fromBytes<About>(event.bytes).value_or(About{});
        guests_.push_back({.peer = event.peer, .player = fight_->join(), .is_near = about.is_near});
        return;
    }
    const auto guest = std::ranges::find(guests_, event.peer, &Guest::peer);
    if (guest == guests_.end()) {
        return;
    }
    if (event.type == NetEvent::Type::LEFT) {
        fight_->leave(guest->player);
        guests_.erase(guest);
        return;
    }
    const auto message = fromBytes<FromClient>(event.bytes);
    if (!message) {
        return;
    }
    if (std::holds_alternative<Again>(*message)) {
        if (fight_->lost()) {
            begin();
        }
        return;
    }
    for (NumberedOrder one : std::get<Orders>(*message).orders) {
        one.order.move /= std::max(glm::length(one.order.move), 1.0F);  // Nobody is faster than the others.
        one.order.aim = glm::clamp(one.order.aim, -1000.0F, 1000.0F);
        guest->orders.add(one.number, one.order);
    }
}
}  // namespace arena

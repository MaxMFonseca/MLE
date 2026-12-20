#include "Visit.h"

#include <algorithm>
#include <numbers>
#include <utility>

namespace arena {
namespace {
constexpr u64 GONE = 30;  // Steps. When the server does not speak of somebody for so long, they are not there any more.

Seen between(const Seen& a, const Seen& b, f32 t) {
    constexpr f32 PI = std::numbers::pi_v<f32>;
    Seen ret = t < 1.0F ? a : b;
    ret.pos = glm::mix(a.pos, b.pos, t);
    ret.angle = a.angle + (std::remainder(b.angle - a.angle, 2.0F * PI) * t);
    ret.sunk = std::lerp(a.sunk, b.sunk, t);
    return ret;
}
}  // namespace

Visit::Visit(CI ci) :
    rules_(ci.content->rules),
    ground_(ci.content->room),
    client_([&] {
        ci.net.about = toBytes(About{.is_near = ci.is_near});
        return std::move(ci.net);
    }()),
    own_([this](Player& player, const Order& order) { ground_.step(player, order); },
         [this] {
             Player ret;
             ret.kind = &rules_.player;
             return ret;
         }()),
    clock_(ci.is_near ? 0.0F : 0.1F) {
}

void Visit::send(const Order& order, NetTime now) {
    if (isThere()) {
        own_.step(order);
        Orders message;
        const auto& waiting = own_.waiting();
        const usize count = std::min(waiting.size(), Orders::MOST);
        std::ranges::transform(waiting.end() - as<i64>(count), waiting.end(), std::back_inserter(message.orders),
                               [](const auto& one) { return NumberedOrder{.number = one.number, .order = one.input}; });
        client_.send(toBytes(FromClient{message}), NetSend::LOOSE);
    }
    client_.flush(now);
}

void Visit::hear(NetTime now) {
    for (const Bytes& bytes : client_.update(now)) {
        if (const auto message = fromBytes<FromServer>(bytes)) {
            hear(*message);
        }
    }
    clock_.advance();
    look();
}

void Visit::hear(const FromServer& message) {
    if (const auto* const others = std::get_if<Others>(&message)) {
        if (others->step < fight_since_) {
            return;
        }
        clock_.hear(others->step);
        std::ranges::for_each(others->seen, [&](const Seen& who) { others_[who.id].add(others->step, who); });
        return;
    }
    const auto& state = std::get<OwnState>(message);
    clock_.hear(state.step);
    if (state.step <= state_.step) {
        return;
    }
    if (state.player.id != state_.player.id) {  // Another fight
        others_.clear();
        fight_since_ = state.step;
    }
    shake_ = std::max(shake_, state.shake);
    state_ = state;
    state_.player.kind = &rules_.player;
    own_.confirm(state.order, state_.player);
    is_there_ = true;
}

void Visit::look() {
    seen_.clear();
    if (!is_there_) {
        return;
    }
    Seen own = see(player(), rules_, player().number);
    own.pos = pos();
    seen_.push_back(own);
    const f64 step = clock_.step();
    std::erase_if(others_, [&](const auto& one) { return as<f64>(one.second.newest() + GONE) < step || one.first == own.id; });
    for (auto& [id, snapshots] : others_) {
        if (const auto two = snapshots.at(step)) {
            seen_.push_back(between(*two->from, *two->to, two->t));
        }
    }
}
}  // namespace arena

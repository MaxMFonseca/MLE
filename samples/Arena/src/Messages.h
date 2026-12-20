#pragma once

#include <variant>
#include <vector>

#include "Fight.h"
#include "mle/net/NetServer.h"
#include "mle/net/Prediction.h"

namespace arena {
constexpr u16 PORT = 7777;

/// Somebody, as the others see them
struct Seen {
    u64 id = 0;
    u8 kind = 0;   ///< 0 is the player, the others come after it in the order of the rules.
    u8 color = 0;  ///< Of a player
    vec2f pos{0.0F};
    f32 angle = 0.0F;
    f32 sunk = 0.0F;
    Act act = Act::IDLE;
    u32 acts = 0;
    f32 act_speed = 1.0F;
    Act legs = Act::IDLE;  ///< Of a player in a blow
    f32 legs_speed = 1.0F;
    u8 hurts = 0;
    f32 health = 0.0F;

    void fields(this auto& self, auto& archive) {
        archive(self.id, self.kind, self.color, self.pos, self.angle, self.sunk, atMost(self.act, Act::DEATH), self.acts, self.act_speed,
                atMost(self.legs, Act::DEATH), self.legs_speed, self.hurts, self.health);
    }
};

[[nodiscard]] inline Seen see(const Fighter& who, const Rules& rules, u8 color = 0) {
    const bool is_enemy = who.kind != &rules.player;
    return {.id = who.id,
            .kind = as<u8>(is_enemy ? who.kind - rules.enemies.data() + 1 : 0),
            .color = color,
            .pos = who.pos,
            .angle = who.angle,
            .sunk = is_enemy ? who.sunk() : 0.0F,
            .act = who.act,
            .acts = who.acts,
            .act_speed = who.act_speed,
            .legs = who.legs,
            .legs_speed = who.legs_speed,
            .hurts = who.hurts,
            .health = who.health};
}

// What a client says. Everything of it may be a lie.

/// With NetClient::CI::about
struct About {
    bool is_near = false;  ///< The server is in the same program.
    void fields(this auto& self, auto& archive) { archive(self.is_near); }
};
struct NumberedOrder {
    u32 number = 0;
    Order order{};
    void fields(this auto& self, auto& archive) { archive(self.number, self.order); }
};
/// In every step, LOOSE. The last ones come again and again, until the server has them.
struct Orders {
    static constexpr usize MOST = 4;
    std::vector<NumberedOrder> orders{};
    void fields(this auto& self, auto& archive) { archive(atMost(self.orders, MOST)); }
};
/// Everybody is dead, and somebody wants to fight again.
struct Again {
    void fields(this auto& /*self*/, auto& /*archive*/) {}
};
using FromClient = std::variant<Orders, Again>;

// What the server says, all of it LOOSE, because the next step says it again

struct OwnState {
    u64 step = 0;
    u32 order = 0;  ///< The number of the last one that is in it
    Player player{};
    u32 wave = 0;
    u32 left = 0;
    u32 kills = 0;
    bool lost = false;  ///< Nobody is alive.
    f32 shake = 0.0F;

    void fields(this auto& self, auto& archive) { archive(self.step, self.order, self.player, self.wave, self.left, self.kills, self.lost, self.shake); }
};
/// Some of the others. When there are too many for a packet, the rest comes in the next message.
struct Others {
    static constexpr usize MOST = 28;
    u64 step = 0;
    std::vector<Seen> seen{};
    void fields(this auto& self, auto& archive) { archive(self.step, atMost(self.seen, MOST)); }
};
using FromServer = std::variant<OwnState, Others>;
}  // namespace arena

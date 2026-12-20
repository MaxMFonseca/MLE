#pragma once

#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "Messages.h"
#include "mle/lua/Lua.h"
#include "mle/net/InputQueue.h"

namespace arena {
/// What the files of the game say
struct Content {
    Rules rules;
    Room room;

    /// Nothing when there is a mistake in them. The log says which one.
    [[nodiscard]] static std::optional<Content> read(Lua& lua);
};

/// A fight with everybody who has joined it. All that comes from outside are the events, so the same ones give the same session again.
class Session final {
  public:
    struct Guest {
        u32 peer = 0;
        u64 player = 0;  ///< The id in the fight
        InputQueue<Order> orders{};
        Order last{};
        u32 silent = 0;        ///< Steps without an order
        bool is_near = false;  ///< In the program of the server. It says so itself, and only gets more messages for it.
    };

    Session(Content content, u64 seed);

    void step(std::span<const NetEvent> events);

    [[nodiscard]] const Fight& fight() const { return *fight_; }
    [[nodiscard]] std::span<const Guest> guests() const { return guests_; }
    [[nodiscard]] u64 steps() const { return steps_; }

  private:
    void hear(const NetEvent& event);
    void begin();

  private:
    const Content content_;
    u64 seed_;
    std::unique_ptr<Fight> fight_;
    std::vector<Guest> guests_;  // In the order of Fight::players()
    u64 steps_ = 0;
};
}  // namespace arena

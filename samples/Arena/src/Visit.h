#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Messages.h"
#include "Session.h"
#include "mle/net/NetClient.h"
#include "mle/net/Snapshots.h"

namespace arena {
/// The side of a player: it sends orders to a Host and knows what to show. The own character obeys at once, the others are shown as they were a
/// moment ago.
///
/// In each step: send(), then Host::step() when it is here too, then hear().
class Visit final {
  public:
    struct CI {
        NetClient::CI net{};
        const Content* content = nullptr;
        bool is_near = false;  ///< The host is in this program.
    };
    explicit Visit(CI ci);

    void send(const Order& order, NetTime now);
    void hear(NetTime now);
    void again() { client_.send(toBytes(FromClient{Again{}}), NetSend::SURE); }

    /// Whether there is something to show
    [[nodiscard]] bool isThere() const { return is_there_ && client_.state() == NetClient::State::JOINED; }
    [[nodiscard]] bool isOver() const { return client_.state() == NetClient::State::GONE; }
    /// Why it is over
    [[nodiscard]] const std::string& reason() const { return client_.reason(); }

    [[nodiscard]] const Player& player() const { return own_.state(); }
    [[nodiscard]] vec2f pos() const { return own_.pos(); }
    /// What else the server says about the fight
    [[nodiscard]] const OwnState& state() const { return state_; }
    /// Everybody in this step, the own character too
    [[nodiscard]] const std::vector<Seen>& seen() const { return seen_; }
    /// What the camera should feel. Each blow only once.
    [[nodiscard]] f32 takeShake() { return std::exchange(shake_, 0.0F); }

  private:
    void hear(const FromServer& message);
    void look();

  private:
    const Rules rules_;  // The player points to its kind in here.
    const Ground ground_;
    NetClient client_;
    Prediction<Player, Order> own_;
    SnapshotClock clock_;
    std::map<u64, Snapshots<Seen>> others_;
    std::vector<Seen> seen_;
    OwnState state_;
    f32 shake_ = 0.0F;
    u64 fight_since_ = 0;  // The step that began the fight, as far as this side knows
    bool is_there_ = false;
};
}  // namespace arena

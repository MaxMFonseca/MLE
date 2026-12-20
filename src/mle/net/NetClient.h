#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Connection.h"
#include "NetContent.h"

namespace mle {
/// Joins a NetServer. When it is over, whyever, a new try needs a new one of these.
///
/// In each step: for (const Bytes& message : client.update(now)) { ... }, then send(), then flush(now).
class NetClient final {
  public:
    MLE_NO_COPY_MOVE(NetClient)

    static constexpr usize MAX_LOOSE = Connection::MAX_LOOSE - 1;  ///< Bytes of a message

    enum class State : u8 {
        CONNECTING,
        JOINED,  ///< From the first message of the server on
        GONE,    ///< reason() says why.
    };
    struct CreateInfo {
        std::unique_ptr<NetLine> line{};
        NetAddress server{};
        NetContent content{};
        Bytes about{};  ///< What the game says about its player. The server gets it with NetEvent::JOINED. At most 60 KB with the content.
    };
    using CI = CreateInfo;

    explicit NetClient(CI ci);
    /// Leaves.
    ~NetClient();

    /// Hears what has arrived: the messages of the game. The list is good until the next call.
    [[nodiscard]] std::span<const Bytes> update(NetTime now);
    /// While it is not JOINED, nothing is sent.
    void send(std::span<const u8> message, NetSend how);
    /// Sends everything on its way, after the last send() of the step.
    void flush(NetTime now);
    void leave() { end("You have left the game", true); }

    [[nodiscard]] State state() const { return state_; }
    /// For the player, when it is GONE
    [[nodiscard]] const std::string& reason() const { return reason_; }
    /// Seconds
    [[nodiscard]] f32 ping() const { return connection_ ? connection_->ping() : 0.0F; }

  private:
    void setNow(NetTime now);
    void hearServer(std::span<const u8> packet);
    void hear(const Bytes& message);
    void sayHello();
    void sendOut();
    void end(std::string reason, bool say_goodbye);

  private:
    std::unique_ptr<NetLine> line_;
    const NetAddress server_;
    Bytes join_;
    State state_ = State::CONNECTING;
    std::string reason_;
    NetTime now_{};
    NetTime awake_{};  // Since then, update() is called without long pauses.
    NetTime last_hello_{};
    const u64 number_;            // That we have thought of
    u64 proof_ = 0;               // That we are at our address. The server has told us.
    bool has_to_answer_ = false;  // It has just done so.
    std::optional<Connection> connection_;
    std::vector<Bytes> messages_;
};
}  // namespace mle

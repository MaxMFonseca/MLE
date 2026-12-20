#pragma once

#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Connection.h"
#include "NetContent.h"
#include "mle/utils/Archive.h"

namespace mle {
namespace net {
struct Handshake;
class AddressProof;
}  // namespace net

/// What a client has done. Everything that comes from outside into a simulation is one of these, so a recording of them can play it again.
struct NetEvent {
    enum class Type : u8 {
        JOINED,   ///< `bytes` is what its game says about its player, like a name.
        LEFT,     ///< Once for each that has joined, for whatever reason: `text`. Also after kick().
        MESSAGE,  ///< `bytes`. It can be anything, because players can change their game.
    };
    Type type{};
    u32 peer = 0;  ///< The number of the client. No other one gets it in this session.
    Bytes bytes{};
    std::string text{};

    void fields(this auto& self, auto& archive) { archive(atMost(self.type, Type::MESSAGE), self.peer, self.bytes, self.text); }
    bool operator==(const NetEvent&) const = default;
};

/// The side that decides. Others can join it with a NetClient.
///
/// In each step: for (const NetEvent& event : server.update(now)) { ... }, then the step itself and send(), then flush(now).
///
/// Nothing is encrypted. Whoever sits between the two sides can read everything, so never ask a player for a secret.
class NetServer final {
  public:
    MLE_NO_COPY_MOVE(NetServer)

    static constexpr usize MAX_LOOSE = Connection::MAX_LOOSE - 1;  ///< Bytes of a message

    struct CreateInfo {
        std::vector<std::unique_ptr<NetLine>> lines{};  ///< UdpLine for the network, and one end of a LocalLine for the player at this computer.
        NetContent content{};                           ///< Who has another one cannot join.
        u32 max_peers = 6;
    };
    using CI = CreateInfo;

    explicit NetServer(CI ci);
    /// Tells everybody that the server ends.
    ~NetServer();

    /// Hears what has arrived. The list is good until the next call.
    [[nodiscard]] std::span<const NetEvent> update(NetTime now);
    /// To a client that has joined. One that is gone already gets nothing.
    void send(u32 peer, std::span<const u8> message, NetSend how);
    /// The player reads the reason. Right after JOINED it is a refusal.
    void kick(u32 peer, const std::string& reason);
    /// Sends everything on its way, after the last send() of the step.
    void flush(NetTime now);

    /// Seconds
    [[nodiscard]] f32 ping(u32 peer) const;
    /// Clients that have joined
    [[nodiscard]] usize peers() const;

  private:
    struct Peer {
        enum class State : u8 { JOINING, JOINED, GONE };

        u32 number = 0;
        usize line = 0;
        NetAddress address{};
        u64 client = 0;
        Connection connection;
        State state = State::JOINING;
        NetTime since{};       // In this state
        std::string reason{};  // Why it is GONE. It hears that again as long as it still talks to us.
        NetTime last_goodbye{};
        NetTime last_question{};  // Whether it really is at another address
        bool talks = false;       // After it was GONE
    };

    void setNow(NetTime now);
    void receive(usize line, const NetAddress& from, std::span<const u8> packet);
    void checkPeers();
    void greet(usize line, const NetAddress& from, std::span<const u8> packet);
    void answer(usize line, const NetAddress& to, const net::Handshake& what);
    void hear(Peer& peer, const Bytes& message);
    [[nodiscard]] bool hasRoomFor(usize line, const NetAddress& from, u64 client);
    void join(Peer& peer, std::span<const u8> content);
    /// How long we have heard nothing from it. Time in which this program itself stood still does not count.
    [[nodiscard]] NetTime::duration silenceOf(const Peer& peer) const;
    void leave(Peer& peer, const std::string& reason, bool say_goodbye);
    void sayGoodbye(Peer& peer);
    void sendOut(Peer& peer);
    [[nodiscard]] Peer* find(u32 number);
    [[nodiscard]] const Peer* find(u32 number) const;

  private:
    std::vector<std::unique_ptr<NetLine>> lines_;
    const NetContent content_;
    const u32 max_peers_;
    const std::unique_ptr<net::AddressProof> proof_;
    NetTime now_{};
    NetTime awake_{};            // Since then, update() is called without long pauses.
    std::map<u64, Peer> peers_;  // By the token of their connection
    std::vector<NetEvent> events_;
    std::vector<NetEvent> later_;  // For the next update()
    bool hears_ = false;           // During an update()
    u32 last_number_ = 0;
};
}  // namespace mle

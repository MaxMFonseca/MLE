#pragma once

#include <array>
#include <bitset>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "NetLine.h"

namespace mle {
enum class NetSend : u8 {
    SURE,   ///< It arrives, once and in the order of the others like it. For what happens once: a cast, a purchase, a chat.
    LOOSE,  ///< It arrives soon or never, and may overtake others. For what the next one replaces: places, inputs.
};

/// One side of a connection: turns messages into packets and back. It knows no network and never looks at a clock itself.
///
/// Both sides call receive() for each packet that has arrived, next() for each message, and then flush(), in every step.
class Connection final {
  public:
    static constexpr usize MAX_SURE = 4'000'000;  ///< Bytes of a message
    static constexpr usize MAX_LOOSE = 1101;      ///< A longer one is lost, and the log says so.

    /// Both sides have the same token, and nobody else knows it. So nobody else can say something in their name.
    Connection(u64 token, NetTime now);

    void send(std::span<const u8> message, NetSend how);
    /// False when this is no new packet from the other side. Then it has changed nothing.
    bool receive(std::span<const u8> packet, NetTime now);
    /// The next message that has arrived
    [[nodiscard]] std::optional<Bytes> next();
    /// A longer message from the other side breaks the rules. For somebody that we do not know yet.
    void limit(usize most) { most_ = most; }
    /// Everything that has to be sent now, in packets
    void flush(NetTime now, const std::function<void(std::span<const u8>)>& out);

    /// Seconds until an answer comes, with the time until the other side looks
    [[nodiscard]] f32 ping() const { return ping_; }
    /// The part of the last packets that got lost, 0 to 1
    [[nodiscard]] f32 loss() const { return loss_; }
    /// Bytes of SURE messages that the other side does not have yet, as far as we know, and one more for each piece
    [[nodiscard]] usize waiting() const { return waiting_; }
    /// When the last packet came. At first it is the start.
    [[nodiscard]] NetTime heard() const { return heard_; }
    /// The other side breaks the rules. Nothing more comes from it.
    [[nodiscard]] bool broken() const { return broken_; }

  private:
    static constexpr usize HISTORY = 256;  // Packets that an answer can speak of
    static constexpr usize WINDOW = 256;   // Pieces that can be on their way

    /// A part of a SURE message. Their numbers go on over all messages.
    struct Piece {
        Bytes bytes;
        bool is_last = false;  // Of its message
        bool on_its_way = false;
        bool arrived = false;
    };
    struct Sent {
        u16 number = 0;
        NetTime at{};
        std::vector<u16> pieces{};
        bool asks = false;  // For an answer. One that only answers does not, or that would never end.
        bool arrived = false;
        bool lost = false;
    };
    struct Received;  // One packet, taken apart
    [[nodiscard]] bool parse(std::span<const u8> packet, Received& into) const;
    void hearOf(const Received& packet, NetTime now);
    void hasArrived(Sent& sent, NetTime now);
    void add(u16 number, bool is_last, std::span<const u8> bytes);
    void findLost(NetTime now);
    void isLost(Sent& sent, NetTime now);
    void forgetSent(NetTime now);
    /// Which packets have arrived here
    [[nodiscard]] Bytes makeAnswer();
    /// How long an answer may take until a packet counts as lost
    [[nodiscard]] f32 patience() const;

  private:
    const u64 token_;
    NetTime heard_;
    f32 ping_ = 0.0F;
    f32 swing_ = 0.0F;  // How much the ping changes
    bool has_ping_ = false;
    f32 loss_ = 0.0F;
    bool broken_ = false;
    usize most_ = MAX_SURE;

    // What we send
    std::deque<Bytes> loose_;
    std::deque<Piece> pieces_;  // From the oldest one that has not arrived
    u16 first_piece_ = 0;       // The number of that one
    usize waiting_ = 0;
    usize on_their_way_ = 0;
    f32 window_ = 32.0F;
    f32 calm_ = WINDOW;  // Above this window it grows slowly.
    NetTime shrunk_{};
    u16 next_packet_ = 0;
    std::deque<Sent> sent_;
    NetTime last_question_{};

    // What we hear
    bool has_heard_ = false;
    u16 newest_ = 0;
    std::bitset<HISTORY> before_newest_;  // Bit 0 is the one right before it
    std::array<usize, 3> heard_since_{};  // Packets, in the last flushes
    bool owes_answer_ = false;
    u16 next_piece_ = 0;
    std::map<u16, Piece> early_;  // By their number, while one before them is missing
    Bytes unfinished_;
    std::deque<Bytes> messages_;
};
}  // namespace mle

#pragma once

// How two sides find each other before they have a Connection. Only for NetServer and NetClient.
#include <array>
#include <string>

#include "NetLine.h"
#include "mle/utils/Archive.h"

namespace mle::net {
constexpr u32 PROTOCOL = 1;  ///< Another one cannot even read our messages.
constexpr auto TIMEOUT = 10s;
constexpr auto PAUSE = 1s;          ///< Between two updates. In a longer one this program itself has slept or loaded something, and the others are not silent.
constexpr usize HELLO_SIZE = 1000;  ///< No answer is longer. So nobody can use a server to send much to somebody else.
constexpr usize MAX_TEXT = 900;
constexpr int GOODBYES = 3;  ///< Packets, because nobody is there any more to send it again.

/// A packet that belongs to no connection. It begins with the token 0.
struct Handshake {
    enum class Kind : u8 {
        HELLO,      ///< Client: I want to join. `value` is what a CHALLENGE has said, or 0.
        CHALLENGE,  ///< Server: say hello again with this value, so I know that you are at this address. Also when that has changed later.
        ACCEPTED,   ///< Server: `value` is the token of our connection.
        REFUSED,    ///< Server: `text` says why.
    };
    u64 token = 0;
    Kind kind{};
    u32 protocol = PROTOCOL;
    u64 client = 0;  ///< A number that the client has thought of. Only somebody who has seen its packet can answer it.
    u64 value = 0;
    std::string text{};

    void fields(this auto& self, auto& archive) {
        archive(self.token, atMost(self.kind, Kind::REFUSED), self.protocol, self.client, self.value, atMost(self.text, HELLO_SIZE));
    }
};

/// The first byte of each message
enum class MessageKind : u8 {
    GAME,     ///< What the game has to say
    JOIN,     ///< Client: my content, and what the game says about its player
    WELCOME,  ///< Server: you are in.
    GOODBYE,  ///< Both: a text why
};

/// A number that nobody can guess, and not 0
[[nodiscard]] u64 secret();

/// Makes a value that only somebody at this address can know, and only for a while. So the server does not have to remember anybody who says hello.
class AddressProof final {
  public:
    [[nodiscard]] u64 of(const NetAddress& address, u64 client, NetTime now) const { return make(address, client, slotOf(now)); }
    [[nodiscard]] bool isRight(u64 value, const NetAddress& address, u64 client, NetTime now) const {
        return value == make(address, client, slotOf(now)) || value == make(address, client, slotOf(now) - 1);
    }
    /// SipHash-2-4. Without the key nobody can calculate or guess it, which is not true for the fast hashes of the engine.
    [[nodiscard]] static u64 sipHash(const std::array<u64, 2>& key, std::span<const u8> bytes);

  private:
    [[nodiscard]] static i64 slotOf(NetTime now) { return now.time_since_epoch() / TIMEOUT; }
    [[nodiscard]] u64 make(const NetAddress& address, u64 client, i64 slot) const;

    std::array<u64, 2> key_{secret(), secret()};
};

[[nodiscard]] Bytes makeMessage(MessageKind kind, std::span<const u8> content);
[[nodiscard]] Bytes makeMessage(MessageKind kind, std::string_view text);
}  // namespace mle::net

#pragma once

#include <memory>
#include <utility>
#include <vector>

#include "mle/net/BadLine.h"
#include "mle/net/Connection.h"
#include "mle/net/LocalLine.h"

namespace mle {
/// Two sides that talk over a bad line, 60 times per second of a clock that only runs in here.
struct TwoSides {
    static constexpr auto TURN = std::chrono::microseconds{16'667};
    static constexpr u64 TOKEN = 0x1234'5678'9ABC'DEF0;

    struct Side {
        std::unique_ptr<NetLine> line;
        Connection connection;
        std::vector<Bytes> got{};
        usize packets = 0;  // Sent
        usize bytes = 0;
        usize dropped = 0;  // Those that were wrong
    };

    NetTime now{std::chrono::hours{1}};
    Side a;
    Side b;

    explicit TwoSides(const BadLine::CI& line = {}) :
        TwoSides(LocalLine::pair(), line) {}

    void turn() {
        now += TURN;
        for (Side* side : {&a, &b}) {
            side->line->update(now);
            NetAddress from;
            Bytes packet;
            while (side->line->receive(from, packet)) {
                side->dropped += side->connection.receive(packet, now) ? 0 : 1;
            }
            while (auto message = side->connection.next()) {
                side->got.push_back(std::move(*message));
            }
        }
        for (Side* side : {&a, &b}) {
            side->connection.flush(now, [&](std::span<const u8> packet) {
                ++side->packets;
                side->bytes += packet.size();
                side->line->send({}, packet);
            });
        }
    }
    void run(std::chrono::microseconds time) {
        for (const NetTime end = now + time; now < end;) {
            turn();
        }
    }
    /// How long it takes until `done` says yes, at most `most`.
    template <typename Fn>
    f32 until(const Fn& done, std::chrono::seconds most) {
        const NetTime start = now;
        while (!done() && now - start < most) {
            turn();
        }
        return std::chrono::duration<f32>(now - start).count();
    }

  private:
    TwoSides(std::pair<std::unique_ptr<LocalLine>, std::unique_ptr<LocalLine>> lines, BadLine::CI line) :
        a{.line = std::make_unique<BadLine>(std::move(lines.first), line), .connection = Connection{TOKEN, now}},
        b{.line = std::make_unique<BadLine>(std::move(lines.second), other(line)), .connection = Connection{TOKEN, now}} {}

    static BadLine::CI other(BadLine::CI line) {
        ++line.seed;
        return line;
    }
};
}  // namespace mle

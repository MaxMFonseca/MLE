#include <gtest/gtest.h>

#include <algorithm>

#include "Unit/src/net/TwoSides.h"
#include "mle/utils/Archive.h"
#include "mle/utils/RNG.h"

using namespace mle;

namespace {
/// Somebody who knows the token and the format, and does not mean well
Bytes evilPacket(RNG& rng, u16& number, u16 last_answered) {
    Writer writer;
    number += as<u16>(rng.maybe(0.99F) ? 1 : rng.rngu(0, 1000));
    writer(TwoSides::TOKEN, rng.maybe(0.99F) ? number : as<u16>(number - rng.rngu(0, 1000)));
    const u8 answer = rng.maybe(0.7F) ? 0 : as<u8>(rng.rngu(0, 40));
    writer(answer);
    if (answer > 0) {
        writer(as<u16>(last_answered - rng.rngu(0, 100) + rng.rngu(0, 20)));  // Mostly of packets that were sent
    }
    for (int i = 0; i < answer - 1; ++i) {
        writer(as<u8>(rng.next()));
    }
    while (writer.bytes().size() < NetLine::MAX_PACKET && rng.maybe(0.8F)) {
        auto kind = as<u8>(rng.rngu(0, rng.maybe(0.01F) ? 255 : 3));
        kind = kind == 2 && writer.bytes().size() > 150 ? 3 : kind;  // No room for a whole piece
        writer(kind);
        if (kind >= 2) {
            writer(as<u16>(rng.maybe(0.5F) ? rng.next() : rng.rngu(0, 300)));
        }
        const auto size = as<u16>(kind == 2 ? 1024 : rng.rngu(0, std::min(NetLine::MAX_PACKET - writer.bytes().size(), usize{200})));
        if (kind != 0) {
            writer(rng.maybe(0.01F) ? as<u16>(rng.next()) : size);
            for (usize i = 0; i < size; ++i) {
                writer(as<u8>(i));
            }
        }
    }
    Bytes ret = writer.take();
    if (rng.maybe(0.1F) && !ret.empty()) {
        ret[rng.rngu(0, ret.size() - 1)] ^= as<u8>(1U << rng.rngu(0, 7));
    }
    if (rng.maybe(0.05F)) {
        ret.resize(rng.rngu(0, ret.size()));
    }
    return ret;
}
}  // namespace

TEST(RandomPackets, NeverBreakAConnectionOrTakeItsMemory) {
    for (u64 seed = 1; seed <= 6; ++seed) {
        RNG rng{seed};
        NetTime now{};
        Connection side{TwoSides::TOKEN, now};
        u16 number = 0;
        usize taken = 0;
        for (int i = 0; i < 20'000; ++i) {
            const Bytes packet = evilPacket(rng, number, side.next_packet_);
            taken += side.receive(packet, now) ? 1 : 0;
            if (i % 50 == 0) {
                side.send(packet, NetSend::SURE);
                now += TwoSides::TURN;
                side.flush(now, [](std::span<const u8> out) { ASSERT_LE(out.size(), NetLine::MAX_PACKET); });
                while (side.next()) {
                }
            }
            ASSERT_LE(side.early_.size(), 256);
            ASSERT_LE(side.unfinished_.size(), Connection::MAX_SURE);
            ASSERT_LE(side.on_their_way_, 256);
        }
        EXPECT_GT(taken, 4'000);
    }
}

TEST(RandomPackets, AMessageWithoutAnEndIsRefused) {
    TwoSides net;
    for (u32 i = 0; i < 5'000 && !net.a.connection.broken(); ++i) {
        Writer writer;
        writer(TwoSides::TOKEN, as<u16>(i), u8{0}, u8{2}, as<u16>(i), u16{1024});
        Bytes packet = writer.take();
        packet.resize(packet.size() + 1024);
        ASSERT_TRUE(net.a.connection.receive(packet, net.now));
    }
    EXPECT_TRUE(net.a.connection.broken());
    EXPECT_EQ(net.a.connection.unfinished_.capacity(), 0);
}

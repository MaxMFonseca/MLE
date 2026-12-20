#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "TwoSides.h"
#include "mle/utils/Archive.h"
#include "mle/utils/RNG.h"

using namespace mle;

namespace {
constexpr BadLine::CI BAD{.loss = 0.3F, .delay = 0.05F, .jitter = 0.05F, .twice = 0.1F, .seed = 7};

Bytes numbered(u32 number, usize size) {
    Bytes ret = toBytes(number);
    ret.resize(std::max(size, ret.size()), as<u8>(number));
    return ret;
}
u32 numberOf(const Bytes& message) {
    Reader reader{message};
    u32 ret = 0;
    reader(ret);
    return ret;
}
Bytes noise(usize size) {
    RNG rng{size};
    Bytes ret(size);
    std::ranges::generate(ret, [&] { return as<u8>(rng.next()); });
    return ret;
}
}  // namespace

TEST(Connection, SureMessagesArriveOnceAndInOrder) {
    TwoSides net{BAD};
    std::vector<Bytes> sent;
    for (u32 i = 0; i < 1000; ++i) {
        // Also empty ones, and some around the size of a piece and of a packet
        sent.push_back(i % 50 == 0 ? Bytes{} : numbered(i, i % 97 == 0 ? 900 + i : i % 60));
        net.a.connection.send(sent.back(), NetSend::SURE);
        net.b.connection.send(sent.back(), NetSend::SURE);
        net.turn();
    }
    net.until([&] { return net.a.got.size() >= sent.size() && net.b.got.size() >= sent.size(); }, 60s);
    net.run(2s);  // Nothing comes twice.
    EXPECT_EQ(net.a.got, sent);
    EXPECT_EQ(net.b.got, sent);
    EXPECT_EQ(net.a.connection.waiting(), 0);
}

TEST(Connection, LooseMessagesArriveAtMostOnceAndNeverWait) {
    TwoSides net{BAD};
    net.a.connection.send(noise(1'000'000), NetSend::SURE);
    std::map<u32, NetTime> sent_at;
    std::map<u32, usize> times;
    f32 longest = 0.0F;
    for (u32 i = 0; i < 1200; ++i) {
        sent_at[i] = net.now;
        net.a.connection.send(numbered(i, 40), NetSend::LOOSE);
        net.turn();
        for (const Bytes& message : std::exchange(net.b.got, {})) {
            if (message.size() == 40) {
                ++times[numberOf(message)];
                longest = std::max(longest, std::chrono::duration<f32>(net.now - sent_at[numberOf(message)]).count());
            }
        }
    }
    EXPECT_NEAR(as<f32>(times.size()) / 1200.0F, 0.7F, 0.06F);  // The line has lost the others.
    EXPECT_TRUE(std::ranges::all_of(times, [](const auto& one) { return one.second == 1; }));
    EXPECT_LT(longest, BAD.delay + BAD.jitter + 0.04F);
}

TEST(Connection, ALooseMessageThatIsTooLongIsLost) {
    TwoSides net;
    net.a.connection.send(noise(Connection::MAX_LOOSE), NetSend::LOOSE);
    net.a.connection.send(noise(Connection::MAX_LOOSE + 1), NetSend::LOOSE);
    net.run(1s);
    ASSERT_EQ(net.b.got.size(), 1);
    EXPECT_EQ(net.b.got[0], noise(Connection::MAX_LOOSE));
}

TEST(Connection, ALargeMessageArrivesInTime) {
    const Bytes world = noise(1'000'000);
    const auto seconds_with = [&](const BadLine::CI& line, f32& sent) {
        TwoSides net{line};
        net.a.connection.send(world, NetSend::SURE);
        const f32 ret = net.until([&] { return !net.b.got.empty(); }, 100s);
        EXPECT_TRUE(net.b.got.size() == 1 && net.b.got[0] == world);
        sent = as<f32>(net.a.bytes) / as<f32>(world.size());
        return ret;
    };
    f32 sent = 0.0F;
    EXPECT_LT(seconds_with({}, sent), 0.6F);
    EXPECT_LT(sent, 1.05F);
    EXPECT_LT(seconds_with({.loss = 0.05F, .delay = 0.05F, .jitter = 0.02F}, sent), 12.0F);
    EXPECT_LT(sent, 1.25F);
    // To the other side of the world: it must not send everything again and again because the answer takes longer than it thinks.
    EXPECT_LT(seconds_with({.delay = 0.4F}, sent), 15.0F);
    EXPECT_LT(sent, 1.25F);
}

TEST(Connection, ASlowLineIsNotFlooded) {
    TwoSides net{{.delay = 0.02F, .rate = 128'000.0F}};
    net.a.connection.send(noise(640'000), NetSend::SURE);
    u32 loose = 0;
    const f32 seconds = net.until(
        [&] {
            net.a.connection.send(numbered(++loose, 40), NetSend::LOOSE);
            return std::ranges::any_of(net.b.got, [](const Bytes& message) { return message.size() == 640'000; });
        },
        60s);
    EXPECT_LT(seconds, 5.0F * 1.6F);  // 5 seconds is what the line can do.
    EXPECT_GT(as<f32>(net.b.got.size()) / as<f32>(loose), 0.85F);
}

// Somebody else at home begins to watch a film.
TEST(Connection, ALineThatGetsSlowerIsNotFloodedForLong) {
    TwoSides net{{.delay = 0.02F, .rate = 2'000'000.0F}};
    for (int i = 0; i < 20; ++i) {
        net.a.connection.send(noise(1'000'000), NetSend::SURE);
    }
    net.run(2s);
    ASSERT_GT(net.b.got.size(), 1U);
    constexpr f32 RATE = 128'000.0F;
    net.a.line = std::make_unique<BadLine>(std::move(net.a.line), BadLine::CI{.rate = RATE});
    net.run(3s);  // Until it has noticed
    const usize before = net.a.bytes;
    net.run(10s);
    EXPECT_LT(as<f32>(net.a.bytes - before), 10.0F * RATE * 1.25F) << "The rest was for nothing.";
    EXPECT_GT(as<f32>(net.a.bytes - before), 10.0F * RATE * 0.8F);
}

TEST(Connection, NumbersStartAgainFromZero) {
    TwoSides net{{.loss = 0.1F, .delay = 0.03F, .jitter = 0.03F}};
    constexpr u32 COUNT = 70'000;  // More than 16 bits, for packets and for pieces
    std::vector<u32> sure;
    std::map<u32, usize> loose;
    const auto take = [&] {
        for (const Bytes& message : std::exchange(net.b.got, {})) {
            const u32 number = numberOf(message);
            if (message.size() == 5) {
                ++loose[number];
            } else {
                sure.push_back(number);
            }
        }
    };
    for (u32 i = 0; i < COUNT; ++i) {
        net.a.connection.send(numbered(i, 4), NetSend::SURE);
        net.a.connection.send(numbered(i, 5), NetSend::LOOSE);
        net.turn();
        take();
    }
    net.run(5s);
    take();
    ASSERT_EQ(sure.size(), COUNT);
    EXPECT_TRUE(std::ranges::is_sorted(sure));
    EXPECT_GT(loose.size(), COUNT * 85 / 100);
    EXPECT_TRUE(std::ranges::all_of(loose, [](const auto& one) { return one.second == 1; }));
}

TEST(Connection, ItIsHeardWithoutAMessage) {
    TwoSides net{{.delay = 0.05F}};
    net.run(10s);
    EXPECT_LT(std::chrono::duration<f32>(net.now - net.b.connection.heard()).count(), 0.2F);
    EXPECT_NEAR(net.a.connection.ping(), 0.1F, 0.04F);
    EXPECT_EQ(net.a.connection.loss(), 0.0F);
    EXPECT_LT(net.a.packets, 210);  // One question and one answer each 0.1 s, and no answers to answers
    EXPECT_LT(net.a.bytes, 10 * 1000);
    EXPECT_TRUE(net.a.got.empty() && net.b.got.empty());

    const NetTime last = net.b.connection.heard();
    net.a.line = std::move(LocalLine::pair().first);  // Pulls the plug.
    net.run(1s);
    EXPECT_LT(std::chrono::duration<f32>(net.b.connection.heard() - last).count(), 0.2F);
}

TEST(Connection, ItKnowsHowMuchGetsLost) {
    TwoSides net{{.loss = 0.2F, .delay = 0.03F}};
    for (int i = 0; i < 1200; ++i) {
        net.a.connection.send(numbered(1, 4), NetSend::LOOSE);
        net.turn();
    }
    EXPECT_NEAR(net.a.connection.loss(), 0.2F, 0.12F);
}

TEST(Connection, AHitchIsNoLoss) {
    TwoSides net{{.delay = 0.002F}};
    for (int i = 0; i < 600; ++i) {
        net.a.connection.send(numbered(1, 4), NetSend::LOOSE);
        net.a.connection.send(numbered(2, 4), NetSend::SURE);
        if (i % 120 > 30) {
            net.turn();
            continue;
        }
        net.now += TwoSides::TURN;  // The other side loads something for half a second.
        net.a.connection.flush(net.now, [&](std::span<const u8> packet) { net.a.line->send({}, packet); });
    }
    net.run(5s);
    EXPECT_EQ(net.a.connection.loss(), 0.0F);
    EXPECT_EQ(net.b.got.size(), 1200);
    EXPECT_EQ(net.a.connection.on_their_way_, 0);
    EXPECT_EQ(net.a.connection.waiting(), 0);
}

TEST(Connection, AnAnswerThatGetsLostIsGivenAgain) {
    TwoSides net;
    net.a.connection.send(noise(60'000), NetSend::SURE);
    net.turn();
    NetAddress from;
    Bytes packet;
    net.now += TwoSides::TURN;
    net.b.line->update(net.now);
    net.a.line->update(net.now);
    while (net.b.line->receive(from, packet)) {
        net.b.connection.receive(packet, net.now);
    }
    net.b.connection.flush(net.now, [](std::span<const u8>) {});  // Lost
    net.b.connection.send(numbered(1, 4), NetSend::LOOSE);
    net.run(1s);
    EXPECT_LT(net.a.bytes, 66'000);  // Nothing had to go twice.
}

TEST(Connection, ItGoesOnAfterAGap) {
    TwoSides net;
    std::vector<Bytes> sent;
    for (u32 i = 0; i < 900; ++i) {
        sent.push_back(numbered(i, 1500));
        net.a.connection.send(sent.back(), NetSend::SURE);
        if (i < 300 || i > 600) {
            net.turn();
            continue;
        }
        net.now += TwoSides::TURN;  // For 5 seconds, nothing arrives in either direction.
        net.a.connection.flush(net.now, [](std::span<const u8>) {});
        net.b.connection.flush(net.now, [](std::span<const u8>) {});
    }
    net.run(5s);
    EXPECT_TRUE(net.b.got == sent);
    EXPECT_EQ(net.a.connection.on_their_way_, 0);
}

TEST(Connection, TheLongestMessage) {
    TwoSides net;
    const Bytes longest = noise(Connection::MAX_SURE);
    net.a.connection.send(longest, NetSend::SURE);
    net.until([&] { return !net.b.got.empty(); }, 20s);
    ASSERT_EQ(net.b.got.size(), 1);
    EXPECT_TRUE(net.b.got[0] == longest);
    net.b.connection.limit(1000);
    net.a.connection.send(noise(1001), NetSend::SURE);
    net.run(1s);
    EXPECT_TRUE(net.b.connection.broken());
}

TEST(Connection, WrongPacketsChangeNothing) {
    const NetTime now{std::chrono::hours{1}};
    const auto packet_of = [&](Connection& from) {
        Bytes ret;
        from.flush(now, [&](std::span<const u8> packet) { ret.assign(packet.begin(), packet.end()); });
        return ret;
    };
    Connection sender{1, now};
    sender.send(numbered(5, 100), NetSend::SURE);
    sender.send(numbered(6, 100), NetSend::LOOSE);
    const Bytes good = packet_of(sender);

    Connection reader{1, now};
    for (usize size = 0; size < good.size(); ++size) {
        if (size != 11 && size != 114) {  // There one part ends and the next one begins. No network cuts a packet.
            ASSERT_FALSE(reader.receive(std::span{good}.first(size), now + 1s)) << size;
        }
    }
    Connection stranger{2, now};
    stranger.send(numbered(5, 100), NetSend::SURE);
    EXPECT_FALSE(reader.receive(packet_of(stranger), now + 1s));
    // It says that it has got a packet that nobody has sent.
    Connection liar{1, now};
    Connection other{1, now};
    other.send({}, NetSend::LOOSE);
    ASSERT_TRUE(liar.receive(packet_of(other), now));
    liar.send(numbered(7, 100), NetSend::SURE);
    EXPECT_FALSE(reader.receive(packet_of(liar), now + 1s));

    EXPECT_EQ(reader.heard(), now);
    EXPECT_EQ(reader.next(), std::nullopt);
    EXPECT_TRUE(reader.receive(good, now + 2s));
    EXPECT_EQ(reader.next(), numbered(6, 100));
    EXPECT_EQ(reader.next(), numbered(5, 100));
    EXPECT_FALSE(reader.receive(good, now + 3s));  // Once more
    EXPECT_EQ(reader.next(), std::nullopt);
}

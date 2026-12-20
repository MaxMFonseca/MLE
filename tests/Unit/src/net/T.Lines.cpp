#include <gtest/gtest.h>

#include <chrono>
#include <thread>

#include "mle/net/BadLine.h"
#include "mle/net/LocalLine.h"
#include "mle/net/UdpLine.h"

using namespace mle;

namespace {
/// A real network needs a moment, also inside of one computer.
bool receives(NetLine& line, NetAddress& from, Bytes& packet) {
    for (const auto end = NetClock::now() + 5s; NetClock::now() < end; std::this_thread::sleep_for(1ms)) {
        if (line.receive(from, packet)) {
            return true;
        }
    }
    return false;
}
NetAddress address(const std::string& text, u16 port) {
    return NetAddress::find(text, port).value_or(NetAddress{});
}
}  // namespace

TEST(NetAddress, FindsWhatAPlayerTypes) {
    EXPECT_EQ(toText(address("192.168.0.7", 7777)), "192.168.0.7:7777");
    EXPECT_EQ(toText(address("192.168.0.7:80", 7777)), "192.168.0.7:80");
    EXPECT_EQ(toText(address(" 192.168.0.7:80\n", 7777)), "192.168.0.7:80");
    EXPECT_EQ(toText(address("::1", 7777)), "[::1]:7777");
    EXPECT_EQ(toText(address("[fe80::12]:80", 7777)), "[fe80::12]:80");
    EXPECT_EQ(address("127.0.0.1", 1), address("127.0.0.1:1", 7777));
    EXPECT_NE(address("127.0.0.1", 1), address("127.0.0.1", 2));
    for (const char* wrong : {"", ":80", "192.168.0.7:", "192.168.0.7:0", "192.168.0.7:65536", "192.168.0.7:8x", "[::1", "a b", "no.such.name.invalid"}) {
        EXPECT_FALSE(NetAddress::find(wrong, 7777).has_value()) << wrong;
    }
}

TEST(UdpLine, CarriesPacketsBothWays) {
    auto server = UdpLine::open(0);
    ASSERT_TRUE(server.has_value());
    const u16 port = (*server)->port();
    ASSERT_NE(port, 0);
    for (const char* host : {"127.0.0.1", "::1"}) {
        auto client = UdpLine::open(0);
        ASSERT_TRUE(client.has_value());
        const Bytes question(NetLine::MAX_PACKET, 7);
        (*client)->send(address(host, port), question);
        NetAddress from;
        Bytes packet;
        ASSERT_TRUE(receives(**server, from, packet)) << host;
        EXPECT_EQ(packet, question);
        EXPECT_EQ(from, address(host, (*client)->port()));
        (*server)->send(from, Bytes{1, 2});
        ASSERT_TRUE(receives(**client, from, packet)) << host;
        EXPECT_EQ(packet, (Bytes{1, 2}));
        EXPECT_EQ(from, address(host, port));
        EXPECT_FALSE((*client)->receive(from, packet));
    }
}

TEST(UdpLine, SaysWhenAPortIsInUse) {
    const auto first = UdpLine::open(0);
    ASSERT_TRUE(first.has_value());
    const auto second = UdpLine::open((*first)->port());
    ASSERT_FALSE(second.has_value());
    EXPECT_EQ(second.error(), Result::FAILED_TO_OPEN);
}

TEST(UdpLine, NobodyThereIsNoMistake) {
    auto gone = UdpLine::open(0);
    auto line = UdpLine::open(0);
    ASSERT_TRUE(gone.has_value() && line.has_value());
    const NetAddress nobody = address("127.0.0.1", (*gone)->port());
    gone->reset();
    NetAddress from;
    Bytes packet;
    for (int i = 0; i < 20; ++i) {
        (*line)->send(nobody, Bytes{1});
        EXPECT_FALSE((*line)->receive(from, packet));
    }
    (*line)->send(address("127.0.0.1", (*line)->port()), Bytes{5});  // It still works.
    EXPECT_TRUE(receives(**line, from, packet));
}

TEST(BadLine, DoesWhatItIsAskedFor) {
    constexpr int COUNT = 4'000;
    constexpr BadLine::CI BAD{.loss = 0.2F, .delay = 0.1F, .jitter = 0.05F, .twice = 0.1F, .seed = 3};
    auto [near, far] = LocalLine::pair();
    BadLine line{std::move(near), BAD};
    const NetTime start{std::chrono::hours{1}};
    line.update(start);
    for (int i = 0; i < COUNT; ++i) {
        line.send({}, Bytes{as<u8>(i)});
    }
    NetAddress from;
    Bytes packet;
    usize got = 0;
    usize in_order = 0;
    u8 last = 0;
    const auto take = [&] {
        while (far->receive(from, packet)) {
            ++got;
            in_order += packet[0] == as<u8>(last + 1) ? 1 : 0;
            last = packet[0];
        }
    };
    line.update(start + 99ms);
    take();
    EXPECT_EQ(got, 0);
    line.update(start + 125ms);
    take();
    EXPECT_NEAR(got, COUNT * 0.8 * 1.1 / 2, COUNT * 0.04);
    line.update(start + 151ms);
    take();
    EXPECT_NEAR(got, COUNT * 0.8 * 1.1, COUNT * 0.03);
    EXPECT_LT(in_order, got / 10);
}

TEST(LocalLine, NobodyAtTheOtherEndTakesNoMemory) {
    auto [near, far] = LocalLine::pair();
    for (int i = 0; i < 100'000; ++i) {
        near->send({}, Bytes(NetLine::MAX_PACKET));
    }
    NetAddress from;
    Bytes packet;
    usize got = 0;
    while (far->receive(from, packet)) {
        ++got;
    }
    EXPECT_GE(got, 1'000);
    EXPECT_LE(got, 5'000);
}

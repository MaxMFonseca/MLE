#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <string>
#include <vector>

#include "Internet.h"
#include "mle/net/Handshake.h"
#include "mle/net/NetClient.h"
#include "mle/net/NetServer.h"

using namespace mle;

namespace {
using enum NetClient::State;
constexpr NetAddress SERVER{.port = 1};
constexpr NetAddress VICTIM{.ip = {7}, .port = 77};
const NetContent CONTENT{.parts = {{.name = "game", .version = "1.0"}, {.name = "mods/bob", .version = "2", .hash = 5}}};

Bytes bytesOf(std::string_view text) {
    return {text.begin(), text.end()};
}

class JoiningTest : public ::testing::Test {
  protected:
    struct Player {
        std::unique_ptr<NetClient> client;
        std::vector<Bytes> got{};
    };

    Internet net_;
    BadLine::CI bad_{};
    NetTime now_{std::chrono::hours{1}};
    std::unique_ptr<NetServer> server_;
    std::vector<Player> players_;
    std::vector<NetEvent> events_;

    void serve(u32 max_peers = 6) {
        NetServer::CI ci{.content = CONTENT, .max_peers = max_peers};
        ci.lines.push_back(net_.line(SERVER, bad_));
        server_ = std::make_unique<NetServer>(std::move(ci));
    }
    NetClient& join(std::string_view name, const NetContent& content = CONTENT) {
        const auto port = as<u16>(100 + players_.size());
        players_.push_back({.client = std::make_unique<NetClient>(NetClient::CI{
                                .line = net_.line({.ip = {as<u8>(port)}, .port = port}, bad_), .server = SERVER, .content = content, .about = bytesOf(name)})});
        return *players_.back().client;
    }
    void turn() {
        now_ += 16'667us;
        if (server_) {
            std::ranges::copy(server_->update(now_), std::back_inserter(events_));
            server_->flush(now_);
        }
        for (auto& [client, got] : players_) {
            std::ranges::copy(client->update(now_), std::back_inserter(got));
            client->flush(now_);
        }
    }
    void run(std::chrono::milliseconds time) {
        for (const NetTime end = now_ + time; now_ < end;) {
            turn();
        }
    }
    [[nodiscard]] std::vector<NetEvent> events(NetEvent::Type type) const {
        std::vector<NetEvent> ret;
        std::ranges::copy_if(events_, std::back_inserter(ret), [&](const NetEvent& event) { return event.type == type; });
        return ret;
    }
};
}  // namespace

TEST_F(JoiningTest, TheyTalkAlsoOverABadLine) {
    bad_ = {.loss = 0.3F, .delay = 0.05F, .jitter = 0.05F, .twice = 0.1F};
    serve();
    for (const char* name : {"Ada", "Bea", "Cleo"}) {
        join(name);
    }
    run(8s);
    const auto joined = events(NetEvent::Type::JOINED);
    ASSERT_EQ(joined.size(), 3);
    EXPECT_EQ(server_->peers(), 3);
    for (auto& [client, got] : players_) {
        ASSERT_EQ(client->state(), JOINED);
        client->send(bytesOf("hello"), NetSend::SURE);
    }
    for (const NetEvent& event : joined) {
        server_->send(event.peer, event.bytes, NetSend::SURE);
    }
    run(5s);
    const auto messages = events(NetEvent::Type::MESSAGE);
    ASSERT_EQ(messages.size(), 3);
    EXPECT_TRUE(std::ranges::all_of(messages, [](const NetEvent& event) { return event.bytes == bytesOf("hello"); }));
    EXPECT_EQ(players_[0].got, (std::vector<Bytes>{bytesOf("Ada")}));  // Each hears what is for it.
    EXPECT_EQ(players_[2].got, (std::vector<Bytes>{bytesOf("Cleo")}));
    EXPECT_NEAR(server_->ping(joined[0].peer), 0.18F, 0.08F);  // 0.1 to 0.2 s on the way, and some answers get lost
    EXPECT_TRUE(events(NetEvent::Type::LEFT).empty());
}

TEST_F(JoiningTest, OtherContentIsRefusedWithItsNames) {
    serve();
    auto other = CONTENT;
    other.parts[1].hash = 6;
    join("Ada", other);
    run(1s);
    EXPECT_EQ(players_[0].client->state(), GONE);
    EXPECT_NE(players_[0].client->reason().find("mods/bob 2 has other files"), std::string::npos) << players_[0].client->reason();
    EXPECT_TRUE(events_.empty());  // The game never hears of it.
}

TEST_F(JoiningTest, AFullGameSaysSo) {
    serve(2);
    join("Ada");
    join("Bea");
    run(1s);
    join("Cleo");
    run(1s);
    EXPECT_EQ(players_[2].client->state(), GONE);
    EXPECT_EQ(players_[2].client->reason(), "The game is full");
    EXPECT_EQ(server_->peers(), 2);
    players_[0].client->leave();
    run(1s);
    join("Cleo");
    run(1s);
    EXPECT_EQ(players_[3].client->state(), JOINED);
}

TEST_F(JoiningTest, WhoVanishesLeavesOnce) {
    serve();
    join("Ada");
    run(1s);
    net_.is_out = true;
    run(9s);
    EXPECT_TRUE(events(NetEvent::Type::LEFT).empty());
    EXPECT_EQ(players_[0].client->state(), JOINED);
    run(2s);
    ASSERT_EQ(events(NetEvent::Type::LEFT).size(), 1);
    EXPECT_EQ(players_[0].client->state(), GONE);
    EXPECT_EQ(players_[0].client->reason(), "The connection to the server was lost");
    net_.is_out = false;
    run(20s);
    EXPECT_EQ(events(NetEvent::Type::LEFT).size(), 1);
}

TEST_F(JoiningTest, TheSamePlayerCanComeBackBeforeTheOldConnectionEnds) {
    serve(1);
    join("Ada");
    run(1s);
    players_[0].client->line_ = net_.line({.port = 999});  // Nothing gets out any more.
    players_[0].client->leave();
    run(4s);
    join("Ada");
    run(1s);
    EXPECT_EQ(players_[1].client->state(), JOINED);
    ASSERT_EQ(events_.size(), 3);
    EXPECT_EQ(events_[1].type, NetEvent::Type::LEFT);  // Never two in a game for one
    EXPECT_EQ(events_[1].peer, events_[0].peer);
    EXPECT_EQ(events_[2].type, NetEvent::Type::JOINED);
    EXPECT_NE(events_[2].peer, events_[0].peer);
}

TEST_F(JoiningTest, EachWayToEndIsTold) {
    serve();
    join("Ada");
    join("Bea");
    join("Cleo");
    run(1s);
    const auto joined = events(NetEvent::Type::JOINED);
    ASSERT_EQ(joined.size(), 3);
    server_->kick(joined[0].peer, "No cheating");
    server_->send(joined[0].peer, bytesOf("too late"), NetSend::SURE);
    players_[1].client->leave();
    run(1s);
    const auto left = events(NetEvent::Type::LEFT);
    ASSERT_EQ(left.size(), 2);  // For both, also for the one that was kicked
    EXPECT_EQ(players_[0].client->state(), GONE);
    EXPECT_EQ(players_[0].client->reason(), "No cheating");
    EXPECT_TRUE(players_[0].got.empty());
    server_.reset();
    run(1s);
    EXPECT_EQ(players_[2].client->state(), GONE);
    EXPECT_EQ(players_[2].client->reason(), "The server has ended");
}

TEST_F(JoiningTest, AGoodbyeThatGetsLostIsSaidAgain) {
    serve();
    join("Ada");
    run(1s);
    net_.is_out = true;
    server_->kick(events_.at(0).peer, "No cheating");
    run(1s);
    net_.is_out = false;
    run(1s);
    EXPECT_EQ(players_[0].client->reason(), "No cheating");
}

TEST_F(JoiningTest, NobodyAnswers) {
    join("Ada");
    run(4s);
    EXPECT_EQ(players_[0].client->state(), CONNECTING);
    run(2s);
    EXPECT_EQ(players_[0].client->state(), GONE);
    EXPECT_NE(players_[0].client->reason().find("Nobody answers"), std::string::npos);
}

TEST_F(JoiningTest, AFalseAddressGetsNoConnectionAndNoFlood) {
    serve();
    Internet::Line liar{net_, VICTIM};
    usize sent = 0;
    for (u64 i = 1; i <= 200; ++i) {
        net::Handshake hello{.kind = net::Handshake::Kind::HELLO, .client = i / 2, .value = i};
        hello.text.resize(net::HELLO_SIZE - toBytes(hello).size());
        liar.send(SERVER, toBytes(hello));
        sent += net::HELLO_SIZE;
        hello.text.clear();  // A short one gets no answer at all.
        liar.send(SERVER, toBytes(hello));
    }
    run(1s);
    EXPECT_TRUE(server_->peers_.empty());
    EXPECT_LT(net_.bytes[VICTIM], sent / 10);
    join("Ada");  // And others can still join.
    run(1s);
    EXPECT_EQ(players_[0].client->state(), JOINED);
}

TEST_F(JoiningTest, ANewAddressKeepsItsConnection) {
    serve();
    join("Ada");
    run(1s);
    players_[0].client->line_ = net_.line({.port = 555});  // The router has forgotten the old one.
    players_[0].client->send(bytesOf("still here"), NetSend::SURE);
    run(1s);
    server_->send(events_.at(0).peer, bytesOf("good"), NetSend::SURE);
    run(12s);
    EXPECT_EQ(players_[0].client->state(), JOINED);
    EXPECT_EQ(events(NetEvent::Type::MESSAGE).size(), 1);
    EXPECT_EQ(players_[0].got, (std::vector<Bytes>{bytesOf("good")}));
}

TEST_F(JoiningTest, AnOldGameIsToldSo) {
    serve();
    Internet::Line old{net_, {.port = 50}};
    net::Handshake hello{.kind = net::Handshake::Kind::HELLO, .protocol = net::PROTOCOL + 1, .client = 9};
    hello.text.resize(net::HELLO_SIZE - toBytes(hello).size());
    old.send(SERVER, toBytes(hello));
    turn();
    NetAddress from;
    Bytes packet;
    ASSERT_TRUE(old.receive(from, packet));
    const auto answer = fromBytes<net::Handshake>(packet);
    ASSERT_TRUE(answer.has_value());
    EXPECT_EQ(answer->kind, net::Handshake::Kind::REFUSED);
}

TEST_F(JoiningTest, NobodyCanSendAGameToAStranger) {
    serve();
    auto other = CONTENT;
    other.parts[1].name = std::string(800, 'x');  // So the refusal is long.
    join("Ada");
    join("Bea", other);
    run(1s);
    ASSERT_EQ(players_[0].client->state(), JOINED);
    ASSERT_EQ(players_[1].client->state(), GONE);
    Internet::Line liar{net_, VICTIM};
    usize sent = 0;
    for (int i = 0; i < 600; ++i) {
        for (auto& [token, peer] : server_->peers_) {
            Writer writer;
            writer(token, as<u16>(40'000 + i), u8{0});
            liar.send(SERVER, writer.bytes());
            sent += writer.bytes().size();
        }
        server_->send(1, Bytes(1000), NetSend::LOOSE);
        turn();
    }
    EXPECT_LT(net_.bytes[VICTIM], 6'000);
    EXPECT_LT(net_.bytes[VICTIM], sent);
    EXPECT_GT(players_[0].got.size(), 550);  // It still gets everything.
}

TEST_F(JoiningTest, OneComputerCannotTakeAllPlaces) {
    serve();
    // Connections that never say what they want
    std::vector<Player> silent;
    for (u16 i = 0; i < 100; ++i) {
        silent.push_back({.client = std::make_unique<NetClient>(NetClient::CI{.line = net_.line({.ip = {9}, .port = as<u16>(1000 + i)}), .server = SERVER})});
        silent.back().client->join_.clear();
    }
    const auto turns = [&](int count) {
        for (int i = 0; i < count; ++i) {
            for (auto& [client, got] : silent) {
                (void)client->update(now_);
                client->flush(now_);
            }
            turn();
        }
    };
    turns(60);
    EXPECT_EQ(server_->peers_.size(), 8);
    EXPECT_EQ(std::ranges::count(silent, GONE, [](const Player& one) { return one.client->state(); }), 92);
    join("Ada");
    turns(60);
    EXPECT_EQ(players_[0].client->state(), JOINED);
    turns(1300);  // And they do not stay forever.
    EXPECT_EQ(server_->peers_.size(), 1);
    EXPECT_EQ(server_->peers(), 1);
}

TEST_F(JoiningTest, ManyComputersCannotTakeAllPlacesEither) {
    serve();
    std::vector<Player> silent;
    for (u16 i = 0; i < 200; ++i) {
        silent.push_back(
            {.client = std::make_unique<NetClient>(NetClient::CI{.line = net_.line({.ip = {9, as<u8>(i)}, .port = as<u16>(1000 + i)}), .server = SERVER})});
        silent.back().client->join_.clear();
    }
    for (int i = 0; i < 120; ++i) {
        for (auto& [client, got] : silent) {
            (void)client->update(now_);
            client->flush(now_);
        }
        if (i == 60) {
            join("Ada");
        }
        turn();
        EXPECT_LE(server_->peers_.size(), 65);
    }
    EXPECT_EQ(players_[0].client->state(), JOINED);
}

TEST_F(JoiningTest, APauseOfTheServerIsNoSilence) {
    serve(2);
    join("Ada");
    join("Bea");
    run(1s);
    now_ += 15s;  // It loads something, and nobody plays in this time.
    run(1s);
    EXPECT_EQ(server_->peers(), 2);
    EXPECT_EQ(players_[0].client->state(), JOINED);
    join("Cleo");
    now_ += 4s;
    run(1s);
    EXPECT_EQ(server_->peers(), 2);
    EXPECT_EQ(players_[2].client->reason(), "The game is full");  // Nobody lost a place.
    EXPECT_TRUE(events(NetEvent::Type::LEFT).empty());
}

TEST_F(JoiningTest, WhoComesBackTooLateIsToldSo) {
    serve();
    join("Ada");
    run(1s);
    for (int i = 0; i < 12 * 60; ++i) {  // Only the player's computer stands still.
        now_ += 16'667us;
        (void)server_->update(now_);
        server_->flush(now_);
    }
    run(1s);
    EXPECT_EQ(players_[0].client->state(), GONE);
    EXPECT_EQ(players_[0].client->reason(), "The connection was lost");
}

TEST(AddressProof, NobodyCanGuessIt) {
    std::array<u8, 15> text{};
    std::ranges::iota(text, u8{0});
    EXPECT_EQ(net::AddressProof::sipHash({0x0706050403020100, 0x0f0e0d0c0b0a0908}, text), 0xa129ca6149be45e5);  // From the paper

    const net::AddressProof proof;
    const NetTime now{1h};
    const u64 value = proof.of(VICTIM, 5, now);
    EXPECT_TRUE(proof.isRight(value, VICTIM, 5, now + 9s));
    EXPECT_FALSE(proof.isRight(value, VICTIM, 5, now + 21s));
    EXPECT_FALSE(proof.isRight(value, SERVER, 5, now));
    EXPECT_FALSE(proof.isRight(value, VICTIM, 6, now));
    EXPECT_FALSE(net::AddressProof{}.isRight(value, VICTIM, 5, now));
}

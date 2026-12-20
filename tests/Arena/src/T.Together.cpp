#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

#include "../../Unit/src/net/Internet.h"
#include "EngineTest.h"
#include "Host.h"
#include "Visit.h"
#include "mle/client/Client.h"
#include "mle/net/LocalLine.h"

namespace arena {
namespace {
constexpr NetAddress SERVER{.ip = {1}, .port = 7777};

/// A server and some players, each on another computer. Time goes as fast as it can.
class TogetherTest : public EngineTest {
  protected:
    void SetUp() override {
        content_ = Content::read(Client::i().lua());
        ASSERT_TRUE(content_.has_value());
    }
    void serve(const Path& record = {}) {
        Host::CI ci{.content = *content_, .seed = 5, .record = record};
        ci.net.lines.push_back(net_.line(SERVER, bad_));
        host_ = std::make_unique<Host>(std::move(ci));
    }
    /// In the same program as the server, like somebody who plays alone
    Visit& playAlone() {
        auto [here, there] = LocalLine::pair();
        Host::CI host{.content = *content_, .seed = 5};
        host.net.lines.push_back(std::move(there));
        host_ = std::make_unique<Host>(std::move(host));
        visits_.push_back(std::make_unique<Visit>(Visit::CI{.net = {.line = std::move(here)}, .content = &*content_, .is_near = true}));
        orders_.emplace_back();
        return *visits_.back();
    }
    Visit& join() {
        const auto number = as<u8>(visits_.size());
        Visit::CI ci{.net = {.line = net_.line({.ip = {2, number}, .port = as<u16>(1000 + number)}, bad_), .server = SERVER}, .content = &*content_};
        visits_.push_back(std::make_unique<Visit>(std::move(ci)));
        orders_.emplace_back();
        return *visits_.back();
    }
    void turn() {
        for (usize i = 0; i < visits_.size(); ++i) {
            visits_[i]->send(orders_[i], now_);
        }
        if (host_) {
            host_->step(now_);
        }
        std::ranges::for_each(visits_, [&](const auto& visit) { visit->hear(now_); });
        now_ += std::chrono::microseconds(16'667);
    }
    void run(f32 seconds) {
        for (int i = 0; i < as<int>(seconds / STEP); ++i) {
            turn();
        }
    }
    [[nodiscard]] Fight& fight() const { return *host_->session_.fight_; }
    /// How a player sees somebody
    static const Seen* find(const Visit& visit, u64 id) {
        const auto found = std::ranges::find(visit.seen(), id, &Seen::id);
        return found == visit.seen().end() ? nullptr : &*found;
    }

    static constexpr f32 STEP = 1.0F / 60.0F;
    Internet net_;
    BadLine::CI bad_{.loss = 0.05F, .delay = 0.05F, .jitter = 0.01F};  // 100 ms there and back
    NetTime now_{std::chrono::seconds(10)};
    std::optional<Content> content_;
    std::unique_ptr<Host> host_;
    std::vector<std::unique_ptr<Visit>> visits_;
    std::vector<Order> orders_;
};
}  // namespace

TEST_F(TogetherTest, TwoSeeTheSameFight) {
    content_->rules.waves.pause = 1000.0F;  // No enemies
    serve();
    Visit& ada = join();
    Visit& bob = join();
    run(2.0F);
    ASSERT_TRUE(ada.isThere());
    ASSERT_TRUE(bob.isThere());
    ASSERT_NE(ada.player().id, bob.player().id);
    ASSERT_EQ(ada.seen().size(), 2);
    EXPECT_EQ(ada.seen()[0].color, 0);
    EXPECT_EQ(ada.seen()[1].color, 1) << "Bob has another color.";
    EXPECT_EQ(find(bob, ada.player().id)->color, 0);

    // The own character obeys at once, and never jumps.
    const vec2f start = ada.pos();
    orders_[0].move = {1, 0};
    turn();
    EXPECT_GT(ada.pos().x, start.x + 0.01F);
    const Seen* const early = find(bob, ada.player().id);
    ASSERT_NE(early, nullptr);
    EXPECT_NEAR(early->pos.x, start.x, 0.01F) << "Bob hears of it later.";
    f32 most = 0.0F;
    for (int i = 0; i < 240; ++i) {
        orders_[0].move = {i % 80 < 40 ? 1 : -1, 0.3F};
        const vec2f before = ada.pos();
        turn();
        most = std::max(most, glm::distance(before, ada.pos()));
    }
    EXPECT_LT(most, content_->rules.player.speed * STEP * 1.8F);

    // When they stand still, everybody agrees.
    orders_[0] = {};
    run(1.0F);
    const Player& real = fight().players_[0];
    EXPECT_LT(glm::distance(ada.pos(), real.pos), 0.01F);
    const Seen* const late = find(bob, ada.player().id);
    ASSERT_NE(late, nullptr);
    EXPECT_LT(glm::distance(late->pos, real.pos), 0.01F);
}

// Alone, everything is there in the same step, also what the own side cannot know: somebody who stands in the way.
TEST_F(TogetherTest, AloneThereIsNoDelay) {
    content_->rules.waves = {.first = 3, .more = 1, .most = 6, .pause = 0.2F, .heal = 20.0F};
    content_->rules.player.health = 100'000.0F;
    Visit& me = playAlone();
    run(0.3F);
    ASSERT_TRUE(me.isThere());
    RNG rng{4};
    f32 shakes = 0.0F;
    f32 felt = 0.0F;
    for (int i = 0; i < 1500; ++i) {
        if (i % 40 == 0) {
            const auto& enemies = fight().enemies();
            const vec2f to = enemies.empty() ? vec2f{1, 0} : enemies.front().pos - me.pos();
            orders_[0] = {.move = glm::length(to) > 0.1F ? glm::normalize(to) : vec2f{0.0F}, .aim = me.pos() + to, .attack = rng.rngi(0, 1) == 1};
        }
        turn();
        shakes += fight().shake();
        felt += me.takeShake();
        ASSERT_EQ(me.pos(), fight().players_[0].pos) << i;
        ASSERT_GE(me.seen().size(), 1 + fight().enemies().size()) << i;  // Those that are gone stay for a moment, below the ground.
        for (const Enemy& enemy : fight().enemies()) {
            const Seen* const seen = find(me, enemy.id);
            ASSERT_NE(seen, nullptr) << i;
            ASSERT_LT(glm::distance(seen->pos, enemy.pos), 1e-4F) << i;
            ASSERT_EQ(seen->act, enemy.act) << i;
        }
    }
    EXPECT_GT(shakes, 0.5F);
    EXPECT_FLOAT_EQ(felt, shakes) << "Each blow only once";
}

TEST_F(TogetherTest, EveryPressCountsOnce) {
    content_->rules.waves.pause = 1000.0F;
    bad_.loss = 0.1F;
    serve();
    Visit& ada = join();
    run(1.0F);
    for (int i = 0; i < 20; ++i) {
        orders_[0].attack = true;
        turn();
        orders_[0].attack = false;
        run(1.0F);
        const vec2f before = ada.pos();
        orders_[0].dash = true;
        turn();
        orders_[0].dash = false;
        run(1.1F);
        EXPECT_NEAR(glm::distance(before, ada.pos()), glm::distance(before, fight().players_[0].pos), 0.02F);
        EXPECT_GT(glm::distance(before, ada.pos()), 0.5F) << i;
        fight().players_[0].pos = {};
        run(0.5F);
    }
    EXPECT_EQ(fight().players_[0].attacks, 20);
    EXPECT_EQ(ada.player().attacks, 20);
}

TEST_F(TogetherTest, BlowsHitWhatOneSees) {
    content_->rules.waves = {.first = 6, .more = 0, .most = 6, .pause = 0.5F, .heal = 0.0F};
    content_->rules.player.damage = 1000.0F;
    content_->rules.player.health = 100'000.0F;
    serve();
    Visit& ada = join();
    Visit& bob = join();
    run(1.0F);
    for (int i = 0; i < 60 * 60 && ada.state().kills < 6; ++i) {
        for (usize n = 0; n < 2; ++n) {  // Each goes for the nearest enemy that it sees.
            const Visit& me = *visits_[n];
            const Seen* near = nullptr;
            for (const Seen& who : me.seen()) {
                if (who.kind != 0 && who.act != Act::DEATH && (near == nullptr || glm::distance(who.pos, me.pos()) < glm::distance(near->pos, me.pos()))) {
                    near = &who;
                }
            }
            orders_[n] = {};
            if (near != nullptr) {
                const vec2f to = near->pos - me.pos();
                orders_[n] = {.move = glm::length(to) > 1.2F ? glm::normalize(to) : vec2f{0.0F}, .aim = near->pos, .attack = glm::length(to) < 1.6F};
            }
        }
        turn();
    }
    EXPECT_GE(ada.state().kills, 6);
    run(0.5F);
    EXPECT_EQ(ada.state().kills, bob.state().kills);
    EXPECT_EQ(ada.state().kills, fight().kills());
}

TEST_F(TogetherTest, WhoLeavesIsGoneAndTheOthersFightOn) {
    content_->rules.waves.pause = 1000.0F;
    serve();
    Visit& ada = join();
    join();
    run(1.5F);
    ASSERT_EQ(ada.seen().size(), 2);
    visits_.pop_back();
    orders_.pop_back();
    run(1.5F);
    EXPECT_EQ(fight().players().size(), 1);
    EXPECT_EQ(ada.seen().size(), 1);

    // When the host closes the game, its friends see that at once.
    host_.reset();
    run(1.0F);
    EXPECT_TRUE(ada.isOver());
    EXPECT_FALSE(ada.reason().empty());
    EXPECT_FALSE(ada.isThere());
}

TEST_F(TogetherTest, AfterTheLastDeathOneOfThemBeginsAgain) {
    content_->rules.waves.pause = 1000.0F;
    serve();
    Visit& ada = join();
    join();
    run(1.0F);
    ada.again();
    run(0.5F);
    const u64 first = ada.player().id;
    EXPECT_EQ(fight().players_[0].id, first) << "Not while somebody lives.";
    for (Player& player : fight().players_) {
        player.health = 0.0F;
        player.become(Fighter::State::DEAD);
    }
    run(0.5F);
    EXPECT_TRUE(ada.state().lost);
    for (int i = 0; i < 6; ++i) {
        fight().spawn();
    }
    run(0.5F);
    ASSERT_EQ(ada.seen().size(), 8);
    ada.again();
    while (ada.player().id == first) {
        turn();
    }
    EXPECT_LE(ada.seen().size(), 2) << "Those of the old fight are gone at once.";
    run(0.5F);
    EXPECT_FALSE(ada.state().lost);
    EXPECT_TRUE(ada.player().alive());
    EXPECT_NE(ada.player().id, first);
    EXPECT_EQ(ada.seen().size(), 2);
}

TEST_F(TogetherTest, ManyEnemiesNeedSeveralPackets) {
    content_->rules.waves.pause = 1000.0F;
    bad_.loss = 0.0F;
    serve();
    Visit& ada = join();
    for (int i = 0; i < 100; ++i) {
        fight().spawn();
    }
    run(2.0F);
    EXPECT_EQ(ada.seen().size(), 1 + fight().enemies().size());
}

TEST_F(TogetherTest, WhoHangsDoesNotWalkAway) {
    content_->rules.waves.pause = 1000.0F;
    serve();
    join();
    orders_[0].move = {1, 0};
    run(1.0F);
    const vec2f before = fight().players_[0].pos;
    net_.is_out = true;
    run(3.0F);
    EXPECT_LT(glm::distance(before, fight().players_[0].pos), content_->rules.player.speed * 0.4F);
}

// Whoever changes their game must not break that of the others.
TEST_F(TogetherTest, NobodyCheats) {
    content_->rules.waves.pause = 1000.0F;
    Session session{*content_, 1};
    const auto say = [&](const Bytes& bytes) {
        const NetEvent event{.type = NetEvent::Type::MESSAGE, .peer = 1, .bytes = bytes};
        session.step({&event, 1});
    };
    const NetEvent joined{.type = NetEvent::Type::JOINED, .peer = 1};
    session.step({&joined, 1});
    constexpr f32 NOTHING = std::numeric_limits<f32>::quiet_NaN();
    constexpr f32 ENDLESS = std::numeric_limits<f32>::infinity();
    u32 number = 0;
    for (const vec2f move : {vec2f{1000, 0}, vec2f{NOTHING, 0}, vec2f{ENDLESS, 0}, vec2f{0, -ENDLESS}, vec2f{1e30F, 1e30F}}) {
        for (const vec2f aim : {vec2f{5, 5}, vec2f{NOTHING, NOTHING}, vec2f{ENDLESS, -ENDLESS}}) {
            const vec2f before = session.fight().players()[0].pos;
            say(toBytes(FromClient{Orders{{{.number = ++number, .order = {.move = move, .aim = aim}}}}}));
            const Player& player = session.fight().players()[0];
            EXPECT_LE(glm::distance(before, player.pos), content_->rules.player.speed * STEP * 1.01F);
            EXPECT_TRUE(std::isfinite(player.pos.x + player.pos.y + player.angle));
        }
    }
    say({});
    say({255, 1, 2});
    say(Bytes(1000, 7));
}

TEST_F(TogetherTest, ASessionCanBePlayedAgain) {
    const TempDir dir;
    bad_.loss = 0.1F;
    content_->rules.waves.pause = 0.2F;
    const auto look = [](const Session& session) {
        Writer all;
        const Fight& fight = session.fight();
        for (const Player& one : fight.players()) {
            all(one);
        }
        for (const Enemy& one : fight.enemies()) {
            all(static_cast<const Fighter&>(one));
        }
        all(fight.wave(), fight.kills());
        return all.take();
    };
    serve(dir / "a.session");
    std::vector<Bytes> seen;
    RNG rng{3};
    for (int i = 0; i < 60 * 40; ++i) {
        if (i == 0 || i == 300) {
            join();
        }
        if (i == 1500) {
            visits_.pop_back();
            orders_.pop_back();
        }
        for (Order& order : orders_) {
            if (i % 20 == 0) {
                order = {.move = {rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F)}, .aim = {rng.rngf(-9.0F, 9.0F), rng.rngf(-9.0F, 9.0F)}};
            }
            order.attack = i % 30 == 0;
            order.dash = i % 100 == 0;
        }
        turn();
        seen.push_back(look(host_->session()));
    }
    EXPECT_GT(fight().enemies().size() + fight().kills(), 2);
    host_.reset();

    auto reader_r = SessionReader::open(dir / "a.session");
    ASSERT_TRUE(reader_r.has_value());
    Session again{*content_, 5};
    usize step = 0;
    while (const auto events = reader_r->step()) {
        again.step(*events);
        ASSERT_LT(step, seen.size());
        ASSERT_EQ(look(again), seen[step]) << step;
        ++step;
    }
    EXPECT_EQ(step, seen.size());
    EXPECT_TRUE(Host::replay(dir / "a.session", *content_, {}));
    EXPECT_FALSE(Host::replay(dir / "b.session", *content_, {}));
}
}  // namespace arena

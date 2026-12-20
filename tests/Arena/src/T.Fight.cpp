#include <gtest/gtest.h>

#include <algorithm>
#include <memory>

#include "EngineTest.h"
#include "Fight.h"
#include "mle/utils/Stopwatch.h"

namespace arena {
namespace {
constexpr f32 NEAR = 0.05F;

/// The real kinds in an empty room. Nobody comes by itself.
class FightTest : public EngineTest {
  protected:
    void SetUp() override {
        rules_ = unwrap(lua::read<Rules>(unwrap(Client::i().lua().require("rules"))));
        rules_.waves.pause = 1000.0F;
        room_.size = {20.0F, 20.0F};
        begin();
    }
    void begin(u64 seed = 1) {
        fight_ = std::make_unique<Fight>(rules_, room_, seed);
        fight_->join();
    }
    [[nodiscard]] Player& player() const { return fight_->players_.at(0); }
    void step(const Order& order) const { fight_->step({&order, 1}); }
    /// An enemy that has climbed out of the ground already
    Enemy& enemy(vec2f pos, usize kind = 0) {
        fight_->spawn();
        Enemy& ret = fight_->enemies_.back();
        ret.kind = &fight_->rules_.enemies.at(kind);
        ret.health = ret.kind->health;
        ret.pos = pos;
        ret.become(Fighter::State::FREE);
        return ret;
    }
    void run(f32 seconds, const Order& order = {}) {
        for (int i = 0; i < as<int>(seconds * 60.0F); ++i) {
            step(order);
        }
    }

    Rules rules_;
    Room room_;
    std::unique_ptr<Fight> fight_;
};
}  // namespace

TEST_F(FightTest, ThePlayerWalksUpToTheWall) {
    run(1.0F, {.move = {1, 0}, .aim = {100, 0}});
    EXPECT_NEAR(player().pos.x, rules_.player.speed, 0.2F);
    run(9.0F, {.move = {1, 0}, .aim = {100, 0}});
    EXPECT_NEAR(player().pos.x, 10.0F - rules_.player.radius, NEAR);
    EXPECT_LT(glm::length(player().front() - vec2f(1, 0)), NEAR) << "It looks where it aims.";
}

TEST_F(FightTest, TheSwordHitsWhatIsInFrontOfIt) {
    rules_.player.damage = 10.0F;
    for (auto& kind : rules_.enemies) {
        kind.speed = kind.damage = 0.0F;
    }
    begin();
    enemy({0, 1.5F});
    enemy({0, -1.5F});
    enemy({0, 5});
    run(1.0F, {.aim = {0, 9}});
    const Order attack{.aim = {0, 9}, .attack = true};
    step(attack);
    EXPECT_EQ(fight_->enemies()[0].health, rules_.enemies[0].health) << "It takes a moment.";
    run(0.4F, {.aim = {0, 9}});
    const auto lost = [&](usize i) { return rules_.enemies[0].health - fight_->enemies()[i].health; };
    EXPECT_EQ(lost(0), 10.0F);
    EXPECT_EQ(lost(1), 0.0F) << "behind";
    EXPECT_EQ(lost(2), 0.0F) << "too far away";
    EXPECT_GT(fight_->enemies()[0].pos.y, 1.6F) << "It is pushed away.";
}

TEST_F(FightTest, EnemiesComeAndHurtWhoStaysThere) {
    enemy({4, 0});
    run(1.0F);
    EXPECT_EQ(player().health, 100.0F);
    run(4.0F);
    EXPECT_LT(player().health, 100.0F);
    EXPECT_GT(player().health, 40.0F);
    EXPECT_GT(glm::distance(fight_->enemies()[0].pos, player().pos), 0.6F) << "Nobody stands in somebody else.";
    for (int i = 0; i < 60 * 60 && player().alive(); ++i) {
        step(Order{.move = {0.1F, 0}});
    }
    EXPECT_FALSE(player().alive());
    EXPECT_EQ(player().health, 0.0F);
    run(1.0F, {.move = {1, 0}});
    const vec2f pos = player().pos;
    run(1.0F, {.move = {1, 0}, .attack = true, .dash = true});
    EXPECT_LT(glm::distance(player().pos, pos), NEAR) << "The dead do not walk.";
}

TEST_F(FightTest, NothingHurtsInADash) {
    enemy({1.0F, 0});
    const Order dash{.move = {0, 1}, .aim = {0, 9}, .dash = true};
    while (fight_->enemies()[0].state != Fighter::State::ATTACKING || fight_->enemies()[0].seconds < 0.4F) {
        step(Order{});
    }
    ASSERT_EQ(player().health, 100.0F);
    player().pos = {};
    step(dash);
    EXPECT_EQ(player().state, Fighter::State::DASHING);
    EXPECT_GT(player().dash_pause, 0.5F);
    run(0.15F, dash);
    EXPECT_EQ(player().health, 100.0F);
    run(0.3F);
    EXPECT_GT(player().pos.y, 2.5F);
    const f32 y = player().pos.y;
    step(dash);
    EXPECT_NE(player().state, Fighter::State::DASHING) << "Not again so soon";
    EXPECT_NEAR(player().pos.y, y, 0.2F);
}

TEST_F(FightTest, APressThatIsALittleTooEarlyCounts) {
    const Order dash{.move = {0, 1}, .aim = {0, 9}, .dash = true};
    step(dash);
    while (player().dash_pause > 0.1F) {
        step(Order{.aim = {0, 9}});
    }
    step(dash);
    run(0.12F, {.aim = {0, 9}});
    EXPECT_EQ(player().state, Fighter::State::DASHING);
    run(1.5F, {.aim = {0, 9}});
    EXPECT_EQ(player().state, Fighter::State::FREE) << "But only once";

    const Order attack{.aim = {0, 9}, .attack = true};
    step(attack);
    const u32 attacks = player().attacks;
    run(0.35F, {.aim = {0, 9}});
    ASSERT_EQ(player().state, Fighter::State::ATTACKING);
    step(attack);
    run(0.2F, {.aim = {0, 9}});
    EXPECT_EQ(player().attacks, attacks + 1);
}

TEST_F(FightTest, ThePlayerCanHaveAPauseAfterABlow) {
    rules_.player.attack_pause = 1.0F;
    begin();
    run(1.2F, {.aim = {0, 9}, .attack = true});
    EXPECT_EQ(player().attacks, 1U);
    run(0.8F, {.aim = {0, 9}, .attack = true});
    EXPECT_EQ(player().attacks, 2U);
}

TEST_F(FightTest, WithoutASecondBlowTheFirstOneComesAgain) {
    rules_.player.moments.erase("attack_2");
    begin();
    run(2.0F, {.aim = {0, 9}, .attack = true});
    EXPECT_GE(player().attacks, 4U);
}

TEST_F(FightTest, NobodyWalksThroughAPillar) {
    room_.things.push_back({.model = {}, .at = {3, 0, 0}, .radius = 0.7F});
    begin();
    run(2.0F, {.move = {1, 0}});
    EXPECT_NEAR(player().pos.x, 3.0F - 0.7F - rules_.player.radius, NEAR);
    run(1.0F, {.move = {1, 0}, .dash = true});
    EXPECT_LT(player().pos.x, 2.0F);
}

TEST_F(FightTest, TheyFindTheirWayAroundAPillar) {
    room_.things.push_back({.model = {}, .at = {0, 3, 0}, .radius = 0.7F});
    room_.things.push_back({.model = {}, .at = {1.2F, 3.2F, 0}, .radius = 0.6F});
    for (usize kind = 0; kind < rules_.enemies.size(); ++kind) {
        begin();
        enemy({0.0F, 6.0F}, kind);
        run(8.0F);
        EXPECT_LT(glm::distance(fight_->enemies()[0].pos, vec2f(0, 0)), 3.0F) << "kind " << kind;
    }
}

// They have to go away from the player first.
TEST_F(FightTest, TheyFindTheirWayOutOfATrap) {
    for (int i = -4; i <= 4; ++i) {
        room_.things.push_back({.model = {}, .at = {as<f32>(i) * 0.8F, 2, 0}, .radius = 0.5F});
        room_.things.push_back({.model = {}, .at = {i < 0 ? -3.6F : 3.6F, 2.0F + (as<f32>(std::abs(i)) * 0.8F), 0}, .radius = 0.5F});
    }
    for (usize kind = 0; kind < rules_.enemies.size(); ++kind) {
        rules_.enemies.at(kind).damage = 0.0F;
        begin();
        enemy({0.0F, 3.5F}, kind);
        run(20.0F);
        EXPECT_LT(glm::length(fight_->enemies()[0].pos), 2.5F) << "kind " << kind;
    }
    fight_->leave(player().id);
    EXPECT_TRUE(fight_->flows_.empty());
}

// Not through a gap that is a little too narrow, in which it would be stuck
TEST_F(FightTest, TheyDoNotTryWhereTheyDoNotFit) {
    for (usize kind = 0; kind < rules_.enemies.size(); ++kind) {
        rules_.enemies.at(kind).damage = 0.0F;
        const f32 radius = rules_.enemies.at(kind).radius;
        for (const f32 missing : {0.02F, 0.1F, 0.2F, 0.4F}) {
            for (const f32 x : {0.0F, 0.07F, 0.13F}) {
                const f32 half = radius + 0.6F - (missing * 0.5F);
                room_.things = {{.model = {}, .at = {x - half, 0, 0}, .radius = 0.6F}, {.model = {}, .at = {x + half, 0, 0}, .radius = 0.6F}};
                begin();
                player().pos = {x, -3};
                enemy({x, 3}, kind);
                run(12.0F);
                EXPECT_LT(fight_->enemies()[0].pos.y, -0.5F) << "kind " << kind << ", " << missing << " missing, at " << x;
            }
        }
    }
}

// They come as close as they can, and do not shake where the way ends.
TEST_F(FightTest, TheyBiteSomebodyWhoStandsBetweenThings) {
    for (const f32 y : {0.0F, 1.2F}) {
        room_.things.push_back({.model = {}, .at = {-1, y, 0}, .radius = 0.6F});
        room_.things.push_back({.model = {}, .at = {1, y, 0}, .radius = 0.6F});
    }
    for (usize kind = 0; kind < rules_.enemies.size(); ++kind) {
        rules_.enemies.at(kind).damage = 0.0F;
        for (const vec2f from : {vec2f{0, -4}, {4, 0.6F}, {-3, 4}}) {
            begin();
            player().pos = {0, 0.2F};
            enemy(from, kind);
            int steps = 0;
            while (fight_->enemies()[0].state != Fighter::State::ATTACKING && ++steps < 60 * 12) {
                step(Order{.aim = {0, 9}});
            }
            EXPECT_LT(steps, 60 * 12) << "kind " << kind << " from " << from.x << ", " << from.y << " is at " << fight_->enemies()[0].pos.x << ", "
                                      << fight_->enemies()[0].pos.y;
        }
    }
}

// Nobody can hide from them, and nobody gets stuck between a wall and what stands beside it.
TEST_F(FightTest, TheyGetToEveryPlaceInTheRealRoom) {
    room_ = unwrap(lua::read<Room>(unwrap(Client::i().lua().require("room"))));
    for (auto& kind : rules_.enemies) {
        kind.damage = 0.0F;
    }
    begin();
    for (usize kind = 0; kind < rules_.enemies.size(); ++kind) {
        for (int column = -4; column <= 4; ++column) {
            for (int row = -3; row <= 3; ++row) {
                const f32 x = as<f32>(column) * 1.8F;
                const f32 y = as<f32>(row) * 1.7F;
                for (const vec2f from : {vec2f{-7, 2}, {-7, -3}, {0, -5}, {7, 0}, {0, 5}}) {
                    fight_->enemies_.clear();
                    fight_->wait_ = 1000.0F;
                    player().pos = {};
                    run(std::abs(x) / rules_.player.speed, {.move = {x > 0.0F ? 1 : -1, 0}});  // Only places that somebody can walk to count.
                    run(std::abs(y) / rules_.player.speed, {.move = {0, y > 0.0F ? 1 : -1}});
                    enemy(from, kind);
                    int steps = 0;
                    while (fight_->enemies()[0].state != Fighter::State::ATTACKING && ++steps < 60 * 20) {
                        step(Order{.aim = {0, 0}});
                    }
                    EXPECT_LT(steps, 60 * 20) << "kind " << kind << " from " << from.x << ", " << from.y << " to " << player().pos.x << ", " << player().pos.y
                                              << " is at " << fight_->enemies()[0].pos.x << ", " << fight_->enemies()[0].pos.y;
                }
            }
        }
    }
}

TEST_F(FightTest, WavesGetLarger) {
    rules_.waves = {.first = 2, .more = 3, .most = 4, .pause = 1.0F, .heal = 20.0F};
    for (auto& kind : rules_.enemies) {
        kind.damage = 0.0F;
        kind.health = 1.0F;
    }
    begin();
    EXPECT_EQ(fight_->wave(), 0U);
    player().health = 50.0F;
    run(1.1F);
    EXPECT_EQ(fight_->wave(), 1U);
    EXPECT_EQ(fight_->left(), 2U);
    EXPECT_EQ(player().health, 70.0F);
    usize most = 0;
    for (int i = 0; i < 60 * 60 && fight_->wave() < 3; ++i) {
        const auto alive = std::ranges::count_if(fight_->enemies(), &Enemy::alive);
        most = std::max(most, as<usize>(alive));
        const auto near = std::ranges::min_element(fight_->enemies(), {}, [](const auto& e) { return e.alive() ? glm::length(e.pos) : 1000.0F; });
        const u32 left = fight_->left();
        const u32 wave = fight_->wave();
        step(Order{.aim = near != fight_->enemies().end() ? near->pos : vec2f{}, .attack = true});
        if (left > 0 && fight_->left() == 0) {
            run(0.9F);
            EXPECT_EQ(fight_->wave(), wave) << "There is a pause.";
        }
    }
    EXPECT_EQ(fight_->wave(), 3U);
    EXPECT_EQ(fight_->kills(), 2U + 5U);
    EXPECT_EQ(most, 4U) << "The rest of them waits until there is room.";
    EXPECT_LT(fight_->enemies().size(), 8U) << "The dead are gone after a while.";
}

// With the numbers of the game: somebody who fights gets far, and somebody who does nothing does not.
TEST_F(FightTest, ItIsNeitherTooHardNorTooEasy) {
    rules_ = unwrap(lua::read<Rules>(unwrap(Client::i().lua().require("rules"))));
    room_ = unwrap(lua::read<Room>(unwrap(Client::i().lua().require("room"))));
    const auto play = [&](u64 seed, bool fights) {
        begin(seed);
        int steps = 0;
        for (; steps < 60 * 600 && player().alive(); ++steps) {
            Order order;
            const vec2f pos = player().pos;
            const Enemy* near = nullptr;
            for (const auto& enemy : fight_->enemies()) {
                if (enemy.alive() && (near == nullptr || glm::distance(enemy.pos, pos) < glm::distance(near->pos, pos))) {
                    near = &enemy;
                }
            }
            if (fights && near != nullptr) {
                const vec2f to = near->pos - pos;
                const bool is_close = glm::length(to) < 1.9F;
                const bool in_danger = near->state == Fighter::State::ATTACKING && near->seconds > 0.2F && glm::length(to) < near->kind->reach + 0.5F;
                order = {.move = (in_danger ? -1.0F : is_close ? 0.0F : 1.0F) * glm::normalize(to), .aim = near->pos, .attack = is_close};
                order.dash = in_danger && near->kind->damage > 20.0F;
            }
            step(order);
        }
        return fight_->wave();
    };
    for (const u64 seed : {1U, 2U, 3U, 4U, 5U}) {
        EXPECT_LE(play(seed, false), 2U);
        EXPECT_GE(play(seed, true), 3U);
    }
}

TEST_F(FightTest, TheSameOrdersGiveTheSameFight) {
    rules_.waves.pause = 0.5F;
    const auto end = [&](u64 seed) {
        begin(seed);
        for (int i = 0; i < 1200; ++i) {
            const f32 t = as<f32>(i) * 0.03F;
            step(Order{.move = {std::sin(t), 0}, .aim = {std::sin(t * 1.7F) * 5.0F, 3}, .attack = i % 90 < 45, .dash = i % 200 == 0});
        }
        vec2f sum = player().pos;
        for (const auto& enemy : fight_->enemies()) {
            sum += enemy.pos;
        }
        return sum;
    };
    const vec2f first = end(5);
    EXPECT_EQ(end(5), first);
    EXPECT_NE(end(6), first);
}

// A server has no clips, so the numbers are in the rules too. They have to stay the same.
TEST_F(FightTest, MomentsAreThoseOfTheClips) {
    const auto check = [](const Kind& kind) {
        for (const auto& [act, moment] : kind.moments) {
            const auto name = kind.clips.at(act).text;
            const auto clip = Assets::i().clip(name);
            for (const Stopwatch time; !clip.ready() && time.elapsedSec() < 60.0F;) {
                frames(1);
            }
            ASSERT_TRUE(clip.ready()) << name;
            EXPECT_NEAR(clip->duration(), moment.lasts, 0.01F) << name;
            f32 hits = 0.0F;
            std::ranges::for_each(clip->events(), [&](const auto& event) { hits = event.name == "hit" ? event.time : hits; });
            EXPECT_NEAR(hits, moment.hits, 0.01F) << name;
        }
    };
    check(rules_.player);
    std::ranges::for_each(rules_.enemies, check);
}

TEST_F(FightTest, SeveralFightTogether) {
    rules_.waves = {.first = 1, .more = 0, .most = 4, .pause = 1.0F, .heal = 20.0F};
    for (auto& kind : rules_.enemies) {
        kind.damage = 1000.0F;
        kind.health = 1.0F;
        kind.weight = 100.0F;
    }
    begin();
    fight_->join();
    fight_->players_[1].pos = {8, 8};
    Enemy& one = enemy({1.5F, 0});
    const u64 dead = player().id;
    run(3.0F);
    EXPECT_FALSE(player().alive());
    EXPECT_TRUE(fight_->players()[1].alive());
    EXPECT_FALSE(fight_->lost());
    EXPECT_LT(glm::distance(one.pos, vec2f(8, 8)), 9.0F) << "Now it goes to the other one.";
    const u32 wave = fight_->wave();
    std::ranges::for_each(fight_->enemies_, [](Enemy& enemy) { enemy.become(Fighter::State::DEAD); });
    fight_->to_come_ = 0;
    run(1.2F);
    EXPECT_GT(fight_->wave(), wave);
    EXPECT_TRUE(player().alive()) << "The next wave brings the dead back.";
    EXPECT_EQ(player().health, 20.0F);
    fight_->leave(dead);
    ASSERT_EQ(fight_->players().size(), 1);
    EXPECT_NE(player().id, dead);
}
}  // namespace arena

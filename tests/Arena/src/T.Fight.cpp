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
        waitForClips();
        room_.size = {20.0F, 20.0F};
        begin();
    }
    /// Blows are events of clips. The first test cooks them.
    void waitForClips() {
        const auto is_ready = [](const Kind& kind) { return std::ranges::all_of(kind.clips, [](const auto& clip) { return clip.second.ready(); }); };
        for (const Stopwatch time; !(is_ready(rules_.player) && std::ranges::all_of(rules_.enemies, is_ready)) && time.elapsedSec() < 60.0F;) {
            frames(1);
        }
        ASSERT_TRUE(is_ready(rules_.player));
    }
    void begin(u64 seed = 1) {
        fight_ = std::make_unique<Fight>(rules_, room_, seed);
        fight_->player_.pos = {};
    }
    /// An enemy that has climbed out of the ground already
    Fighter& enemy(vec2f pos, usize kind = 0) {
        fight_->spawn();
        Fighter& ret = fight_->enemies_.back();
        ret.kind = &fight_->rules_.enemies.at(kind);
        ret.health = ret.kind->health;
        ret.pos = pos;
        ret.become(Fighter::State::FREE);
        return ret;
    }
    void run(f32 seconds, const Order& order = {}) {
        for (int i = 0; i < as<int>(seconds * 60.0F); ++i) {
            fight_->step(order);
        }
    }

    Rules rules_;
    Room room_;
    std::unique_ptr<Fight> fight_;
};
}  // namespace

TEST_F(FightTest, ThePlayerWalksUpToTheWall) {
    run(1.0F, {.move = {1, 0}, .aim = {100, 0}});
    EXPECT_NEAR(fight_->player().pos.x, rules_.player.speed, 0.2F);
    run(9.0F, {.move = {1, 0}, .aim = {100, 0}});
    EXPECT_NEAR(fight_->player().pos.x, 10.0F - rules_.player.radius, NEAR);
    EXPECT_LT(glm::length(fight_->player().front() - vec2f(1, 0)), NEAR) << "It looks where it aims.";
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
    fight_->step(attack);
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
    EXPECT_EQ(fight_->player().health, 100.0F);
    run(4.0F);
    EXPECT_LT(fight_->player().health, 100.0F);
    EXPECT_GT(fight_->player().health, 40.0F);
    EXPECT_GT(glm::distance(fight_->enemies()[0].pos, fight_->player().pos), 0.6F) << "Nobody stands in somebody else.";
    for (int i = 0; i < 60 * 60 && fight_->player().alive(); ++i) {
        fight_->step({.move = {0.1F, 0}});
    }
    EXPECT_FALSE(fight_->player().alive());
    EXPECT_EQ(fight_->player().health, 0.0F);
    run(1.0F, {.move = {1, 0}});
    const vec2f pos = fight_->player().pos;
    run(1.0F, {.move = {1, 0}, .attack = true, .dash = true});
    EXPECT_LT(glm::distance(fight_->player().pos, pos), NEAR) << "The dead do not walk.";
}

TEST_F(FightTest, NothingHurtsInADash) {
    enemy({1.0F, 0});
    const Order dash{.move = {0, 1}, .aim = {0, 9}, .dash = true};
    while (fight_->enemies()[0].state != Fighter::State::ATTACKING || fight_->enemies()[0].seconds < 0.4F) {
        fight_->step({});
    }
    ASSERT_EQ(fight_->player().health, 100.0F);
    fight_->player_.pos = {};
    fight_->step(dash);
    EXPECT_EQ(fight_->player().state, Fighter::State::DASHING);
    EXPECT_GT(fight_->dashPause(), 0.5F);
    run(0.15F, dash);
    EXPECT_EQ(fight_->player().health, 100.0F);
    run(0.3F);
    EXPECT_GT(fight_->player().pos.y, 2.5F);
    const f32 y = fight_->player().pos.y;
    fight_->step(dash);
    EXPECT_NE(fight_->player().state, Fighter::State::DASHING) << "Not again so soon";
    EXPECT_NEAR(fight_->player().pos.y, y, 0.2F);
}

TEST_F(FightTest, APressThatIsALittleTooEarlyCounts) {
    const Order dash{.move = {0, 1}, .aim = {0, 9}, .dash = true};
    fight_->step(dash);
    while (fight_->dashPause() > 0.1F) {
        fight_->step({.aim = {0, 9}});
    }
    fight_->step(dash);
    run(0.12F, {.aim = {0, 9}});
    EXPECT_EQ(fight_->player().state, Fighter::State::DASHING);
    run(1.5F, {.aim = {0, 9}});
    EXPECT_EQ(fight_->player().state, Fighter::State::FREE) << "But only once";

    const Order attack{.aim = {0, 9}, .attack = true};
    fight_->step(attack);
    const u32 attacks = fight_->player().attacks;
    run(0.35F, {.aim = {0, 9}});
    ASSERT_EQ(fight_->player().state, Fighter::State::ATTACKING);
    fight_->step(attack);
    run(0.2F, {.aim = {0, 9}});
    EXPECT_EQ(fight_->player().attacks, attacks + 1);
}

TEST_F(FightTest, ThePlayerCanHaveAPauseAfterABlow) {
    rules_.player.attack_pause = 1.0F;
    begin();
    run(1.2F, {.aim = {0, 9}, .attack = true});
    EXPECT_EQ(fight_->player().attacks, 1U);
    run(0.8F, {.aim = {0, 9}, .attack = true});
    EXPECT_EQ(fight_->player().attacks, 2U);
}

TEST_F(FightTest, WithoutASecondBlowTheFirstOneComesAgain) {
    rules_.player.clips.erase("attack_2");
    begin();
    run(2.0F, {.aim = {0, 9}, .attack = true});
    EXPECT_GE(fight_->player().attacks, 4U);
}

TEST_F(FightTest, NobodyWalksThroughAPillar) {
    room_.things.push_back({.model = {}, .at = {3, 0, 0}, .radius = 0.7F});
    begin();
    run(2.0F, {.move = {1, 0}});
    EXPECT_NEAR(fight_->player().pos.x, 3.0F - 0.7F - rules_.player.radius, NEAR);
    run(1.0F, {.move = {1, 0}, .dash = true});
    EXPECT_LT(fight_->player().pos.x, 2.0F);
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

// Nobody can hide from them, and nobody gets stuck between a wall and what stands beside it.
TEST_F(FightTest, TheyGetToEveryPlaceInTheRealRoom) {
    room_ = unwrap(lua::read<Room>(unwrap(Client::i().lua().require("room"))));
    for (usize kind = 0; kind < rules_.enemies.size(); ++kind) {
        rules_.enemies.at(kind).damage = 0.0F;
        for (int column = -4; column <= 4; ++column) {
            for (int row = -3; row <= 3; ++row) {
                const f32 x = as<f32>(column) * 1.8F;
                const f32 y = as<f32>(row) * 1.7F;
                for (const vec2f from : {vec2f{-7, 2}, {-7, -3}, {0, -5}, {7, 0}, {0, 5}}) {
                    begin();
                    run(std::abs(x) / rules_.player.speed, {.move = {x > 0.0F ? 1 : -1, 0}});  // Only places that somebody can walk to count.
                    run(std::abs(y) / rules_.player.speed, {.move = {0, y > 0.0F ? 1 : -1}});
                    enemy(from, kind);
                    int steps = 0;
                    while (fight_->enemies()[0].state != Fighter::State::ATTACKING && ++steps < 60 * 20) {
                        fight_->step({.aim = {0, 0}});
                    }
                    EXPECT_LT(steps, 60 * 20) << "kind " << kind << " from " << from.x << ", " << from.y << " to " << fight_->player().pos.x << ", "
                                              << fight_->player().pos.y << " is at " << fight_->enemies()[0].pos.x << ", " << fight_->enemies()[0].pos.y;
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
    fight_->player_.health = 50.0F;
    run(1.1F);
    EXPECT_EQ(fight_->wave(), 1U);
    EXPECT_EQ(fight_->left(), 2U);
    EXPECT_EQ(fight_->player().health, 70.0F);
    usize most = 0;
    for (int i = 0; i < 60 * 60 && fight_->wave() < 3; ++i) {
        const auto alive = std::ranges::count_if(fight_->enemies(), &Fighter::alive);
        most = std::max(most, as<usize>(alive));
        const auto near = std::ranges::min_element(fight_->enemies(), {}, [](const auto& e) { return e.alive() ? glm::length(e.pos) : 1000.0F; });
        const u32 left = fight_->left();
        const u32 wave = fight_->wave();
        fight_->step({.aim = near != fight_->enemies().end() ? near->pos : vec2f{}, .attack = true});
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
        fight_ = std::make_unique<Fight>(rules_, room_, seed);
        int steps = 0;
        for (; steps < 60 * 600 && fight_->player().alive(); ++steps) {
            Order order;
            const vec2f pos = fight_->player().pos;
            const Fighter* near = nullptr;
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
            fight_->step(order);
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
            fight_->step({.move = {std::sin(t), 0}, .aim = {std::sin(t * 1.7F) * 5.0F, 3}, .attack = i % 90 < 45, .dash = i % 200 == 0});
        }
        vec2f sum = fight_->player().pos;
        for (const auto& enemy : fight_->enemies()) {
            sum += enemy.pos;
        }
        return sum;
    };
    const vec2f first = end(5);
    EXPECT_EQ(end(5), first);
    EXPECT_NE(end(6), first);
}
}  // namespace arena

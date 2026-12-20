#include <gtest/gtest.h>

#include <algorithm>
#include <memory>

#include "Arena.h"
#include "EngineTest.h"
#include "World.h"
#include "mle/lua/Sol.h"

namespace arena {
namespace {
class ArenaTest : public EngineTest {
  protected:
    void SetUp() override {
        resize(SMALL);
        auto layer = std::make_unique<Arena>();
        arena_ = layer.get();
        open(std::move(layer));
        frames(1);
    }
    [[nodiscard]] Fight& fight() const { return *arena_->host_->session_.fight_; }
    [[nodiscard]] Player& player() const { return fight().players_.at(0); }
    /// The cursor goes to this place on the ground.
    void aim(vec2f place) const {
        const auto pixel = arena_->camera_.now.project({place, 0.0F}, vec2f{SMALL});
        ASSERT_TRUE(pixel.has_value());
        input({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = *pixel});
    }

    /// Most tests are about the game, and the processor draws the pictures.
    static constexpr vec2u SMALL{64, 36};
    Arena* arena_ = nullptr;
};
}  // namespace

TEST_F(ArenaTest, KeysMoveThePlayerAndTheMouseTurnsThem) {
    const vec2f start = player().pos;
    input(input::EventType::PRESS, "d");
    aim({0, 5});
    frames(30);
    EXPECT_GT(player().pos.x, start.x + 1.5F);
    EXPECT_NEAR(player().pos.y, start.y, 0.05F);
    input(input::EventType::RELEASE, "d");
    aim(player().pos + vec2f(3, 0));
    frames(60);
    EXPECT_GT(player().front().x, 0.95F);
    input(input::EventType::PRESS, "mouse_left");
    frames(2);
    EXPECT_EQ(player().state, Fighter::State::ATTACKING);
    input(input::EventType::PRESS, "space");
    frames(2);
    EXPECT_EQ(player().state, Fighter::State::DASHING);
}

TEST_F(ArenaTest, AShortClickCounts) {
    input(input::EventType::PRESS, "mouse_left");
    input(input::EventType::RELEASE, "mouse_left");
    frames(1);
    EXPECT_EQ(player().state, Fighter::State::ATTACKING);
}

TEST_F(ArenaTest, TheCameraIsThereAtOnce) {
    const auto way = [&] { return glm::distance(arena_->camera_.before.pos, arena_->camera_.now.pos); };
    EXPECT_LT(way(), 0.5F);
    EXPECT_GT(arena_->camera_.now.pos.z, 10.0F);
    player().pos = {6, 4};
    frames(60);
    arena_->begin();
    EXPECT_EQ(way(), 0.0F);
    frames(1);
    EXPECT_LT(way(), 0.5F);
}

// Whoever writes the rules sees them at once.
TEST_F(ArenaTest, OtherFilesBeginAnotherFight) {
    const Fight* const first = &fight();
    arena_->reload({"hud.lua"});
    EXPECT_EQ(&fight(), first);
    player().health = 5.0F;
    arena_->reload({"rules.lua"});
    EXPECT_EQ(player().health, player().kind->health);
    frames(2);
}

TEST_F(ArenaTest, RulesThatCannotWorkAreRefused) {
    const auto read = [](const std::string& change) {
        const auto script = "local r = require('rules'); local copy = {}; for k, v in pairs(r) do copy[k] = v end; r = copy; " + change + " return r";
        return lua::read<Rules>(Client::i().lua().sol_.safe_script(script), "rules").has_value();
    };
    EXPECT_TRUE(read(""));
    EXPECT_FALSE(read("r.enemies = {}"));
    EXPECT_FALSE(read("r.enemies = { r.enemies[2] }")) << "Nobody comes in the first wave.";
    EXPECT_FALSE(read("r.player = { model = r.player.model, clips = { idle = r.player.clips.idle }, health = 1, speed = 1, damage = 1, reach = 1 }"));
}

TEST_F(ArenaTest, AfterTheEndItBeginsAgain) {
    frames(160);
    input(input::EventType::PRESS, "r");
    frames(2);
    EXPECT_EQ(fight().wave(), 1U) << "While the player lives, the key does nothing.";
    input(input::EventType::RELEASE, "r");
    player().health = 1.0F;
    fight().hurt(player(), fight().enemies_.at(0), true);
    frames(1);
    ASSERT_FALSE(player().alive());
    frames(30);
    input(input::EventType::PRESS, "r");
    frames(1);
    EXPECT_TRUE(player().alive());
    EXPECT_EQ(player().health, player().kind->health);
    EXPECT_EQ(fight().wave(), 0U);
}

TEST_F(ArenaTest, TheFiresLightTheRoom) {
    resize(SIZE);
    frames(8);
    const auto view = arena_->camera_.now;
    const auto light = [&](vec3f place) {
        const vec2f middle = view.project(place, vec2f{SIZE}).value_or(vec2f{-1.0F});
        vec3f sum{0.0F};
        const auto seen = picture();
        for (int y = -4; y <= 4; ++y) {
            for (int x = -4; x <= 4; ++x) {
                const auto pixel = seen.at(as<u32>(middle.x) + x, as<u32>(middle.y) + y);
                sum += vec3f{pixel[0], pixel[1], pixel[2]} / 81.0F;
            }
        }
        return sum;
    };
    const vec3f near = light({4.3F, -3.6F, 0.0F});
    const vec3f far = light({0.0F, 0.8F, 0.0F});
    EXPECT_GT(near.x, 80.0F);
    EXPECT_GT(near.x, near.z * 1.5F) << "Fire is warm.";
    EXPECT_GT(near.x, far.x * 1.5F);
    EXPECT_GT(far.x + far.y + far.z, 15.0F) << "It is dark there, but not black.";
}

// A light that jumps makes shadows jump, and one that moves makes all of them new in each picture.
TEST_F(ArenaTest, FiresThrowShadowsAndAreCalm) {
    std::vector<Lamp> first;
    std::vector<vec2f> powers(4, vec2f{1e6F, 0.0F});
    for (u32 i = 0; i < 240; ++i) {
        SceneView view;
        arena_->look_.show(view, as<f64>(i) / 60.0);
        ASSERT_EQ(view.lamps.size(), 4U);
        EXPECT_TRUE(view.lights.empty()) << "They would light everything twice.";
        EXPECT_EQ(std::ranges::count(view.models, true, &SceneModel::is_lamp), 4) << "The flames";
        for (usize lamp = 0; lamp < first.size(); ++lamp) {
            ASSERT_EQ(view.lamps[lamp].pos, first[lamp].pos);
            ASSERT_NEAR(view.lamps[lamp].power, first[lamp].power, 0.03F * first[lamp].power) << "From one picture to the next";
        }
        first = view.lamps;
        for (usize lamp = 0; lamp < first.size(); ++lamp) {
            EXPECT_TRUE(first[lamp].shadow);
            powers[lamp] = {std::min(powers[lamp].x, first[lamp].power), std::max(powers[lamp].y, first[lamp].power)};
        }
    }
    for (const vec2f power : powers) {
        EXPECT_GT(power.y, power.x * 1.05F) << "It is a fire.";
        EXPECT_LT(power.y, power.x * 1.2F);
    }
}

TEST_F(ArenaTest, EverythingInTheRoomIsThere) {
    for (const auto& thing : arena_->look_.things_) {
        EXPECT_TRUE(thing.model.ready()) << thing.model.name();
        EXPECT_EQ(thing.at.fire > 0.0F, thing.model->socket("flame") != nullptr) << thing.model.name();
    }
    EXPECT_TRUE(arena_->look_.flame_.ready());
    SceneView view;
    arena_->look_.show(view, 1.0);
    ASSERT_EQ(view.lamps.size(), 4U);
    for (const auto& lamp : view.lamps) {
        const vec4f color = lamp.color.toLinear();
        EXPECT_GT(color.r, color.b * 5.0F);
        const auto is_its_flame = [&](const SceneModel& model) { return model.is_lamp && glm::distance(model.place.now.position, lamp.pos) < lamp.size; };
        EXPECT_EQ(std::ranges::count_if(view.models, is_its_flame), 1);
    }
}

// Somebody who watches the ground is never surprised.
TEST_F(ArenaTest, BlowsLandWhereTheirMarkWas) {
    auto& player = arena_->host_->session_.fight().players_[0];
    f32 before = player.health;
    std::vector<GroundMark> marks;
    u32 blows = 0;
    for (u32 i = 0; i < 1800 && blows < 3; ++i) {
        frames(1);
        if (player.health < before) {
            ++blows;
            EXPECT_TRUE(std::ranges::any_of(marks, [&](const GroundMark& mark) {
                return mark.fill.now > 0.8F && glm::distance(mark.pos.now, player.pos) < mark.size.x + player.kind->radius + 0.1F;
            })) << i;
        }
        before = player.health;
        SceneView view;
        arena_->look_.show(view, 1.0);
        marks = view.marks;
    }
    EXPECT_EQ(blows, 3);
}

TEST_F(ArenaTest, FiresHaveEmbersAndBlowsAndDashesAreSeen) {
    const auto of = [&](const std::string& name) {
        const auto look = arena_->effects_.find(name);
        return std::ranges::count_if(arena_->effects_.alive_,
                                     [&](const Particle& one) { return one.part >= look->parts.data() && one.part < look->parts.data() + look->parts.size(); });
    };
    frames(60);
    EXPECT_GT(of("embers"), 40) << "Four fires";
    EXPECT_EQ(of("hit"), 0);
    EXPECT_EQ(of("dash"), 0);

    input(input::EventType::PRESS, "d");
    input(input::EventType::PRESS, "space");
    frames(8);
    EXPECT_GT(of("dash"), 5);
    input(input::EventType::RELEASE, "d");
    input(input::EventType::RELEASE, "space");
    frames(60);
    EXPECT_EQ(of("dash"), 0) << "It ends with the dash.";

    ++player().hurts;
    frames(4);
    EXPECT_EQ(of("hit"), 19);
    EXPECT_EQ(arena_->effects_.lights_.size(), 1);
    frames(40);
    EXPECT_EQ(of("hit"), 0);
}

TEST_F(ArenaTest, ThePlayerStrikesWhileRunning) {
    const auto body = [&]() -> const Look::Body& { return arena_->look_.bodies_.at(player().id); };
    const auto clip = [&](Act act) { return arena_->look_.kinds_[0].clips.at(act); };
    aim(player().pos + vec2f{0, 4});
    input(input::EventType::PRESS, "w");
    frames(20);
    EXPECT_TRUE(body().anim.playing(clip(Act::RUN)));
    EXPECT_TRUE(body().arms.playing({}));
    const f32 before = body().anim.time();
    input(input::EventType::PRESS, "mouse_left");
    input(input::EventType::RELEASE, "mouse_left");
    frames(6);
    EXPECT_TRUE(body().arms.playing(clip(Act::ATTACK)));
    EXPECT_TRUE(body().anim.playing(clip(Act::RUN))) << "The legs go on.";
    EXPECT_NE(body().anim.time(), before);
    EXPECT_GT(glm::length(player().walk), 2.5F);
    input(input::EventType::RELEASE, "w");
    frames(60);
    EXPECT_TRUE(body().arms.playing({}));
    EXPECT_TRUE(body().anim.playing(clip(Act::IDLE)));

    input(input::EventType::PRESS, "mouse_left");
    input(input::EventType::RELEASE, "mouse_left");
    frames(6);
    EXPECT_TRUE(body().anim.playing(clip(Act::ATTACK_2))) << "Who stands puts the whole body into it.";
    SceneView view;
    arena_->look_.show(view, 0.0);
    EXPECT_TRUE(std::ranges::any_of(view.models, [&](const SceneModel& model) { return model.over_from != 0 && model.over_from < 30; }));
}

TEST_F(ArenaTest, BlowsShowWhatTheyHaveDone) {
    const auto painted = [&]() -> const ui::Frame& {
        auto& painter = UI::i().painter();
        painter.clear();
        arena_->look_.paint(painter, player().id);
        return painter.frame();
    };
    for (int i = 0; i < 600 && std::ranges::none_of(fight().enemies(), &Fighter::alive); ++i) {
        frames(1);
    }
    frames(4);  // Now this side knows them too.
    EXPECT_TRUE(painted().quads.empty()) << "Nobody is hurt.";
    Enemy& enemy = fight().enemies_.at(0);
    enemy.health -= 12.0F;
    ++enemy.hurts;
    frames(4);
    const auto& frame = painted();
    ASSERT_EQ(arena_->look_.numbers_.size(), 1);
    EXPECT_EQ(arena_->look_.numbers_[0].text, "12");
    const auto bar = std::ranges::find_if(frame.quads, [](const UiQuad& quad) { return quad.kind == UI_BOX && quad.filled < 1.0F; });
    ASSERT_NE(bar, frame.quads.end());
    EXPECT_NEAR(bar->filled, enemy.health / enemy.kind->health, 1e-4F);
    const vec3f head = frame.places.at(bar->place - 1).at.now;
    EXPECT_LT(glm::distance(vec2f{head}, enemy.pos), 0.5F);
    EXPECT_GT(head.z, 1.0F);
    EXPECT_LT(head.z, 3.0F);
    frames(60);
    EXPECT_TRUE(arena_->look_.numbers_.empty());

    // The same picture, seen by somebody else
    auto& painter = UI::i().painter();
    painter.clear();
    arena_->look_.paint(painter, 0);
    EXPECT_GT(std::ranges::count(painter.frame().quads, UI_LETTER, &UiQuad::kind), 6) << "The name of the player";
    painter.clear();
}

// Everything is drawn between its last two places, so after the last message they have to be the same.
TEST_F(ArenaTest, NothingTremblesWhenTheServerIsGone) {
    input(input::EventType::PRESS, "d");
    frames(30);
    arena_->host_.reset();
    frames(120);
    ASSERT_TRUE(arena_->visit_->isOver());
    ASSERT_FALSE(arena_->look_.bodies_.empty());
    for (const auto& [id, body] : arena_->look_.bodies_) {
        EXPECT_EQ(body.place.before.position, body.place.now.position);
    }
    input(input::EventType::RELEASE, "d");
    input(input::EventType::PRESS, "r");
    frames(2);
    EXPECT_TRUE(arena_->visit_->isThere());
}
}  // namespace arena

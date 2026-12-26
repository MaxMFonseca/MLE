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
    [[nodiscard]] const Fighter& player() const { return arena_->fight_->player(); }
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
    arena_->fight_->player_.pos = {6, 4};
    frames(60);
    arena_->begin();
    EXPECT_EQ(way(), 0.0F);
    frames(1);
    EXPECT_LT(way(), 0.5F);
}

// Whoever writes the rules sees them at once.
TEST_F(ArenaTest, OtherFilesBeginAnotherFight) {
    const Fight* const first = arena_->fight_.get();
    arena_->reload({"hud.lua"});
    EXPECT_EQ(arena_->fight_.get(), first);
    arena_->fight_->player_.health = 5.0F;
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
    EXPECT_EQ(arena_->fight_->wave(), 1U) << "While the player lives, the key does nothing.";
    input(input::EventType::RELEASE, "r");
    arena_->fight_->player_.health = 1.0F;
    arena_->fight_->hurt(arena_->fight_->player_, arena_->fight_->enemies_.at(0));
    ASSERT_FALSE(player().alive());
    frames(30);
    input(input::EventType::PRESS, "r");
    frames(1);
    EXPECT_TRUE(player().alive());
    EXPECT_EQ(player().health, player().kind->health);
    EXPECT_EQ(arena_->fight_->wave(), 0U);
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

TEST_F(ArenaTest, EverythingInTheRoomIsThere) {
    for (const auto& thing : arena_->room_.things) {
        EXPECT_TRUE(thing.model.ready()) << thing.model.name();
        EXPECT_EQ(thing.fire > 0.0F, thing.model->socket("flame") != nullptr) << thing.model.name();
    }
    EXPECT_TRUE(arena_->flame_.ready());
    SceneView view;
    arena_->room_.show(view, arena_->flame_, 1.0);
    ASSERT_EQ(view.lights.size(), 4U);
    for (const auto& light : view.lights) {
        EXPECT_GT(light.intensity.x, light.intensity.z * 5.0F) << "It also shines when nobody sees the flame.";
        EXPECT_TRUE(std::ranges::contains(view.models, light.center, [](const SceneModel& model) { return model.place.now.position; }));
    }
}
}  // namespace arena

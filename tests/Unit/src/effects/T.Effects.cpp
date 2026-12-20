#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "../lua/LuaTest.h"
#include "mle/core/Console.h"
#include "mle/effects/Effects.h"
#include "mle/scene/Scene.h"

namespace {
constexpr f32 STEP = 1.0F / 60.0F;

class EffectsTest : public LuaTest {
  protected:
    void SetUp() override {
        LuaTest::SetUp();
        CVarBase* const most = Console::i().find("gfx.particles");
        ASSERT_NE(most, nullptr);
        ASSERT_EQ(most->setFromString("4096"), Result::OK);
    }
    void limit(const std::string& most) { ASSERT_EQ(Console::i().find("gfx.particles")->setFromString(most), Result::OK); }
    void look(const std::string& name, const std::string& code) { write("effects/" + name, "return " + code); }
    void steps(u32 count) {
        for (u32 i = 0; i < count; ++i) {
            effects_.step(STEP);
        }
    }
    Effects effects_{lua_};
};

/// Small steps, like a game would do it without the formula
Particle::Moment walked(const Particle& one, f32 seconds) {
    constexpr int STEPS = 20'000;
    const f32 dt = seconds / STEPS;
    vec3d pos{one.pos};
    vec3d vel{one.vel};
    for (int i = 0; i < STEPS; ++i) {
        const vec3d change = (vel * -as<f64>(one.part->drag)) + vec3d{0, 0, one.part->gravity};
        const vec3d middle = vel + (change * (0.5 * dt));
        pos += middle * as<f64>(dt);
        vel += ((middle * -as<f64>(one.part->drag)) + vec3d{0, 0, one.part->gravity}) * as<f64>(dt);
    }
    return {.pos = vec3f{pos}, .vel = vec3f{vel}};
}
}  // namespace

TEST_F(EffectsTest, TheFormulaIsTheSameAsManySmallSteps) {
    for (const f32 drag : {0.0F, 0.0005F, 0.01F, 1.0F, 8.0F}) {
        for (const f32 gravity : {0.0F, -9.81F, 2.0F}) {
            const EffectPart part{.drag = drag, .gravity = gravity};
            const Particle one{.pos = {1, 2, 3}, .vel = {4, -3, 5}, .part = &part};
            for (const f32 seconds : {0.0F, 0.02F, 0.5F, 3.0F}) {
                const auto is = one.at(seconds);
                const auto should = walked(one, seconds);
                EXPECT_LT(glm::distance(is.pos, should.pos), 0.003F) << drag << " " << gravity << " " << seconds;
                EXPECT_LT(glm::distance(is.vel, should.vel), 0.003F) << drag << " " << gravity << " " << seconds;
            }
        }
    }
}

TEST_F(EffectsTest, TheSameSeedGivesTheSameParticles) {
    look("hit", "{ parts = { { burst = 20, speed = { 1, 5 }, life = { 0.2, 0.9 }, radius = 0.3 }, { burst = 3 } } }");
    Effects other{lua_};
    effects_.play("hit", {.pos = {1, 0, 0}, .seed = 7});
    other.play("hit", {.pos = {1, 0, 0}, .seed = 7});
    steps(1);
    other.step(STEP);
    ASSERT_EQ(effects_.count(), 23);
    for (usize i = 0; i < 23; ++i) {
        EXPECT_EQ(effects_.alive_[i].vel, other.alive_[i].vel);
        EXPECT_EQ(effects_.alive_[i].life, other.alive_[i].life);
    }
    effects_.play("hit", {.pos = {1, 0, 0}});
    steps(1);
    EXPECT_NE(effects_.alive_[23].vel, effects_.alive_[0].vel);
    steps(60);
    EXPECT_EQ(effects_.count(), 0);
    EXPECT_TRUE(effects_.running_.empty());
}

TEST_F(EffectsTest, AConeIsAsWideAsItSays) {
    look("cone", "{ parts = { { burst = 500, speed = 2, cone = 30 } } }");
    effects_.play("cone", {.dir = {0, 3, 0}, .size = 2.0F, .seed = 3});
    steps(1);
    f32 widest = 0.0F;
    vec3f middle{0.0F};
    for (const Particle& one : effects_.alive_) {
        ASSERT_NEAR(glm::length(one.vel), 4.0F, 1e-4F);
        widest = std::max(widest, glm::degrees(std::acos(std::min(one.vel.y / 4.0F, 1.0F))));
        middle += one.vel / 500.0F;
    }
    EXPECT_NEAR(widest, 30.0F, 1.5F);
    EXPECT_NEAR(middle.x, 0.0F, 0.15F);
    EXPECT_NEAR(middle.z, 0.0F, 0.15F);
}

// A bolt at 60 meters per second goes a whole meter in a step.
TEST_F(EffectsTest, TrailsHaveNoGaps) {
    look("trail", "{ parts = { { per_meter = 5, life = 10 } } }");
    for (const f32 speed : {1.0F, 6.0F, 60.0F}) {
        effects_.clear();
        const auto trail = effects_.start("trail", {.pos = {0, 0, 0}});
        for (u32 i = 1; i <= 60; ++i) {
            trail.setPos({speed * STEP * as<f32>(i), 0, 0});
            effects_.step(STEP);
        }
        std::vector<f32> places;
        std::ranges::transform(effects_.alive_, std::back_inserter(places), [](const Particle& one) { return one.pos.x; });
        std::ranges::sort(places);
        ASSERT_NEAR(as<f32>(places.size()), speed * 5.0F, 1.0F);
        for (usize i = 1; i < places.size(); ++i) {
            ASSERT_NEAR(places[i] - places[i - 1], 0.2F, 0.01F) << speed;
        }
    }
}

TEST_F(EffectsTest, ARateIsThatOfASecondWhateverTheSteps) {
    look("fire", "{ parts = { { per_second = 100, life = 5 } } }");
    for (const u32 rate : {20U, 60U, 144U}) {
        effects_.clear();
        const auto fire = effects_.start("fire", {});
        for (u32 i = 0; i < rate; ++i) {
            effects_.step(1.0F / as<f32>(rate));
        }
        EXPECT_NEAR(as<f32>(effects_.count()), 100.0F, 1.0F) << rate;
        // They are born all the time, and not in heaps.
        std::vector<f32> ages;
        std::ranges::transform(effects_.alive_, std::back_inserter(ages), [](const Particle& one) { return one.age; });
        std::ranges::sort(ages);
        for (usize i = 1; i < ages.size(); ++i) {
            ASSERT_NEAR(ages[i] - ages[i - 1], 0.01F, 0.002F);
        }
    }
    auto weak = effects_.start("fire", {});
    effects_.clear();
    weak = effects_.start("fire", {});
    weak.setStrength(0.5F);
    steps(60);
    EXPECT_NEAR(as<f32>(effects_.count()), 50.0F, 1.0F);
    weak.reset();
    steps(60);
    EXPECT_NEAR(as<f32>(effects_.count()), 50.0F, 1.0F) << "What is there lives on, but nothing new comes.";
    EXPECT_TRUE(effects_.running_.empty());
}

TEST_F(EffectsTest, WhatMattersLeastGoesFirst) {
    limit("200");
    look("spark", "{ importance = 0.3, parts = { { burst = 40, life = 100 } } }");
    look("bolt", "{ importance = 4, parts = { { burst = 40, life = 100 } } }");
    const auto of = [&](f32 importance) { return std::ranges::count(effects_.alive_, importance, &Particle::importance); };
    for (u32 i = 0; i < 30; ++i) {
        effects_.play("spark", {});
        steps(1);
    }
    EXPECT_LE(effects_.count(), 200);
    EXPECT_GT(effects_.count(), 100);
    for (u32 i = 0; i < 20; ++i) {
        const auto before = of(4.0F);
        effects_.play("bolt", {});
        steps(1);
        EXPECT_GE(of(4.0F), std::min<isize>(before + 1, 200)) << i << ": a burst has at least one.";
    }
    EXPECT_LE(effects_.count(), 200);
    EXPECT_GT(of(4.0F), 150);
    // What is only as important as everything else has to wait.
    for (u32 i = 0; i < 20 && of(4.0F) < 200; ++i) {
        effects_.play("bolt", {});
        steps(1);
    }
    ASSERT_EQ(of(4.0F), 200);
    std::vector<vec3f> before;
    std::ranges::transform(effects_.alive_, std::back_inserter(before), &Particle::vel);
    effects_.play("bolt", {});
    effects_.play("spark", {});
    steps(1);
    std::vector<vec3f> after;
    std::ranges::transform(effects_.alive_, std::back_inserter(after), &Particle::vel);
    EXPECT_EQ(before, after);
}

// A bolt that matters has its trail, also when embers have filled everything.
TEST_F(EffectsTest, AnImportantTrailFindsPlace) {
    limit("200");
    look("spark", "{ importance = 0.5, parts = { { burst = 400, life = 100 } } }");
    look("trail", "{ importance = 4, parts = { { per_meter = 5, life = 100 } } }");
    for (u32 i = 0; i < 40; ++i) {
        effects_.play("spark", {});
        steps(1);
    }
    const auto trail = effects_.start("trail", {});
    for (u32 i = 1; i <= 10; ++i) {
        trail.setPos({as<f32>(i), 0, 0});
        steps(1);
    }
    EXPECT_GE(std::ranges::count(effects_.alive_, 4.0F, &Particle::importance), 49);
    EXPECT_LE(effects_.count(), 200);
}

// Pictures of a step show the time before it, so nothing may be gone too early.
TEST_F(EffectsTest, ShortLivesAreSeen) {
    look("short", "{ light = { power = 1, fades = 0.01 }, parts = { { burst = 1, life = 0.01 } } }");
    effects_.play("short", {});
    steps(1);
    ASSERT_EQ(effects_.count(), 1);
    ASSERT_EQ(effects_.lights_.size(), 1);
    EXPECT_EQ(effects_.lights_[0].at(0.0F).intensity.r, 0.0F) << "Particles are not there yet, too.";
    EXPECT_GT(effects_.lights_[0].at(1.0F).intensity.r, 3.0F);
    steps(1);
    ASSERT_EQ(effects_.count(), 1) << "It is there between the last two steps.";
    EXPECT_LT(effects_.alive_[0].age - STEP, effects_.alive_[0].life);
    ASSERT_EQ(effects_.lights_.size(), 1);
    EXPECT_GT(effects_.lights_[0].at(0.0F).intensity.r, 3.0F);
    EXPECT_EQ(effects_.lights_[0].at(1.0F).intensity.r, 0.0F);
    steps(1);
    EXPECT_EQ(effects_.count(), 0);
    EXPECT_TRUE(effects_.lights_.empty());
}

TEST_F(EffectsTest, ALightMovesWithItsEffect) {
    look("bolt", "{ light = { power = 1 } }");
    const auto bolt = effects_.start("bolt", {});
    steps(1);
    bolt.setPos({1, 0, 0});
    steps(1);
    EXPECT_NEAR(effects_.lights_.at(0).at(0.25F).center.x, 0.25F, 1e-5F);
}

TEST_F(EffectsTest, SizeIsForTheWholeWay) {
    look("hit", "{ parts = { { burst = 20, speed = { 1, 5 }, gravity = -9, drag = 1, life = 10 } } }");
    effects_.play("hit", {.size = 1.0F, .seed = 7});
    steps(1);
    effects_.play("hit", {.size = 2.0F, .seed = 7});
    steps(1);
    for (usize i = 0; i < 20; ++i) {
        const vec3f small = effects_.alive_[i].at(0.7F).pos;
        const vec3f large = effects_.alive_[i + 20].at(0.7F).pos;
        EXPECT_LT(glm::distance(small * 2.0F, large), 1e-4F);
    }
}

TEST_F(EffectsTest, TheLightDoesNotDependOnTheParticles) {
    look("flash", R"({ light = { color = "#ff0000", power = 8, size = 0.5, fades = 0.5 }, parts = { { burst = 50, life = 100 } } })");
    const auto light = [&](const std::string& most) {
        limit(most);
        effects_.clear();
        effects_.play("flash", {.pos = {1, 2, 3}, .size = 2.0F});
        steps(1);
        EXPECT_EQ(effects_.lights_.size(), 1);
        return effects_.lights_.front().now;
    };
    const auto rich = light("4096");
    const auto poor = light("16");
    EXPECT_EQ(rich.intensity, poor.intensity);
    EXPECT_EQ(rich.center, vec3f(1, 2, 3));
    EXPECT_NEAR(rich.intensity.r, 32.0F * 3.14159F, 0.01F) << "A white card shows a part of 1 / pi of it.";
    EXPECT_EQ(rich.intensity.g, 0.0F);
    EXPECT_EQ(rich.half_width, 1.0F);
    f32 before = rich.intensity.r;
    for (u32 i = 0; i < 28; ++i) {
        steps(1);
        ASSERT_LT(effects_.lights_.at(0).now.intensity.r, before);
        before = effects_.lights_.at(0).now.intensity.r;
    }
    steps(4);
    EXPECT_TRUE(effects_.lights_.empty());

    look("torch", "{ light = { power = 1, fades = 0.2 } }");
    auto torch = effects_.start("torch", {});
    steps(500);
    ASSERT_EQ(effects_.lights_.size(), 1);
    EXPECT_NEAR(effects_.lights_[0].now.intensity.r, 3.14159F, 1e-4F) << "It does not get weaker.";
    torch.reset();
    steps(15);
    EXPECT_TRUE(effects_.lights_.empty());
}

TEST_F(EffectsTest, AChangedFileIsThereAtOnceAndAWrongOneChangesNothing) {
    look("fire", "{ parts = { { per_second = 60, life = 0.1, size = 1 } } }");
    const auto fire = effects_.start("fire", {});
    const auto has_size = [&](f32 size) { return std::ranges::contains(effects_.alive_, size, [](const Particle& one) { return one.part->size.x; }); };
    steps(3);
    const auto change = [&](const std::string& code) { effects_.reload(lua_.reload(write("effects/fire", "return " + code))); };
    change("{ parts = { { per_second = 60, life = 0.1, size = 3 }, { per_second = 60 } } }");
    steps(1);
    EXPECT_EQ(effects_.alive_.front().part->size.x, 1.0F) << "Those that live keep their look.";
    EXPECT_EQ(effects_.alive_.back().part->size.x, 0.1F);
    steps(10);
    EXPECT_TRUE(has_size(3.0F));
    EXPECT_FALSE(has_size(1.0F));
    EXPECT_EQ(effects_.all_looks_.size(), 1) << "Nobody needs the old one any more.";
    change("{ parts = { { life = 2 } } }");
    EXPECT_FALSE(lua_.errors().empty());
    lua_.clearErrors();
    steps(10);
    EXPECT_TRUE(has_size(3.0F));

    // Nobody dies of a name that does not exist, and it is said once.
    effects_.play("nothing", {});
    EXPECT_FALSE(effects_.start("nothing", {}));
    steps(1);
    lua_.clearErrors();
}

TEST_F(EffectsTest, MistakesHaveTheirPlace) {
    const auto error = [&](const std::string& code) {
        look("wrong", code);
        lua_.reload({"effects/wrong.lua"});
        effects_.looks_.clear();
        std::ignore = effects_.find("wrong");
        std::string all;
        std::ranges::for_each(lua_.errors(), [&](const std::string& text) { all += text + "\n"; });
        lua_.clearErrors();
        return all;
    };
    EXPECT_TRUE(error("{ parts = { { life = 2 } } }").contains("nothing to see"));
    EXPECT_TRUE(error("{}").contains("needs a part, or a light"));
    EXPECT_TRUE(error("{ parts = { { burst = 1, color = 3 } } }").contains("expected a color, or two like"));
    EXPECT_TRUE(error("{ parts = { { burst = 1, life = -1 } } }").contains("life"));
    EXPECT_TRUE(error("{ parts = { { burst = 1, frame = 2 } } }").contains("frames"));
    EXPECT_EQ(error(R"({ parts = { { burst = 1, color = "red" }, { burst = 1, color = { "red", "#00000000" } } } })"), "");
}

TEST_F(EffectsTest, ColorsOfAFileBecomeLinear) {
    look("fire", R"({ parts = { { burst = 1, color = { "#808080", "#ff000080" } } } })");
    const auto look = effects_.find("fire");
    ASSERT_TRUE(look);
    EXPECT_NEAR(look->parts[0].color.from.r, 0.2159F, 1e-3F);
    EXPECT_NEAR(look->parts[0].color.to.r, 1.0F, 1e-3F);
    EXPECT_NEAR(look->parts[0].color.to.a, 0.502F, 1e-3F);
}

TEST_F(EffectsTest, HandlesMayLiveLonger) {
    look("fire", "{ parts = { { per_second = 60 } } }");
    EffectHnd fire;
    {
        Effects effects{lua_};
        fire = effects.start("fire", {});
        effects.step(STEP);
    }
    fire.setPos({1, 2, 3});
    fire.reset();
    EXPECT_FALSE(fire);
}

TEST_F(EffectsTest, PausesAndStrangeNumbers) {
    look("fire", "{ parts = { { per_second = 600, per_meter = 5, burst = 2 } } }");
    const auto fire = effects_.start("fire", {});
    steps(5);
    const auto count = effects_.count();
    SceneView view;
    effects_.step(0.0F);
    effects_.draw(view);
    EXPECT_EQ(view.particles.alive.size(), count);
    EXPECT_EQ(view.particles.dt, 0.0F) << "So the picture is the same at any time of a pause.";
    fire.setPos(vec3f{std::nanf("")});
    steps(5);
    EXPECT_EQ(effects_.count(), count);
    fire.setStrength(std::nanf(""));
    fire.setPos({1, 0, 0});
    steps(1);
    EXPECT_EQ(effects_.count(), count) << "That is no strength at all.";
    fire.setStrength(1.0F);
    for (const f32 far : {1e9F, 1e20F, std::numeric_limits<f32>::max(), 0.0F}) {
        fire.setPos({far, 0, 0});
        fire.setDir(vec3f{0.0F});
        effects_.alive_.clear();
        steps(1);
        EXPECT_GE(effects_.count(), 1000) << far;
        EXPECT_LE(effects_.count(), 1024 + 11) << far;
    }
    effects_.alive_.clear();
    fire.setPos({1, 0, 0});
    steps(1);
    EXPECT_LE(effects_.count(), 1024 + 11);
    effects_.alive_.clear();
    steps(1);
    EXPECT_LE(effects_.count(), 11) << "All of it is forgotten.";
}

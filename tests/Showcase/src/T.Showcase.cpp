#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "Cave.h"
#include "EngineTest.h"
#include "Graveyard.h"
#include "Island.h"
#include "Showcase.h"
#include "Swarm.h"
#include "mle/lua/Sol.h"
#include "mle/ui/TestUI.h"
#include "mle/window/Window.h"

namespace showcase {
namespace {
class ShowcaseTest : public EngineTest {
  protected:
    void SetUp() override {
        Client::i().lua().clearErrors();
        // Without a graphics card, a picture of the throne hall takes a second, and most of these tests need none. Those that do call resize().
        resize({0, 0});
        journey_ = std::make_shared<Journey>();
    }
    void TearDown() override {
        EXPECT_TRUE(Client::i().lua().errors().empty()) << Client::i().lua().errors().front();
        EngineTest::TearDown();
        journey_.reset();
    }
    /// The player has it at once, without the ride before.
    void play(SceneId id) {
        show(id, Mode::PLAY);
        show_->has_opened_ = true;
        show_->camera_.follow(0.0F);
        frames(1);
    }
    void show(SceneId id, Mode mode) {
        journey_->mode = mode;
        auto layer = std::make_unique<Showcase>(journey_, id);
        show_ = layer.get();
        open(std::move(layer));
        frames(1);
    }
    /// The layer that is there now, after a journey to another scene
    void arrive() {
        for (int i = 0; i < 2000 && (Client::i().loading() != nullptr || i < 60); ++i) {
            frames(1);
        }
        show_ = static_cast<Showcase*>(Client::i().layers_.visible().front().layer.get());
        ASSERT_NE(show_, nullptr);
    }
    static void press(std::string_view key) {
        input(input::EventType::PRESS, key);
        frames(1);
        input(input::EventType::RELEASE, key);
        frames(1);
    }
    [[nodiscard]] Params& params() const { return journey_->params; }
    [[nodiscard]] vec2f pos() const { return show_->player_.pos(); }
    [[nodiscard]] const Graveyard& graveyard() const { return static_cast<const Graveyard&>(*show_->stage_); }
    [[nodiscard]] Island& island() const { return static_cast<Island&>(*show_->stage_); }
    [[nodiscard]] Cave& cave() const { return static_cast<Cave&>(*show_->stage_); }
    [[nodiscard]] Swarm& swarm() const { return static_cast<Swarm&>(*show_->stage_); }
    /// Only the stage goes on, which is much faster than everything.
    void live(f32 seconds) const {
        constexpr f32 STEP = 1.0F / 60.0F;
        for (i32 i = 0; i < std::lround(seconds / STEP); ++i) {
            show_->stage_->step(STEP, pos(), Player::RADIUS, params());
        }
    }
    void at(f32 hour) const {
        std::ignore = params().sun.speed.set(0.0F);
        std::ignore = params().sun.hour.set(hour);
    }
    /// What the stage adds to the picture
    [[nodiscard]] SceneView view() const {
        SceneView ret;
        show_->player_.show(ret);
        show_->stage_->show(ret, pos(), params());
        return ret;
    }
    /// Runs a line of Lua, as a button of a panel does.
    static void lua(const std::string& code) { EXPECT_TRUE(Client::i().lua().run(code).has_value()) << code; }

    /// Shows the UI as in a window of 1280 x 720. Nothing is drawn that way.
    static void layOut() {
        UI::i().resize({1280, 720}, 1.0F);
        TestUI::settle();
    }
    /// With the mouse
    static void click(std::string_view element) { drag(element, element); }
    static void drag(std::string_view from, std::string_view to) {
        layOut();
        const u32 first = TestUI::find(from);
        ASSERT_NE(first, ui::NONE) << from;
        const vec2f begin = TestUI::placeOn(first);
        const auto move = [](vec2f place) {
            Input::i().push({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = place, .value = {20.0F, 0.0F}});
            TestUI::update();
        };
        move(begin + vec2f{1.0F, 0.0F});
        move(begin);
        TestUI::pressButton(input::Source::MOUSE_LEFT, true);
        if (from != to) {
            const u32 second = TestUI::find(to);
            ASSERT_NE(second, ui::NONE) << to;
            const ui::Box end = UI::i().tree_[second].box;
            move(begin + vec2f{10.0F, 0.0F});
            move(end.middle() - vec2f{5.0F, 0.0F});
            move(end.middle());
        }
        TestUI::pressButton(input::Source::MOUSE_LEFT, false);
        TestUI::settle();
    }
    /// What does not fit, at the smallest and the largest size of the UI
    static std::vector<std::string> misfits() {
        std::vector<std::string> all;
        const f32 before = UI::i().scale_.get();
        for (const vec2u size : {vec2u{1280, 720}, vec2u{2560, 1080}}) {
            for (const f32 scale : {0.7F, 1.5F}) {
                std::ignore = UI::i().scale_.set(scale);
                UI::i().resize(size, 1.0F);
                TestUI::settle();
                std::ranges::copy(TestUI::misfits(), std::back_inserter(all));
            }
        }
        std::ignore = UI::i().scale_.set(before);
        return all;
    }

    /// Most tests are not about the picture, and the processor draws it.
    static constexpr vec2u SMALL{64, 36};
    std::shared_ptr<Journey> journey_;
    Showcase* show_ = nullptr;
};
}  // namespace

TEST_F(ShowcaseTest, EachSceneIsDrawnWithAllItsLight) {
    resize(SMALL);
    for (const SceneId id : SCENES) {
        play(id);
        frames(2);
        const auto lit = picture();
        const auto bright = std::ranges::count_if(lit.pixels, [](u8 value) { return value > 60; });
        EXPECT_GT(bright, std::ssize(lit.pixels) / 20) << enumName(id);
    }
}

TEST_F(ShowcaseTest, KeysMoveThePlayerAndWallsStopThem) {
    play(SceneId::SWARM);
    const vec2f start = pos();
    input(input::EventType::PRESS, "d");
    frames(30);
    EXPECT_GT(pos().x, start.x + 1.5F);
    EXPECT_NEAR(pos().y, start.y, 0.1F);
    input(input::EventType::RELEASE, "d");
    show_->player_.put({3.0F, 14.0F}, 0.0F);
    input(input::EventType::PRESS, "w");
    frames(60);
    EXPECT_GT(pos().y, 15.0F);
    EXPECT_LT(pos().y, 16.5F);
}

// Each line is a CVar that exists, and has a text in both languages. Each number can go to its ends in each scene, and the engine does not complain.
TEST_F(ShowcaseTest, EachPageOfThePanelWorksInEachScene) {
    for (const SceneId id : SCENES) {
        play(id);
        lua("G.panel(true)");
        frames(1);
        std::vector<Topic> topics{Topic::SUN, Topic::FOG, Topic::PICTURE, Topic::CAMERA, Topic::SOUND, Topic::UI};
        std::ranges::copy(show_->place_.topics, std::back_inserter(topics));
        for (const Topic topic : topics) {
            const auto name = toLower(enumName(topic));
            lua(fmt::format("G.topic('{}')", name));
            for (const auto* language : {"en", "pt"}) {
                lua(fmt::format("cvars['ui.language'] = '{}'", language));
                frames(2);
                EXPECT_NE(TestUI::find(fmt::format("panel/{}", name)), ui::NONE) << name;
                EXPECT_EQ(misfits(), std::vector<std::string>{}) << language << ", " << enumName(id) << ", " << name;
            }
            lua("cvars.reset('ui.language')");
            for (const auto* end : {"min", "max"}) {
                lua(fmt::format(R"(
                    for _, topic in ipairs(require("topics")) do
                        for _, line in ipairs(topic.id == "{0}" and topic.lines or {{}}) do
                            local name = type(line) == "string" and line or line.item or line.colors or line.images
                            local var = cvars.info(name)
                            if var.{1} and name:find("^show%.") then cvars[name] = var.{1} end
                        end
                    end)",
                                name, end));
                frames(3);
                for (const f32 number :
                     {show_->camera_.camera().now.pos.x, show_->camera_.camera().now.pos.z, show_->mood_.day.sun_power, show_->mood_.exposure}) {
                    EXPECT_TRUE(std::isfinite(number)) << name << ", " << end;
                }
            }
            lua("local names = {} for _, topic in ipairs(require('topics')) do for _, line in ipairs(topic.lines) do names[#names + 1] = type(line) == "
                "'string' "
                "and line or line.item or line.colors or line.images end end G.reset(names)");
        }
    }
}

TEST_F(ShowcaseTest, BothLanguagesHaveAllTexts) {
    play(SceneId::THRONE);
    lua(R"(
        local own, engine = require("languages"), require("mle/languages")
        for name in pairs(own.en) do assert(own.pt[name], name) end
        for name in pairs(engine.en) do assert(name == "ui.language.en" or engine.pt[name], name) end
        for _, id in ipairs(live.scenes) do assert(own.en["scene." .. id] and own.en["scene." .. id .. ".about"], id) end
        for _, topic in ipairs(require("topics")) do
            for _, name in ipairs({ "topic." .. topic.id, "topic." .. topic.id .. ".about" }) do assert(own.en[name], name) end
            for _, line in ipairs(topic.lines) do local title = type(line) == "table" and line.title assert(not title or own.en["group." .. title], title) end
            for _, act in ipairs(topic.acts or {}) do assert(own.en["act." .. act], act) end
            for _, line in ipairs(topic.lines) do
                local name = type(line) == "string" and line or line.item or line.colors or line.images
                assert(own.en[name] or engine.en[name], name)
                local var = cvars.info(name)
                for _, choice in ipairs(var.type == "enum" and var.choices or {}) do
                    assert(own.en[name .. "." .. choice] or engine.en[name .. "." .. choice], name .. "." .. choice)
                end
            end
        end)");
}

TEST_F(ShowcaseTest, TheMenuShowsAllScenesAndOpensThem) {
    show(SceneId::THRONE, Mode::MENU);
    for (const auto* language : {"en", "pt"}) {
        lua(fmt::format("cvars['ui.language'] = '{}'", language));
        EXPECT_EQ(misfits(), std::vector<std::string>{}) << language;
    }
    lua("cvars.reset('ui.language')");
    EXPECT_FALSE(show_->plays());
    // The scene behind it goes on, and the camera too.
    const vec3f before = show_->camera_.camera().now.pos;
    frames(30);
    EXPECT_GT(glm::distance(show_->camera_.camera().now.pos, before), 0.1F);

    click("scenes/swarm");
    arrive();
    EXPECT_EQ(show_->id_, SceneId::SWARM);
    EXPECT_EQ(show_->mode_, Mode::PLAY);
    EXPECT_EQ(show_->camera_.kind(), Cameraman::Kind::RIDE);
    frames(as<u32>(show_->place_.opening.seconds * 60.0F) + 10);
    EXPECT_TRUE(show_->plays());
}

TEST_F(ShowcaseTest, EscapeOpensTheMenuAndClosesIt) {
    play(SceneId::THRONE);
    press("escape");
    EXPECT_EQ(show_->mode_, Mode::MENU);
    press("escape");
    EXPECT_EQ(show_->mode_, Mode::PLAY);
    frames(80);
    EXPECT_TRUE(show_->plays()) << "without the ride of the beginning";
}

TEST_F(ShowcaseTest, NumberKeysGoToTheOtherScenes) {
    play(SceneId::THRONE);
    ASSERT_EQ(params().fog.density.set(1.7F), Result::OK);
    press("5");
    EXPECT_NE(TestUI::find("dark"), ui::NONE);
    arrive();
    EXPECT_EQ(show_->id_, SceneId::SWARM);
    EXPECT_EQ(params().fog.density.get(), 0.2F) << "each scene begins with its own numbers";
    EXPECT_EQ(params().picture.outline.get(), 2.0F);
    EXPECT_NE(TestUI::find("light"), ui::NONE);
}

TEST_F(ShowcaseTest, ResetGoesBackToTheNumbersOfTheScene) {
    play(SceneId::SWARM);
    ASSERT_EQ(params().sun.hour.set(3.0F), Result::OK);
    lua("G.panel(true) G.topic('sun')");
    frames(1);
    click("head/reset");
    EXPECT_NEAR(params().sun.hour.get(), 22.5F, 0.001F);
}

TEST_F(ShowcaseTest, TheCommandLineWinsInTheFirstScene) {
    ASSERT_EQ(params().sun.hour.set(5.0F), Result::OK);
    play(SceneId::SWARM);
    EXPECT_EQ(params().sun.hour.get(), 5.0F);
    play(SceneId::SWARM);
    EXPECT_NEAR(params().sun.hour.get(), 22.5F, 0.001F);
}

TEST_F(ShowcaseTest, TheTourGoesFromSceneToScene) {
    show(SceneId::THRONE, Mode::TOUR);
    frames(as<u32>(show_->place_.tour.seconds * 60.0F) + 10);
    arrive();
    EXPECT_EQ(show_->id_, SceneId::GRAVEYARD);
    EXPECT_EQ(show_->mode_, Mode::TOUR);
    press("space");
    EXPECT_EQ(show_->mode_, Mode::PLAY);
}

TEST_F(ShowcaseTest, SomebodyCanFlyTheCameraAndStopTheTime) {
    play(SceneId::THRONE);
    frames(30);
    press("p");
    ASSERT_EQ(show_->mode_, Mode::PHOTO);
    const Camera before = show_->camera_.camera().now;
    const vec2f stood = pos();
    input(input::EventType::PRESS, "w");
    input(input::EventType::PRESS, "e");
    frames(60);
    input(input::EventType::RELEASE, "w");
    input(input::EventType::RELEASE, "e");
    const Camera after = show_->camera_.camera().now;
    EXPECT_GT(after.pos.y, before.pos.y + 3.0F);
    EXPECT_GT(after.pos.z, before.pos.z + 3.0F);
    EXPECT_NEAR(std::abs(glm::dot(after.turn, before.turn)), 1.0F, 0.001F) << "it looks where it has looked";
    EXPECT_EQ(pos(), stood);
    press("space");
    EXPECT_TRUE(Client::i().clock().stands());
    press("escape");
    EXPECT_EQ(show_->mode_, Mode::PLAY);
    EXPECT_FALSE(Client::i().clock().stands());
    frames(80);
    EXPECT_NEAR(show_->camera_.camera().now.pos.y, before.pos.y, 0.05F);
}

TEST_F(ShowcaseTest, FiresCanBePutOutAndLit) {
    play(SceneId::THRONE);
    frames(30);
    auto& things = show_->props_.things_;
    const auto burning = [&] {
        return std::ranges::count_if(things, [](const auto& thing) { return thing.at.fire > 0.0F && thing.fire.strength.now > 0.5F; });
    };
    const auto all = burning();
    ASSERT_GT(all, 0);
    const auto one = std::ranges::find_if(things, [](const auto& thing) { return thing.at.fire > 0.0F; });
    show_->player_.put(one->at.pos() + vec2f{0.0F, -1.0F}, 0.0F);
    frames(1);
    EXPECT_TRUE(show_->props_.inReach(pos()).has_value());
    press("e");
    frames(40);
    EXPECT_EQ(burning(), all - 1);
    lua("G.act('dark')");
    frames(400);
    EXPECT_EQ(burning(), 0);
    lua("G.act('light')");
    frames(400);
    EXPECT_EQ(burning(), all);
}

TEST_F(ShowcaseTest, TheKingHasSteps) {
    play(SceneId::THRONE);
    const auto& stage = show_->place_.podiums.at(0);
    show_->player_.put({0.0F, stage.center.y - (stage.size.y / 2.0F) - 1.0F}, 0.0F);
    EXPECT_EQ(show_->place_.heightAt(pos()), 0.0F);
    f32 last = 0.0F;
    input(input::EventType::PRESS, "w");
    for (i32 i = 0; i < 90; ++i) {
        frames(1);
        const f32 height = show_->player_.place().now.position.z;
        EXPECT_GE(height, last);
        EXPECT_LT(height, last + 0.1F);
        last = height;
    }
    input(input::EventType::RELEASE, "w");
    EXPECT_EQ(last, stage.height);
    // From the side there is no way up.
    show_->player_.put({stage.size.x, stage.center.y}, 0.0F);
    input(input::EventType::PRESS, "a");
    frames(120);
    input(input::EventType::RELEASE, "a");
    EXPECT_EQ(show_->place_.heightAt(pos()), 0.0F);
}

TEST_F(ShowcaseTest, TheGuestsDrinkToTheKing) {
    play(SceneId::THRONE);
    const auto& things = show_->props_.things_;
    const auto drinking = [&] { return std::ranges::count_if(things, [](const auto& thing) { return thing.toast && thing.toast_left > 0.0F; }); };
    const auto guests = std::ranges::count_if(things, [](const auto& thing) { return static_cast<bool>(thing.toast); });
    ASSERT_GT(guests, 20);
    const auto king = std::ranges::find_if(things, [](const auto& thing) { return thing.at.role == Place::Role::HOST; });
    ASSERT_NE(king, things.end());
    show_->player_.put(king->at.pos() - vec2f{0.0F, 2.0F}, 0.0F);
    frames(2);
    EXPECT_EQ(drinking(), 0);
    press("e");
    frames(20);
    EXPECT_GT(drinking(), 0);
    EXPECT_LT(drinking(), guests) << "Those who are close to him come first.";
    frames(180);
    EXPECT_EQ(drinking(), guests);
    frames(260);
    EXPECT_EQ(drinking(), 0);
    lua("G.act('toast')");
    frames(200);
    EXPECT_EQ(drinking(), guests);
}

TEST_F(ShowcaseTest, TheBellWakesTheDead) {
    play(SceneId::GRAVEYARD);
    const auto& dead = graveyard().dead_;
    const auto bodies = show_->place_.obstacles();
    ASSERT_EQ(dead.graves(), 12U);
    frames(60);
    EXPECT_EQ(dead.up(), 0U);
    EXPECT_EQ(view().models.size(), 2U + 1U + 8U + graveyard().crows_.sitting());
    const auto bell = std::ranges::find(show_->place_.things, Place::Role::BELL, &Place::Thing::role);
    ASSERT_NE(bell, show_->place_.things.end());
    show_->player_.put(bell->pos() - vec2f{0.0F, 1.5F}, 0.0F);
    frames(1);
    press("e");
    EXPECT_GT(std::abs(graveyard().swing_.now), 0.01F);
    frames(70);
    EXPECT_GT(dead.up(), 0U);
    EXPECT_LT(dead.up(), params().dead.number.get()) << "Those who are close to it come first.";
    const auto walk = [&](i32 steps) {
        for (i32 i = 0; i < steps; ++i) {
            frames(1);
            for (const auto& one : dead.all_) {
                if (one.does != Dead::Does::COMES && one.does != Dead::Does::LEAVES && one.does != Dead::Does::DANCES) {
                    continue;
                }
                for (const auto& body : bodies) {
                    EXPECT_GT(glm::distance(one.pos, body.pos), body.radius) << i;
                }
            }
        }
    };
    walk(1500);
    EXPECT_EQ(dead.dancing(), params().dead.number.get());
    // All around the tree, and nobody in the arms of another.
    f32 closest = 100.0F;
    for (usize i = 0; i < params().dead.number.get(); ++i) {
        EXPECT_NEAR(glm::length(dead.all_[i].pos), 4.3F, 0.5F) << i;
        for (usize j = 0; j < i; ++j) {
            closest = std::min(closest, glm::distance(dead.all_[i].pos, dead.all_[j].pos));
        }
    }
    EXPECT_GT(closest, 1.6F);
    // All of them make the same step.
    for (usize i = 1; i < params().dead.number.get(); ++i) {
        EXPECT_NEAR(dead.all_[i].anim.newest().time, dead.all_[0].anim.newest().time, 0.03F) << i;
    }
    EXPECT_EQ(std::ranges::count_if(view().held_lamps, [](const HeldLamp& one) { return one.lamp.reach == 14.0F; }), 1 + params().dead.lanterns.get());

    // More of them, and then all go back.
    ASSERT_EQ(params().dead.number.set(12U), Result::OK);
    walk(1200);
    EXPECT_EQ(dead.dancing(), 12U);
    lua("G.act('bell')");
    walk(1800);
    EXPECT_EQ(dead.up(), 0U);
    for (const auto& one : dead.all_) {
        EXPECT_LT(glm::distance(one.pos, one.grave), 0.6F);
    }
}

TEST_F(ShowcaseTest, TheMusicOfTheGraveyardIsLouderForTheDance) {
    play(SceneId::GRAVEYARD);
    frames(30);
    EXPECT_EQ(params().sound.danger.get(), 0.0F);
    lua("G.act('bell')");
    frames(1500);
    EXPECT_EQ(params().sound.danger.get(), 1.0F);
    // The slider of the panel works all the same.
    ASSERT_EQ(params().sound.danger.set(0.4F), Result::OK);
    frames(30);
    EXPECT_EQ(params().sound.danger.get(), 0.4F);
    lua("G.act('bell')");
    frames(400);
    EXPECT_EQ(params().sound.danger.get(), 0.0F);
}

TEST_F(ShowcaseTest, NobodyCatchesAColdLight) {
    play(SceneId::GRAVEYARD);
    const auto& wisps = graveyard().wisps_.all_;
    frames(60);
    ASSERT_EQ(wisps.size(), params().night.wisps.get());
    f32 far = 0.0F;
    const vec3f start = wisps[0].pos.now;
    for (i32 i = 0; i < 600; ++i) {
        // Always after the same one, as fast as he can run
        const vec2f way = vec2f{wisps[0].pos.now} - pos();
        show_->player_.put(pos() + (way * std::min(0.1F / glm::length(way), 1.0F)), 0.0F);
        const vec3f before = wisps[0].pos.now;
        frames(1);
        EXPECT_LT(glm::distance(wisps[0].pos.now, before), 0.16F);
        far = std::max(far, glm::distance(wisps[0].pos.now, start));
        if (i > 120) {
            EXPECT_GT(glm::distance(vec2f{wisps[0].pos.now}, pos()), 0.5F) << i;
        }
    }
    EXPECT_GT(far, 3.0F);
    for (const auto& one : wisps) {
        EXPECT_GT(one.pos.now.z, 0.1F);
        EXPECT_LT(one.pos.now.z, 1.6F);
    }
    // The light is where the ball is.
    const auto seen = view();
    const auto held = std::ranges::find_if(seen.held_lamps, [](const HeldLamp& one) { return one.lamp.reach == 7.0F; });
    ASSERT_NE(held, seen.held_lamps.end());
    EXPECT_TRUE(seen.models.at(held->held_by).is_lamp);
    EXPECT_EQ(seen.models.at(held->held_by).place.now.position, wisps[0].pos.now);
}

TEST_F(ShowcaseTest, CrowsFlyAwayAndComeBack) {
    play(SceneId::GRAVEYARD);
    const auto& crows = graveyard().crows_;
    const usize all = crows.all_.size();
    ASSERT_GT(all, 4U);
    frames(30);
    ASSERT_EQ(crows.sitting(), all);
    const auto fly = [&](i32 steps) {
        for (i32 i = 0; i < steps; ++i) {
            frames(1);
            for (const auto& one : crows.all_) {
                if (one.does != Crows::Does::IS_AWAY && one.seconds < 3.4F) {
                    EXPECT_LT(glm::distance(one.place.now.position, one.place.before.position), 0.3F) << "Nothing jumps.";
                }
            }
        }
    };
    show_->player_.put(vec2f{crows.all_[0].perch} - vec2f{0.0F, 1.5F}, 0.0F);
    fly(60);
    EXPECT_EQ(crows.sitting(), all - 1);
    EXPECT_GT(crows.all_[0].place.now.position.z, crows.all_[0].perch.z + 1.0F);
    show_->player_.put(show_->place_.start, 0.0F);
    fly(60 * 25);
    EXPECT_EQ(crows.sitting(), all);
    EXPECT_LT(glm::distance(crows.all_[0].place.now.position, crows.all_[0].perch), 0.05F);
}

TEST_F(ShowcaseTest, ALightningIsBrightForAMoment) {
    play(SceneId::GRAVEYARD);
    const auto power = [&] { return view().day.sun_power; };
    const f32 calm = power();
    const vec3f moon = view().day.sun_dir;
    lua("G.act('flash')");
    f32 bright = 0.0F;
    i32 lit = 0;
    for (i32 i = 0; i < 60; ++i) {
        frames(1);
        bright = std::max(bright, power());
        lit += power() > calm + 0.5F ? 1 : 0;
    }
    EXPECT_GT(bright, params().night.lightning.get() * 0.7F);
    EXPECT_GT(lit, 5);
    EXPECT_LT(lit, 45);
    EXPECT_EQ(power(), calm);
    EXPECT_EQ(view().day.sun_dir, moon);
    EXPECT_EQ(graveyard().crows_.sitting(), 0U) << "The thunder scares them.";
}

TEST_F(ShowcaseTest, TheTourOfTheGraveyardWakesTheDead) {
    show(SceneId::GRAVEYARD, Mode::TOUR);
    for (i32 i = 0; i < 1500 && !graveyard().dead_.awake(); ++i) {
        frames(1);
    }
    EXPECT_TRUE(graveyard().dead_.awake());
}

TEST_F(ShowcaseTest, APumpkinOnlyShinesOutOfItsHoles) {
    play(SceneId::GRAVEYARD);
    frames(60);
    SceneView all;
    Extras extras;
    show_->props_.show(all, extras, params());
    i32 hollow = 0;
    for (const auto& model : all.models) {
        if (model.model.name().contains("jack_")) {
            EXPECT_FALSE(model.holds_lamp);
            ++hollow;
        }
    }
    EXPECT_EQ(hollow, 4);
    EXPECT_TRUE(std::ranges::any_of(all.models, [](const auto& model) { return model.model.name().contains("post_lantern") && model.holds_lamp; }));
}

TEST_F(ShowcaseTest, TheLandGoesUpAndDownAndComesBack) {
    play(SceneId::ISLAND);
    Land& land = island().land_;
    const std::vector<f32> old{land.field().heights().begin(), land.field().heights().end()};
    constexpr vec2f SEA{4, -25};
    EXPECT_LT(land.field().height(SEA), -1.5F);
    land.pull(SEA, 4.0F, 3.5F);
    live(0.1F);
    EXPECT_GT(land.field().height(SEA), 0.5F);
    EXPECT_LT(land.field().height(SEA + vec2f{4.5F, 0.0F}), -1.5F) << "Not farther than the brush";
    land.pull(SEA, 4.0F, 100.0F);
    land.pull({1.6F, -8}, 3.0F, -100.0F);
    live(0.1F);
    EXPECT_FLOAT_EQ(land.field().height(SEA), Land::TOP);
    EXPECT_FLOAT_EQ(land.field().height({1.5F, -8}), Land::BOTTOM);
    land.pull({0, 31.9F}, 4.0F, 5.0F);
    live(0.1F);
    EXPECT_FLOAT_EQ(land.field().height({0, 32}), Land::BOTTOM) << "The sea outside has a flat ground.";

    lua("G.act('restore')");
    live(0.3F);
    land.pull({-14, -15}, 4.0F, 2.0F);
    live(4.0F);
    EXPECT_TRUE(std::ranges::equal(land.field().heights(), old)) << "Also when somebody works on it meanwhile";
}

TEST_F(ShowcaseTest, FlatteningBeginsWithTheHeightThatIsThere) {
    play(SceneId::ISLAND);
    Land& land = island().land_;
    const auto flatten = [&](std::optional<vec2f> place, bool works) {
        const auto ray = place.transform([](vec2f at) { return Ray3f{vec3f{at, 30.0F}, vec3f{0, 0, -1}}; });
        island().brush_.touch({.ray = ray, .pulls = works, .flattens = works});
        island().brush_.step(0.1F, land, params().land);
        live(0.02F);
    };
    constexpr vec2f HIGH{-11.4F, 7.2F};
    constexpr vec2f LOW{1.6F, -8};
    flatten(HIGH, true);
    flatten(std::nullopt, false);  // He lets go where there is no land.
    const f32 before = land.field().height(LOW);
    flatten(LOW, true);
    EXPECT_NEAR(land.field().height(LOW), before, 0.05F);
}

TEST_F(ShowcaseTest, HousesStayDryAndOnFlatGround) {
    play(SceneId::ISLAND);
    Land& land = island().land_;
    const auto& home = island().houses_.all_.front();
    const vec2f place{home.base.position};
    const f32 before = home.lift.now;
    const auto is_flat = [&] {
        for (const vec2f to : {vec2f{1.5F, 0}, vec2f{-1.5F, 0}, vec2f{0, 1.5F}, vec2f{0, -1.5F}}) {
            if (std::abs(land.field().height(place + to) - land.field().height(place)) > 1e-3F) {
                return false;
            }
        }
        return true;
    };
    EXPECT_TRUE(is_flat());
    land.pull(place + vec2f{2, 0}, 7.0F, 3.0F);
    live(0.1F);
    EXPECT_GT(home.lift.now, before + 1.0F);
    EXPECT_EQ(home.lift.now, land.field().height(place));
    EXPECT_TRUE(is_flat()) << "Also when the land around it is not";
    land.pull(place, 7.0F, -20.0F);
    live(0.1F);
    EXPECT_FLOAT_EQ(home.lift.now, Land::DRY);
    EXPECT_TRUE(is_flat());
}

TEST_F(ShowcaseTest, TheMouseShapesTheLand) {
    resize(SMALL);
    play(SceneId::ISLAND);
    at(12.0F);
    input(input::EventType::PRESS, "s");  // Away from the houses
    frames(20);
    input(input::EventType::RELEASE, "s");
    frames(90);
    const auto point = [](vec2f place) {
        Input::i().push({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = place, .value = {1, 0}});
    };
    point(vec2f{SMALL} * vec2f{0.55F, 0.55F});
    frames(2);
    ASSERT_TRUE(island().brush_.at_);
    const vec2f place = *island().brush_.at_;
    const auto height = [&] { return island().land_.field().height(place); };
    const f32 before = height();
    input(input::EventType::PRESS, "mouse_left");
    frames(20);
    input(input::EventType::RELEASE, "mouse_left");
    frames(2);
    const f32 up = height();
    EXPECT_GT(up, before + 0.3F);
    frames(20);
    EXPECT_EQ(height(), up) << "Only while it is pressed";
    input(input::EventType::PRESS, "mouse_right");
    frames(30);
    input(input::EventType::RELEASE, "mouse_right");
    frames(2);
    EXPECT_LT(height(), up - 0.5F);

    lua("G.begin('photo')");
    input(input::EventType::PRESS, "mouse_left");
    frames(10);
    EXPECT_FALSE(island().brush_.at_) << "In photo mode the mouse turns the camera.";
    input(input::EventType::RELEASE, "mouse_left");
}

TEST_F(ShowcaseTest, ThePlayerStandsOnTheLandAndDoesNotDrown) {
    play(SceneId::ISLAND);
    const Heightfield& field = island().land_.field();
    show_->player_.put({-11.4F, 7.2F}, 0.0F, 0.0F);
    frames(2);
    EXPECT_GT(show_->player_.height(), 2.0F);
    EXPECT_FLOAT_EQ(show_->player_.height(), field.height(pos()));

    show_->player_.put({-2, -15}, 0.0F, 0.0F);
    input(input::EventType::PRESS, "s");
    frames(400);
    input(input::EventType::RELEASE, "s");
    EXPECT_LT(field.height(pos()), 0.0F) << "The sea is there to walk into it,";
    EXPECT_GT(field.height(pos()), -0.75F) << "but not to walk on its ground.";
}

TEST_F(ShowcaseTest, TreesGrowOnNewLandAndGoWithIt) {
    play(SceneId::ISLAND);
    Land& land = island().land_;
    constexpr vec2f PLACE{-4, -25};
    const auto trees = [&] {
        return std::ranges::count_if(island().woods_.sites_, [&](const auto& site) {
            return site.kind == Woods::Kind::TREE && site.part > 0.9F && glm::distance(site.pos, PLACE) < 5.0F;
        });
    };
    const usize all = island().woods_.trees();
    EXPECT_GT(all, 30U);
    EXPECT_EQ(trees(), 0);
    for (int i = 0; i < 4; ++i) {
        land.pull(PLACE, 9.0F, 1.0F);
        live(0.1F);
    }
    EXPECT_EQ(trees(), 0) << "Not at once";
    live(8.0F);
    const auto grown = trees();
    EXPECT_GT(grown, 2);
    EXPECT_GT(island().woods_.trees(), all);
    std::vector<CircleBody> trunks;
    show_->stage_->addObstacles(trunks);
    EXPECT_EQ(trunks.size(), island().woods_.trees()) << "Nobody walks through them.";

    land.pull(PLACE, 12.0F, -10.0F);
    live(2.0F);
    EXPECT_EQ(trees(), 0);
    std::ignore = params().land.trees.set(10);
    live(2.0F);
    EXPECT_EQ(island().woods_.trees(), 10U);
}

TEST_F(ShowcaseTest, WindowsHaveLightWhenSomebodyIsAtHome) {
    play(SceneId::ISLAND);
    at(12.0F);
    live(30.0F);
    const Villagers& people = island().villagers_;
    EXPECT_EQ(people.inside(), 0U);
    EXPECT_EQ(island().houses_.litWindows(), 0U);
    at(19.4F);
    usize most = 0;
    for (int i = 0; i < 80 && people.outside() > 0; ++i) {
        live(1.0F);
        for (const auto& house : island().houses_.all_) {
            const bool is_dark = house.role == Place::Role::HOME && house.people == 0;
            EXPECT_TRUE(!is_dark || house.windows[0].light.now <= 0.0F);
        }
        const usize lit = island().houses_.litWindows();
        EXPECT_GE(lit, most) << "One after another";
        most = std::max(most, lit);
    }
    EXPECT_EQ(people.outside(), 0U) << "All of them have found their way home.";
    live(4.0F);
    EXPECT_EQ(island().houses_.litWindows(), 4 * island().houses_.all_.size());
    at(3.0F);
    live(2.0F);
    EXPECT_EQ(island().houses_.litWindows(), 0U);
    at(8.0F);
    live(3.0F);
    EXPECT_EQ(people.inside(), 0U);
}

TEST_F(ShowcaseTest, PeopleGoUpTheStairsOfTheirHomes) {
    play(SceneId::ISLAND);
    at(20.0F);
    const Heightfield& field = island().land_.field();
    f32 highest = 0.0F;
    for (i32 i = 0; i < 90 * 60; ++i) {
        live(1.0F / 60.0F);
        for (const auto& one : island().villagers_.all_) {
            if (one.does == Villagers::Does::ENTERS) {
                highest = std::max(highest, one.place.now.position.z - field.height(one.pos));
            }
        }
    }
    EXPECT_NEAR(highest, 1.13F, 0.05F);
}

TEST_F(ShowcaseTest, WhoIsAtHomeStaysThereWhenTheLandChanges) {
    play(SceneId::ISLAND);
    at(20.0F);
    live(0.1F);
    auto& one = island().villagers_.all_.front();
    const vec2f door = island().houses_.door(one.home);
    for (auto& other : island().villagers_.all_) {
        other.looks = false;
    }
    one.does = Villagers::Does::WALKS;
    one.goes_home = true;
    one.pos = one.goal = door;
    one.way = {door};
    one.corner = 0;
    one.looks = true;  // The land has just changed, and he has arrived before it was his turn.
    for (i32 i = 0; i < 200; ++i) {
        live(1.0F / 60.0F);
        ASSERT_TRUE(one.does == Villagers::Does::ENTERS || one.does == Villagers::Does::INSIDE) << i;
    }
    EXPECT_EQ(one.does, Villagers::Does::INSIDE);
}

TEST_F(ShowcaseTest, TheShadowOfALanternDoesNotGoToSomebodyElse) {
    play(SceneId::ISLAND);
    at(12.0F);
    live(30.0F);
    at(18.2F);  // They have lanterns, and nobody goes home yet.
    live(1.5F);
    const auto with_shadow = [&] {
        std::vector<vec3f> ret;
        const SceneView now = view();
        for (const auto& held : now.held_lamps) {
            const auto& model = now.models[held.held_by];
            if (held.lamp.shadow && model.place.now.position.z > -0.8F) {
                ret.push_back(model.place.now.position);
            }
        }
        return ret;
    };
    const auto before = with_shadow();
    ASSERT_GE(before.size(), 4U);
    for (auto& one : island().villagers_.all_) {
        if (one.place.now.position == before.front()) {
            one.does = Villagers::Does::INSIDE;
        }
    }
    for (const vec3f& pos : with_shadow()) {
        EXPECT_NE(std::ranges::find(before, pos), before.end()) << "It would jump from one lantern to another.";
    }
}

TEST_F(ShowcaseTest, NobodyWalksThroughWhatStandsBesideAHouse) {
    play(SceneId::ISLAND);
    const auto& things = show_->place_.things;
    const auto tavern = std::ranges::find_if(things, [](const Place::Thing& one) { return one.model.text.contains("tavern"); });
    ASSERT_NE(tavern, things.end());
    const vec2f table{tavern->place().matrix() * vec4f{1.6F, -2.9F, 0.0F, 1.0F}};
    EXPECT_GT(glm::distance(table, tavern->pos()), tavern->radius);
    show_->player_.put(table, 0.0F, 0.0F);
    frames(30);
    EXPECT_GT(glm::distance(pos(), table), 0.9F);
}

TEST_F(ShowcaseTest, PeopleWaitUntilThereIsAWayHome) {
    play(SceneId::ISLAND);
    at(12.0F);
    live(1.0F);
    Land& land = island().land_;
    auto& people = island().villagers_.all_;
    // All of them are on a new island in the sea.
    constexpr vec2f PLACE{-6, -25};
    land.pull(PLACE, 6.0F, 3.6F);
    live(0.1F);
    for (auto& one : people) {
        one.pos = PLACE;
    }
    at(20.0F);
    live(30.0F);
    EXPECT_EQ(island().villagers_.inside(), 0U);
    for (const auto& one : people) {
        EXPECT_EQ(one.does, Villagers::Does::WAITS);
        EXPECT_GT(land.field().height(one.pos), 0.0F) << "Nobody swims.";
    }

    // Somebody makes a bridge.
    for (i32 i = 0; i < 9; ++i) {
        land.pull({PLACE.x, -22.5F + as<f32>(i)}, 3.0F, 1.05F);
    }
    live(60.0F);
    for (const auto& one : people) {
        EXPECT_EQ(one.does, Villagers::Does::INSIDE) << one.pos.x << " " << one.pos.y << ", " << land.field().height(one.pos) << " m high, home " << one.home;
    }
}

TEST_F(ShowcaseTest, ABoatInAPondSailsToo) {
    play(SceneId::ISLAND);
    Land& land = island().land_;
    constexpr vec2f POND{-18, -19};
    for (i32 i = 0; i < 24; ++i) {  // All around it, so there is no way out to the sea.
        const f32 angle = as<f32>(i) * std::numbers::pi_v<f32> / 12.0F;
        land.pull(POND + (10.0F * vec2f{std::cos(angle), std::sin(angle)}), 3.0F, 4.0F);
    }
    live(0.1F);
    auto& boat = island().boats_.all_.front();
    boat.pos = POND;
    boat.way.clear();
    boat.corner = 0;
    f32 farthest = 0.0F;
    for (i32 i = 0; i < 40; ++i) {
        live(1.0F);
        farthest = std::max(farthest, glm::distance(boat.pos, POND));
    }
    EXPECT_GT(farthest, 1.5F);
    EXPECT_LT(farthest, 10.0F);
}

TEST_F(ShowcaseTest, BoatsStayWhereTheSeaIsDeep) {
    play(SceneId::ISLAND);
    std::ignore = params().village.boats.set(12);
    Land& land = island().land_;
    const auto& boats = island().boats_.all_;
    live(0.1F);
    ASSERT_EQ(boats.size(), 12U);
    std::vector<vec2f> begin;
    std::ranges::transform(boats, std::back_inserter(begin), [](const auto& one) { return one.pos; });
    f32 farthest = 0.0F;
    for (int i = 0; i < 90; ++i) {
        live(1.0F);
        for (usize k = 0; k < boats.size(); ++k) {
            EXPECT_TRUE(Boats::isDeep(boats[k].pos, land.field())) << boats[k].pos.x << " " << boats[k].pos.y;
            farthest = std::max(farthest, glm::distance(boats[k].pos, begin[k]));
        }
    }
    EXPECT_GT(farthest, 15.0F);

    // Somebody pulls up the ground below one of them.
    island().boats_.all_[0].pos = {0, -26};
    land.pull({0, -26}, 5.0F, 5.0F);
    live(0.1F);
    EXPECT_FALSE(Boats::isDeep(boats[0].pos, land.field()));
    EXPECT_GT(boats[0].place.now.position.z, 1.0F) << "It is on the hill,";
    live(12.0F);
    EXPECT_TRUE(Boats::isDeep(boats[0].pos, land.field())) << "and slides back into the sea.";
}

TEST_F(ShowcaseTest, LampsOfTheIslandBurnInTheEvening) {
    play(SceneId::ISLAND);
    const auto fires = [&] {
        return std::ranges::count_if(show_->props_.things_, [](const auto& thing) { return thing.at.fire > 0.0F && thing.fire.strength.now > 0.0F; });
    };
    const auto brightest = [&] {
        f32 ret = 0.0F;
        for (const auto& held : view().held_lamps) {
            ret = std::max(ret, held.lamp.power);
        }
        return ret;
    };
    EXPECT_EQ(fires(), 0) << "It begins by day.";
    EXPECT_EQ(brightest(), 0.0F);
    lua("G.act('dusk')");
    EXPECT_NEAR(params().sun.hour.get(), 17.6F, 0.1F);
    at(20.0F);
    frames(200);
    EXPECT_GT(fires(), 4);
    EXPECT_FLOAT_EQ(brightest(), params().village.beam.get());
    const f32 turn = island().lighthouse_.turn_.now;
    live(1.0F);
    EXPECT_NEAR(island().lighthouse_.turn_.now - turn, glm::radians(params().village.beam_speed.get()), 0.02F);
    live(8.0F);
    EXPECT_TRUE(std::ranges::all_of(island().gulls_.all_, [](const auto& gull) { return gull.sits >= 1.0F; }));
    lua("G.act('dawn')");
    at(9.0F);
    frames(200);
    EXPECT_EQ(fires(), 0);
    EXPECT_EQ(brightest(), 0.0F);
}

TEST_F(ShowcaseTest, TheTourOfTheIslandMakesNewLand) {
    show(SceneId::ISLAND, Mode::TOUR);
    const Heightfield& field = island().land_.field();
    const auto highest = [&] {
        f32 ret = Land::BOTTOM;
        for (i32 x = -4; x <= 12; ++x) {
            ret = std::max(ret, field.height({x, -25}));
        }
        return ret;
    };
    EXPECT_LT(highest(), -1.0F);
    live(7.0F);
    EXPECT_GT(highest(), 0.8F);
    live(25.0F);
    EXPECT_LT(highest(), -1.0F) << "For the next one who comes";
}

TEST_F(ShowcaseTest, TheCaveHasNoLamp) {
    play(SceneId::CAVE);
    frames(2);
    const auto seen = view();
    EXPECT_TRUE(seen.lamps.empty());
    EXPECT_EQ(params().sun.lamps.get(), 0U);
    EXPECT_TRUE(std::ranges::all_of(show_->place_.things, [](const auto& thing) { return thing.fire == 0.0F; }));
    EXPECT_EQ(params().sun.power.get(), 0.0F);
    EXPECT_EQ(params().sun.sky.get(), 0.0F);
    EXPECT_EQ(params().sun.moon.get(), 0.0F);
    EXPECT_GT(seen.glows.size(), 40U);
    ASSERT_TRUE(seen.mirror);
    EXPECT_EQ(seen.mirror->place.min().z, 0.0F);
    std::ignore = params().cave.mirror.set(0.0F);
    EXPECT_FALSE(view().mirror);
}

TEST_F(ShowcaseTest, TheMouseGrowsAndBreaksCrystals) {
    play(SceneId::CAVE);
    Crystals& crystals = cave().crystals_;
    const usize first = crystals.count();
    const auto click = [&](vec2f at, bool grows) {
        const Ray3f ray{vec3f{at, 12.0F}, vec3f{0.0F, 0.0F, -1.0F}};
        cave().touch({.ray = ray, .pulls = grows, .digs = !grows});
        live(0.1F);
        cave().touch({.ray = ray});
        live(1.0F);
    };
    const vec2f place = pos() + vec2f{-1.8F, 0.6F};
    click(place, true);
    ASSERT_EQ(crystals.count(), first + 1U) << "One for each click, no matter how long it is";
    EXPECT_LT(glm::distance(vec2f{crystals.all_.back().pos}, place), 0.01F);
    EXPECT_NEAR(crystals.all_.back().grows.now, 1.0F, 0.02F);
    EXPECT_EQ(crystals.grown(), 1U);
    click(place + vec2f{0.05F, 0.0F}, true);
    EXPECT_EQ(crystals.grown(), 1U) << "Not inside of another one";
    click(pos(), true);
    EXPECT_GT(glm::distance(vec2f{crystals.all_.back().pos}, pos()), 0.9F) << "Not through somebody's feet";
    click({0.0F, 17.0F}, true);
    EXPECT_EQ(crystals.grown(), 2U) << "Not on a wall";

    click(place, false);
    EXPECT_EQ(crystals.grown(), 1U);
    EXPECT_FALSE(crystals.shards_.empty());
    live(2.0F);
    EXPECT_TRUE(crystals.shards_.empty());
    click(cave().heart_.pos(), false);
    EXPECT_EQ(std::ranges::count(crystals.all_, true, &Crystals::One::is_heart), 1) << "The heart does not break.";
}

TEST_F(ShowcaseTest, OnlySoManyCrystalsGrow) {
    play(SceneId::CAVE);
    Crystals& crystals = cave().crystals_;
    const usize first = crystals.count();
    std::vector<vec2f> places;
    for (i32 i = 0; i < 17 * 12 && places.size() < Crystals::MOST + 5U; ++i) {
        const vec2f at = vec2f{-8.0F, -8.0F} + vec2f{vec2i{i % 17, i / 17}};
        if (crystals.grow(at, cave().cavern_.field(), {0.0F, 100.0F})) {
            places.push_back(at);
        }
    }
    ASSERT_EQ(places.size(), Crystals::MOST + 5U);
    EXPECT_EQ(crystals.grown(), Crystals::MOST);
    EXPECT_EQ(crystals.count(), first + Crystals::MOST);
    EXPECT_LT(glm::distance(vec2f{crystals.all_[first].pos}, places[5]), 0.01F) << "The oldest ones break.";
}

// Somebody stands close to the wall and clicks between the two. The crystal does not grow at their feet, and also not in the rock behind.
TEST_F(ShowcaseTest, CrystalsOnlyGrowOnTheFloor) {
    play(SceneId::CAVE);
    Crystals& crystals = cave().crystals_;
    const auto& ground = cave().cavern_.field();
    const auto is_floor = [&](vec2f pos) { return ground.height(pos) < 0.9F && ground.normal(pos).z > 0.8F; };
    for (i32 i = 0; i < 32; ++i) {
        const f32 angle = as<f32>(i) / 32.0F * 2.0F * std::numbers::pi_v<f32>;
        const vec2f way{std::cos(angle), std::sin(angle)};
        i32 steps = 60;
        while (is_floor(way * (0.1F * as<f32>(steps)))) {
            ++steps;
        }
        const vec2f at = way * (0.1F * as<f32>(steps - 1));
        crystals.grow(at, ground, at - (way * 0.3F));
    }
    for (const auto& one : crystals.all_) {
        EXPECT_TRUE(!one.is_grown || is_floor(vec2f{one.pos})) << one.pos.x << ", " << one.pos.y;
    }
}

TEST_F(ShowcaseTest, CrystalsAnswerEachOther) {
    play(SceneId::CAVE);
    Crystals& crystals = cave().crystals_;
    live(1.0F);
    crystals.all_.erase(crystals.all_.begin() + 1, crystals.all_.end());
    crystals.all_[0].is_heart = false;
    crystals.all_[0].kind = 0;
    crystals.all_[0].size = 1.0F;
    for (const f32 x : {2.0F, 6.0F, 11.0F}) {
        crystals.all_.push_back(crystals.all_[0]);
        crystals.all_.back().pos = {x, -6.0F, 0.0F};
    }
    crystals.all_[0].pos = {0.0F, -6.0F, 0.0F};
    std::vector<f32> since(4, -1.0F);
    std::vector<f32> most(4, 0.0F);
    show_->player_.put({0.0F, -6.7F}, 0.0F);
    for (i32 i = 0; i < 90; ++i) {
        live(1.0F / 60.0F);
        for (usize k = 0; k < 4; ++k) {
            const f32 more = crystals.all_[k].more;
            most[k] = std::max(most[k], more);
            since[k] = since[k] < 0.0F && more > 0.01F ? as<f32>(i) / 60.0F : since[k];
        }
    }
    EXPECT_NEAR(since[0], 0.0F, 0.05F);
    EXPECT_NEAR(since[1], 2.0F / 9.0F, 0.05F) << "The sound needs its time.";
    EXPECT_NEAR(since[2], 6.0F / 9.0F, 0.05F);
    EXPECT_GT(most[0], most[1]);
    EXPECT_GT(most[1], most[2]);
    EXPECT_EQ(most[3], 0.0F) << "It is too far away to hear anything.";
}

TEST_F(ShowcaseTest, CrystalsAnswerTheNearestOne) {
    play(SceneId::CAVE);
    Crystals& crystals = cave().crystals_;
    crystals.all_.erase(crystals.all_.begin() + 3, crystals.all_.end());
    for (usize i = 0; i < 3; ++i) {
        crystals.all_[i].until_ring.reset();
        crystals.all_[i].pos = {std::array{0.0F, 6.0F, 5.0F}.at(i), -6.0F, 0.0F};
    }
    crystals.ring(0, 0.85F);
    ASSERT_TRUE(crystals.all_[2].until_ring);
    const f32 far = *crystals.all_[2].until_ring;
    const f32 quiet = crystals.all_[2].rings_with;
    crystals.ring(1, 0.85F);
    EXPECT_LT(*crystals.all_[2].until_ring, 0.5F * far);
    EXPECT_GT(crystals.all_[2].rings_with, quiet);
    crystals.ring(0, 0.85F);
    EXPECT_LT(*crystals.all_[2].until_ring, 0.5F * far) << "One that is further away does not hold it up.";
}

TEST_F(ShowcaseTest, WaterGlowsWhereSomebodyHasWaded) {
    play(SceneId::CAVE);
    Lake& lake = cave().lake_;
    lake.until_drop_ = 1000.0F;
    live(12.0F);
    const vec2f from{-5.0F, 0.0F};
    const vec2f to{-5.0F, 3.0F};
    ASSERT_TRUE(lake.isWet(from) && lake.isWet(to));
    ASSERT_FALSE(lake.isWet({0.0F, -7.0F}));
    EXPECT_LT(lake.glowAt(glm::mix(from, to, 0.5F)), 0.02F);
    for (i32 i = 0; i <= 60; ++i) {
        show_->player_.put(glm::mix(from, to, as<f32>(i) / 60.0F), 0.0F);
        live(1.0F / 60.0F);
    }
    const f32 trail = lake.glowAt(glm::mix(from, to, 0.5F));
    EXPECT_GT(trail, 0.2F);
    EXPECT_LT(lake.glowAt({5.0F, 2.0F}), 0.1F * trail);
    show_->player_.put({0.0F, -7.0F}, 0.0F);
    live(20.0F);
    EXPECT_LT(lake.glowAt(glm::mix(from, to, 0.5F)), 0.1F * trail);
    for (i32 i = 0; i <= 15; ++i) {
        show_->player_.put(glm::mix(from, to, as<f32>(i) / 15.0F), 0.0F);
        live(1.0F / 60.0F);
    }
    EXPECT_GT(lake.glowAt(glm::mix(from, to, 0.5F)), 0.1F) << "A dash stirs the water too.";
}

TEST_F(ShowcaseTest, SmallLightsAreShy) {
    play(SceneId::CAVE);
    for (const auto& one : cave().glimmer_.mushrooms_) {
        EXPECT_GT(glm::distance(vec2f{one.place.position}, pos()), 1.5F) << "None is under the feet of somebody who comes in.";
    }
    const auto& mushroom = cave().glimmer_.mushrooms_.front();
    live(3.0F);
    EXPECT_NEAR(mushroom.light.now.now, 1.0F, 0.05F);
    show_->player_.put(vec2f{mushroom.place.position}, 0.0F);
    live(1.0F);
    EXPECT_LT(mushroom.light.now.now, 0.02F);
    show_->player_.put(vec2f{mushroom.place.position} + vec2f{0.0F, 6.0F}, 0.0F);
    live(1.2F);
    EXPECT_GT(mushroom.light.now.now, 1.05F) << "For a moment it has more light than before.";
    live(8.0F);
    EXPECT_NEAR(mushroom.light.now.now, 1.0F, 0.02F);
}

TEST_F(ShowcaseTest, TheHeartTakesAllLightAndGivesItBack) {
    play(SceneId::CAVE);
    cave().lake_.until_drop_ = 1000.0F;
    const vec2f heart = cave().heart_.pos();
    // The light within so many meters around the heart, and that of the rest
    const auto light = [&](f32 from, f32 to) {
        f32 ret = 0.0F;
        for (const auto& glow : view().glows) {
            const f32 distance = glm::distance(vec2f{glow.now.center}, heart);
            ret += distance >= from && distance < to ? glow.now.intensity.x + glow.now.intensity.y + glow.now.intensity.z : 0.0F;
        }
        return ret;
    };
    live(12.0F);
    const f32 near = light(0.0F, 3.0F);
    const f32 far = light(7.0F, 30.0F);
    ASSERT_GT(near, 1.0F);
    ASSERT_GT(far, 1.0F);
    // From the shore, with the key that is shown there
    show_->player_.put(heart + vec2f{0.0F, -2.4F}, 0.0F);
    frames(2);
    press("e");
    live(2.3F);
    EXPECT_LT(light(0.0F, 30.0F), 0.03F * (near + far));
    live(1.0F);
    EXPECT_GT(light(0.0F, 3.0F), 0.9F * near) << "It comes back in the middle first.";
    EXPECT_LT(light(7.0F, 30.0F), 0.1F * far);
    cave().act(Act::HEART, params());
    live(3.0F);
    EXPECT_GT(light(7.0F, 30.0F), 0.8F * far) << "Nobody can touch it again before everything is bright.";
    live(20.0F);
    EXPECT_NEAR(light(0.0F, 3.0F) / near, 1.0F, 0.15F);
    EXPECT_NEAR(light(7.0F, 30.0F) / far, 1.0F, 0.15F);
    cave().act(Act::HEART, params());
    EXPECT_FALSE(cave().heart_.rests());
}

TEST_F(ShowcaseTest, TheWeaponsOfTheSwarmFireOnTheirOwn) {
    play(SceneId::SWARM);
    frames(1);
    auto& fight = swarm().fight_;
    auto& all = fight.registry();
    EXPECT_EQ(fight.run().level, 1U) << "a run of the player begins at the beginning";
    ASSERT_EQ(params().swarm.safe.set(true), Result::OK);
    usize shots = 0;
    for (i32 i = 0; i < 40; ++i) {
        live(1.0F);
        shots = std::max(shots, all.view<Shot>().size());
        for (auto [entity, body, foe] : all.view<Body, Foe>().each()) {
            ASSERT_LT(std::abs(body.pos.now.x), 22.5F);
            ASSERT_LT(std::abs(body.pos.now.y), 16.5F);
        }
    }
    EXPECT_GT(shots, 0U);
    EXPECT_GT(fight.run().kills, 30U);
    EXPECT_GT(fight.run().level, 1U);
    EXPECT_EQ(all.view<Orb>().size(), fight.weapons().orbs);
    EXPECT_EQ(fight.health(), 1.0F);
}

TEST_F(ShowcaseTest, WhatGlowsInTheSwarmIsALamp) {
    play(SceneId::SWARM);
    live(20.0F);
    const auto& all = swarm().fight_.registry();
    const SceneView seen = view();
    const auto glows = all.storage<Glow>()->size();
    EXPECT_GT(glows, 5U);
    EXPECT_EQ(seen.held_lamps.size(), glows + 1) << "and the lantern of the player";
    for (const auto& lamp : seen.held_lamps) {
        EXPECT_LT(lamp.held_by, seen.models.size());
    }
    EXPECT_EQ(std::ranges::count_if(seen.held_lamps, [](const auto& one) { return one.lamp.shadow; }), std::ssize(*all.storage<Orb>()) + 1);
    ASSERT_EQ(params().swarm.light.set(0.0F), Result::OK);
    EXPECT_EQ(view().held_lamps.size(), 1U);
}

TEST_F(ShowcaseTest, ADefeatBeginsANewRun) {
    play(SceneId::SWARM);
    frames(1);
    auto& fight = swarm().fight_;
    auto& all = fight.registry();
    live(15.0F);
    fight.run_.kills = 123;
    fight.health_ = 0.001F;
    EXPECT_FALSE(fight.last().has_value());
    for (i32 i = 0; i < 60 && !fight.last(); ++i) {
        fight.health_ = std::min(fight.health_, 0.001F);
        live(1.0F);
    }
    ASSERT_TRUE(fight.last().has_value());
    EXPECT_GE(fight.last()->kills, 123U);
    EXPECT_EQ(fight.run().level, 1U);
    EXPECT_LT(fight.run().kills, 20U);
    EXPECT_GT(fight.health(), 0.9F);
    // The fallen ones go, and take everything with them that the picture has added.
    ASSERT_EQ(params().swarm.foes.set(0), Result::OK);
    live(5.0F);
    EXPECT_EQ(all.view<Foe>().size(), 0U);
    usize left = 0;
    for (const auto entity : all.view<entt::entity>()) {
        EXPECT_TRUE((all.any_of<Orb, Gem>(entity))) << "nothing else stays when there is nobody to fight";
        ++left;
    }
    EXPECT_EQ(left, all.view<Orb>().size() + all.view<Gem>().size());
}

TEST_F(ShowcaseTest, NobodyIsHurtBehindTheMenu) {
    show(SceneId::SWARM, Mode::MENU);
    frames(1);
    const auto& fight = swarm().fight_;
    const auto level = fight.run().level;
    EXPECT_GT(level, 5U) << "there is something to look at";
    live(30.0F);
    EXPECT_GT(fight.run().kills, 20U);
    EXPECT_EQ(fight.health(), 1.0F);
    EXPECT_EQ(fight.run().level, level);
    lua("G.act('again')");
    EXPECT_EQ(fight.run().level, 1U);
}

TEST_F(ShowcaseTest, ThereIsAlwaysSomeLight) {
    ASSERT_EQ(params().sun.hour.set(12.0F), Result::OK);
    EXPECT_NEAR(Mood::of(params()).day.sun_power, params().sun.power.get(), 0.01F);
    ASSERT_EQ(params().sun.hour.set(0.0F), Result::OK);
    EXPECT_NEAR(Mood::of(params()).day.sun_power, params().sun.moon.get(), 0.01F);
    // Sun and moon change their places while nobody sees it.
    ASSERT_EQ(params().sun.hour.set(18.0F), Result::OK);
    EXPECT_NEAR(Mood::of(params()).day.sun_power, 0.0F, 0.01F);
}

TEST_F(ShowcaseTest, ARideGoesThroughItsPlacesWithoutJumps) {
    for (const bool loops : {false, true}) {
        const Ride ride{.seconds = 4.0F,
                        .loops = loops,
                        .keys = {{.from = {0, 0, 5}, .to = {0, 5, 0}}, {.from = {6, 0, 5}, .to = {6, 5, 0}}, {.from = {6, 9, 5}, .to = {0, 9, 0}}}};
        vec3f last = ride.at(0.0F).pos;
        EXPECT_LT(glm::distance(last, ride.keys[0].from), 0.001F);
        for (i32 i = 1; i <= 240; ++i) {
            const vec3f next = ride.at(as<f32>(i) / 60.0F).pos;
            EXPECT_LT(glm::distance(next, last), 0.25F) << i;
            last = next;
        }
        EXPECT_LT(glm::distance(last, loops ? ride.keys[0].from : ride.keys[2].from), 0.001F);
    }
}

TEST_F(ShowcaseTest, TheClockGoesOnAndBeginsAgain) {
    play(SceneId::SWARM);
    ASSERT_EQ(params().sun.hour.set(23.9F), Result::OK);
    ASSERT_EQ(params().sun.speed.set(4.0F), Result::OK);
    frames(30);
    EXPECT_NEAR(params().sun.hour.get(), 1.9F, 0.2F);
}

TEST_F(ShowcaseTest, ThePageOfTheUI) {
    play(SceneId::SWARM);
    lua("G.panel(true) G.topic('ui')");
    frames(2);
    click("tabs/drag");
    EXPECT_NE(TestUI::find("place 1/thing"), ui::NONE);
    drag("place 1/thing", "place 5");
    EXPECT_EQ(TestUI::find("place 1/thing"), ui::NONE);
    EXPECT_NE(TestUI::find("place 5/thing"), ui::NONE);
    drag("place 5/thing", "place 8");  // The red one takes nothing.
    EXPECT_NE(TestUI::find("place 5/thing"), ui::NONE);

    click("tabs/text");
    click("play/field");
    TestUI::settle();
    Input::i().push({.type = input::EventType::TEXT, .text = "!"});
    TestUI::settle();
    EXPECT_EQ(journey_->player_name, "!");

    click("tabs/moves");
    click("remove");
    EXPECT_EQ(TestUI::find("list/row 1"), ui::NONE);
    click("add");
    EXPECT_NE(TestUI::find("list/row 5"), ui::NONE);
}

TEST_F(ShowcaseTest, SettingsOfTheMenu) {
    show(SceneId::THRONE, Mode::MENU);
    // They come with a window, and here is none.
    const CVar<WindowMode> mode{"window.mode", WindowMode::WINDOWED, ""};
    const CVar<std::string> size{"window.size", "1280 x 720", "", {.choices = {"1280 x 720", "1920 x 1080"}}};
    click("program/settings");
    for (const auto* page : {"audio", "controls", "video"}) {
        click(page);
        EXPECT_EQ(misfits(), std::vector<std::string>{}) << page;
    }
    lua("G.begin('play')");
    frames(2);
    EXPECT_EQ(show_->mode_, Mode::PLAY);
}

TEST_F(ShowcaseTest, TheKeysOfThePanelAndTheTimes) {
    play(SceneId::THRONE);
    press("h");
    press("f3");
    frames(2);
    EXPECT_NE(TestUI::find("panel"), ui::NONE);
    EXPECT_TRUE(journey_->has_performance);
    EXPECT_EQ(misfits(), std::vector<std::string>{});
    press("h");
    press("f3");
    EXPECT_EQ(TestUI::find("panel"), ui::NONE);
    EXPECT_FALSE(journey_->has_performance);
}

TEST_F(ShowcaseTest, TheToolsAreThereOnceInEachScene) {
    for (const SceneId id : SCENES) {
        play(id);
        frames(20);
        EXPECT_NE(TestUI::find("keys"), ui::NONE) << enumName(id);
        EXPECT_EQ(TestUI::find("keys/input.showcase.panel"), ui::NONE) << "the key of the panel is in the corner with the tools";
        click("tools/open panel");
        frames(20);
        EXPECT_NE(TestUI::find("panel/topics"), ui::NONE);
        click("tools/open panel");
        frames(20);
        EXPECT_EQ(TestUI::find("panel/topics"), ui::NONE);
        click("tools/open photo");
        frames(20);
        EXPECT_EQ(show_->mode_, Mode::PHOTO);
        EXPECT_EQ(TestUI::find("tools"), ui::NONE);
    }
}

TEST_F(ShowcaseTest, ThePanelDoesNotCoverThePlayer) {
    play(SceneId::SWARM);
    resize({320, 180});
    lua("G.panel(true)");
    frames(40);
    EXPECT_NEAR(show_->camera_.camera().now.pos.x - pos().x, 5.7F, 0.3F);
    press("h");
    frames(40);
    EXPECT_NEAR(show_->camera_.camera().now.pos.x, pos().x, 0.05F);
}

TEST_F(ShowcaseTest, TheCameraDoesWhatItsPanelSays) {
    play(SceneId::SWARM);
    lua("G.topic('camera')");
    ASSERT_EQ(params().camera.distance.set(30.0F), Result::OK);
    ASSERT_EQ(params().camera.pitch.set(80.0F), Result::OK);
    frames(3);
    EXPECT_NEAR(show_->camera_.camera().now.pos.z, 30.0F * std::sin(glm::radians(80.0F)), 0.2F);
    const vec3f still = show_->camera_.camera().now.pos;
    lua("G.act('shake')");
    frames(3);
    EXPECT_GT(glm::distance(show_->camera_.camera().now.pos, still), 0.001F);
}

TEST_F(ShowcaseTest, LinesAndBlurAreInThePicture) {
    ASSERT_EQ(params().swarm.foes.set(0), Result::OK);  // Their fires would have the same color as the lines.
    play(SceneId::SWARM);
    resize({320, 180});
    show_->player_.put({14.0F, -1.0F}, 0.0F);  // Next to crystals
    lua("G.topic('picture') cvars['show.picture.outline_color'] = 'amber300'");
    ASSERT_EQ(params().picture.outline.set(0.0F), Result::OK);
    frames(50);
    // The color of the lines is amber: much more red than blue.
    const auto amber = [] {
        const Picture seen = picture();
        u32 count = 0;
        for (usize i = 0; i < seen.pixels.size(); i += 4) {
            count += seen.pixels[i] > 200 && seen.pixels[i + 1] > 150 && seen.pixels[i + 2] < 120 ? 1U : 0U;
        }
        return count;
    };
    const u32 without = amber();
    ASSERT_EQ(params().picture.outline.set(6.0F), Result::OK);
    frames(2);
    EXPECT_GT(amber(), without + 200);
    ASSERT_EQ(params().picture.blur.set(60.0F), Result::OK);
    frames(50);
    EXPECT_LT(amber(), without + 50);
}

TEST_F(ShowcaseTest, OtherFilesMakeThePlaceAnew) {
    play(SceneId::SWARM);
    const auto things = show_->props_.things_.size();
    show_->props_.things_.clear();
    show_->reload({"ui/panel.lua"});
    EXPECT_TRUE(show_->props_.things_.empty());
    show_->reload({"scenes/swarm.lua"});
    EXPECT_EQ(show_->props_.things_.size(), things);
    frames(3);
}

TEST_F(ShowcaseTest, EscapeLeavesAnImageThatCoversThePanel) {
    play(SceneId::SWARM);
    lua("cvars['graph.show'] = 'Albedo'");
    input(input::EventType::PRESS, "escape");
    frames(2);
    EXPECT_EQ(show_->mode_, Mode::PLAY);
    lua("assert(cvars['graph.show'] == 'off')");
}

}  // namespace showcase

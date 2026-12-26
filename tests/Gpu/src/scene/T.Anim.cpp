#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "../assets/AssetsTest.h"
#include "mle/scene/Anim.h"
#include "mle/utils/RNG.h"

namespace {
class AnimTest : public AssetsTest {
  public:
    AnimTest() {
        Sources sources{.files = {{"robot.glb", robot(R"("name":"Metal")").bytes()}}};
        sources.write("robot.glb.lua", R"(return { clips = {
            Right = { events = { { 0, "begin" }, { 0.25, "quarter" }, { 1, "end" } } },
            Up = { loop = false, events = { { 0, "begin" }, { 0.5, "half" }, { 1, "end" } } },
        } })");
        write("robot.glb", sources);
        tell();
        robot_ = Assets::i().model("robot.glb");
        right_ = Assets::i().clip("robot.glb#Right");
        up_ = Assets::i().clip("robot.glb#Up");
        turn_ = Assets::i().clip("robot.glb#Turn");
    }

  protected:
    /// Where the arm is, in the axes of the file: y is up.
    [[nodiscard]] cook::Transform arm(const AnimPlayer& anim, f32 alpha = 1.0F) const {
        std::vector<cook::Transform> pose(robot_->skeleton()->joints.size());
        anim.sample(alpha, *robot_->skeleton(), pose);
        return pose.back();
    }
    /// The events of a step
    static std::string step(AnimPlayer& anim, f32 seconds) {
        std::string ret;
        anim.advance(seconds, [&](const cook::ClipInfo::Event& event) { ret += event.name + " "; });
        return ret;
    }

    ModelHnd robot_;
    ClipHnd right_;
    ClipHnd up_;
    ClipHnd turn_;
};
constexpr f32 NEAR = 0.002F;
}  // namespace

// The rules of a game do not wait for files: everything here happens before a clip has loaded.
TEST_F(AnimTest, KnowsWhatHappensWhen) {
    const NoWorkers nobody;
    AnimPlayer anim;
    EXPECT_EQ(step(anim, 1.0F), "");
    EXPECT_FALSE(anim.done());
    anim.play(right_);
    EXPECT_TRUE(anim.playing(right_));
    EXPECT_FALSE(anim.playing(up_));
    EXPECT_EQ(step(anim, 0.25F), "begin ");
    EXPECT_EQ(step(anim, 0.25F), "quarter ");
    EXPECT_EQ(anim.time(), 0.5F);
    EXPECT_EQ(step(anim, 0.0F), "");
    EXPECT_EQ(step(anim, 1.0F), "end begin quarter ") << "It starts again.";
    EXPECT_EQ(step(anim, 2.0F), "end begin quarter end begin quarter ");
    EXPECT_EQ(step(anim, 0.5F), "end ");
    EXPECT_EQ(anim.time(), 0.0F);
    EXPECT_FALSE(anim.done());

    anim.play(up_, {.speed = 2.0F});
    EXPECT_EQ(step(anim, 0.125F), "begin ") << "Only what it does now";
    EXPECT_EQ(anim.time(), 0.25F);
    anim.play(up_, {.speed = 1.0F});  // Games say it again in each step.
    EXPECT_EQ(step(anim, 0.25F), "");
    EXPECT_EQ(step(anim, 9.0F), "half end ");
    EXPECT_TRUE(anim.done());
    EXPECT_EQ(anim.time(), 1.0F) << "Who is dead stays on the ground.";
    EXPECT_EQ(step(anim, 1.0F), "");
    anim.play(up_, {.restart = true});
    EXPECT_FALSE(anim.done());
    EXPECT_EQ(step(anim, 0.125F), "begin ");
}

// Against one that goes on in tiny steps. All numbers are exact in binary.
TEST_F(AnimTest, EveryEventHappensOnce) {
    RNG rng{8};
    for (int round = 0; round < 300; ++round) {
        AnimPlayer fast;
        AnimPlayer slow;
        for (int i = 0; i < 12; ++i) {
            if (i == 0 || rng.rngf() < 0.2F) {
                const auto& clip = rng.rngf() < 0.5F ? right_ : up_;
                const AnimPlay how{.speed = std::exp2(std::floor(rng.rngf(-1.0F, 2.0F))), .restart = rng.rngf() < 0.5F};
                fast.play(clip, how);
                slow.play(clip, how);
            }
            const auto ticks = as<int>(rng.rngf(0.0F, 150.0F));
            std::string expected;
            for (int k = 0; k < ticks; ++k) {
                expected += step(slow, 1.0F / 64.0F);
            }
            ASSERT_EQ(step(fast, as<f32>(ticks) / 64.0F), expected) << "round " << round << ", step " << i;
            ASSERT_EQ(fast.time(), slow.time());
        }
    }
}

TEST_F(AnimTest, AnEventCanStartSomethingElse) {
    AnimPlayer anim;
    anim.play(right_);
    std::string heard;
    anim.advance(3.0F, [&](const cook::ClipInfo::Event& event) {
        heard += event.name + " ";
        if (event.name == "quarter") {
            anim.play(up_);
        }
    });
    EXPECT_EQ(heard, "begin quarter ");
    EXPECT_TRUE(anim.playing(up_));
    EXPECT_EQ(anim.time(), 0.0F);
}

TEST_F(AnimTest, FadesFromOneClipToTheNext) {
    settle();
    AnimPlayer anim;
    EXPECT_LT(glm::length(arm(anim).position), NEAR) << "The pose of rest";
    anim.play(right_);
    step(anim, 0.5F);
    EXPECT_LT(glm::distance(arm(anim).position, {2, 0, 0}), NEAR) << "The first one is there at once.";
    anim.play(up_, {.fade = 0.25F});
    EXPECT_LT(glm::distance(arm(anim).position, {2, 0, 0}), NEAR);
    step(anim, 0.125F);
    EXPECT_LT(glm::distance(arm(anim).position, {1.25F, 0.25F, 0}), NEAR) << "Half of each";
    step(anim, 0.125F);
    EXPECT_LT(glm::distance(arm(anim).position, {0, 1, 0}), NEAR);
    anim.play(right_, {.fade = 0.0F});
    step(anim, 0.25F);
    EXPECT_LT(glm::distance(arm(anim).position, {1, 0, 0}), NEAR);

    // A fade to itself
    anim.play(right_, {.fade = 0.5F, .restart = true});
    step(anim, 0.25F);
    EXPECT_LT(glm::distance(arm(anim).position, {1.5F, 0, 0}), NEAR);
}

// The picture is between two steps.
TEST_F(AnimTest, ShowsTheTimeBetweenTwoSteps) {
    settle();
    AnimPlayer anim;
    anim.play(right_);
    step(anim, 0.875F);
    step(anim, 0.25F);
    EXPECT_LT(glm::distance(arm(anim, 0.0F).position, {3.5F, 0, 0}), NEAR);
    EXPECT_LT(glm::distance(arm(anim, 0.25F).position, {3.75F, 0, 0}), NEAR);
    EXPECT_LT(glm::distance(arm(anim, 0.75F).position, {0.25F, 0, 0}), NEAR) << "It has started again.";
    EXPECT_LT(glm::distance(arm(anim, 1.0F).position, {0.5F, 0, 0}), NEAR);
    anim.play(up_, {.fade = 0.5F});
    step(anim, 0.25F);
    EXPECT_LT(glm::distance(arm(anim, 0.0F).position, {0.5F, 0, 0}), NEAR);
    EXPECT_LT(glm::distance(arm(anim, 0.5F).position, {0.75F, 0.125F, 0}), NEAR) << "A quarter of it";
}

// Whoever changes their mind all the time never jumps.
TEST_F(AnimTest, FadesThatInterruptEachOther) {
    settle();
    RNG rng{5};
    AnimPlayer anim;
    anim.play(up_);
    constexpr f32 STEP = 1.0F / 60.0F;
    constexpr f32 FADE = 0.2F;
    vec3f last = arm(anim).position;
    f32 most = 0.0F;
    for (int i = 0; i < 3000; ++i) {
        if (rng.rngf() < 0.15F) {  // Not always
            anim.play(rng.rngf() < 0.5F ? up_ : turn_, {.fade = FADE, .restart = true});
        }
        step(anim, STEP);
        const vec3f now = arm(anim).position;
        most = std::max(most, glm::distance(last, now));
        last = now;
    }
    // 4 in a second, and from one end to the other in the time of a fade
    EXPECT_LT(most, (4.0F * STEP) + (4.0F * STEP / FADE) + NEAR);
    EXPECT_GT(most, 0.05F);
}

// A file that nobody has cooked yet: its joints are not known, and that is no mistake of anybody.
TEST_F(AnimTest, AClipThatLoadsIsNoMistake) {
    writeRaw("new.glb", robot(R"("name":"Metal")").bytes());
    tell();
    AnimPlayer anim;
    {
        const NoWorkers nobody;
        anim.play(Assets::i().clip("new.glb#Right"));
        step(anim, 0.25F);
        const Log log;
        EXPECT_EQ(arm(anim).position, vec3f{0.0F});
        EXPECT_EQ(log.text(), "");
    }
    settle();
    EXPECT_LT(glm::distance(arm(anim).position, {1, 0, 0}), NEAR);
}

// The one before stays until there is something to see. But the rules of the game go on.
TEST_F(AnimTest, AClipThatLoadsDoesNotBeginItsFade) {
    settle();
    const auto glb = robot(R"("name":"Metal")");
    int files = 0;
    for (const bool is_cooked : {true, false}) {
        for (const f32 fade : {0.25F, 0.0F}) {
            const auto name = fmt::format("robot{}.glb", files++);
            if (is_cooked) {
                writeModel(name, glb);
            } else {
                writeRaw(name, glb.bytes());
            }
            tell();
            AnimPlayer anim;
            anim.play(right_);
            step(anim, 0.25F);
            {
                const NoWorkers nobody;
                const auto next = Assets::i().clip(name + "#Up");
                anim.play(next, {.fade = fade});
                step(anim, 0.125F);
                EXPECT_LT(glm::distance(arm(anim).position, {1.5F, 0, 0}), NEAR) << name;
                for (int i = 0; i < 6; ++i) {
                    anim.play(Assets::i().clip(name + "#Turn"));
                    anim.play(next, {.fade = fade});
                }
                step(anim, 0.125F);
                EXPECT_LT(glm::distance(arm(anim).position, {2, 0, 0}), NEAR) << name << ": many that load at once";
                EXPECT_EQ(anim.time(), 0.125F);
            }
            settle();
            step(anim, 0.125F);
            const vec3f up{0, 4.0F * anim.time(), 0};
            EXPECT_LT(glm::distance(arm(anim).position, fade > 0.0F ? glm::mix(vec3f{2.5F, 0, 0}, up, 0.5F) : up), NEAR) << name;
        }
    }
}

TEST_F(AnimTest, FadesToThePoseOfRest) {
    writeModel("orc.glb", orc());
    tell();
    const auto bow = Assets::i().clip("orc.glb#Bow");
    settle();
    for (const auto& other : {ClipHnd{}, bow}) {
        AnimPlayer anim;
        anim.play(right_);
        step(anim, 0.5F);
        anim.play(other, {.fade = 0.25F});
        step(anim, 0.125F);
        EXPECT_LT(glm::distance(arm(anim).position, {1.25F, 0, 0}), NEAR) << "Half of it: " << other.name();
        step(anim, 0.125F);
        EXPECT_LT(glm::length(arm(anim).position), NEAR) << other.name();
    }
}

// A clip can be one pose, and it can get shorter while somebody works on it.
TEST_F(AnimTest, TheEndIsReportedOnce) {
    const auto save = [&](f32 seconds, bool loop) {
        Glb glb = robot(R"("name":"Metal")");
        const auto keys = seconds > 0.0F ? std::vector<f32>{0.0F, seconds} : std::vector<f32>{0.0F};
        glb.add("animations", fmt::format(R"("name":"Pose","channels":[{{"sampler":0,"target":{{"node":2,"path":"translation"}}}}],)"
                                          R"("samplers":[{{"input":{},"output":{}}}])",
                                          glb.addValues(keys), glb.addValues(std::vector<vec3f>(keys.size(), {1, 0, 0}))));
        Sources sources{.files = {{"pose.glb", glb.bytes()}}};
        sources.write("pose.glb.lua", fmt::format(R"(return {{ clips = {{ Pose = {{ loop = {}, events = {{ {{ {}, "end" }} }} }} }} }})", loop, seconds));
        write("pose.glb", sources);
        tell();
        const auto ret = Assets::i().clip("pose.glb#Pose");
        settle();
        return ret;
    };
    for (const bool loop : {false, true}) {
        const auto pose = save(0.0F, loop);
        ASSERT_EQ(pose->duration(), 0.0F);
        AnimPlayer anim;
        anim.play(pose);
        EXPECT_EQ(step(anim, 0.25F), "end ");
        EXPECT_EQ(step(anim, 0.25F), "");
        anim.play(pose, {.restart = true});
        EXPECT_EQ(step(anim, 0.25F), "end ");
    }
    const auto clip = save(1.0F, false);
    ASSERT_EQ(clip->duration(), 1.0F);
    AnimPlayer anim;
    anim.play(clip);
    EXPECT_EQ(step(anim, 0.75F), "");
    std::ignore = save(0.5F, false);
    ASSERT_EQ(clip->duration(), 0.5F);
    EXPECT_EQ(step(anim, 0.125F), "end ");
    EXPECT_EQ(step(anim, 0.125F), "");
    EXPECT_TRUE(anim.done());
}

TEST_F(AnimTest, AClipForOtherJointsChangesNothing) {
    writeModel("orc.glb", orc());
    tell();
    const auto bow = Assets::i().clip("orc.glb#Bow");
    settle();
    AnimPlayer anim;
    anim.play(bow);
    step(anim, 0.25F);
    EXPECT_EQ(arm(anim).position, vec3f{0.0F});
    EXPECT_EQ(arm(anim).rotation, glm::identity<quat>());
    anim.play({});
    step(anim, 0.25F);
    EXPECT_EQ(arm(anim).position, vec3f{0.0F}) << "An empty handle";
}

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

/// Hips with a spine and a thigh, which comes after everything on the spine, and an arm on the spine. "Run", "Cast" and "Wave" turn all of them, each in
/// another way. In a second they go from one pose to another one.
Glb walker(bool in_order = true) {
    Glb glb = cube(R"("name":"Metal")");
    const auto joints = glb.addValues(std::vector<vec4<u16>>(24, {0, 1, 2, 3}));
    const auto weights = glb.addValues(std::vector<vec4f>(24, vec4f{0.25F}));
    auto& mesh = glb.lists["meshes"].at(0);
    mesh.insert(mesh.find(R"("POSITION")"), fmt::format(R"("JOINTS_0":{},"WEIGHTS_0":{},)", joints, weights));
    glb.lists["nodes"].clear();
    glb.addNode(R"("name":"Walker","mesh":0,"skin":0)");
    glb.addNode(R"("name":"hips","translation":[0,1,0],"children":[2,4])");
    glb.addNode(R"("name":"spine","translation":[0,0.5,0],"children":[3])");
    glb.addNode(R"("name":"arm","translation":[0.5,0.5,0])");
    glb.addNode(R"("name":"thigh","translation":[0,-0.5,0])");
    glb.add("skins", fmt::format(R"("name":"Walker","joints":[{}],"inverseBindMatrices":{})", in_order ? "1,2,3,4" : "1,4,2,3",
                                 glb.addValues(std::vector<mat4f>(4, mat4f{1.0F}))));
    const int times = glb.addValues(std::vector<f32>{0.0F, 1.0F});
    RNG rng{3};
    for (const std::string_view name : {"Run", "Cast", "Wave"}) {
        std::vector<std::string> channels;
        std::vector<std::string> samplers;
        for (int node = 1; node <= 4; ++node) {
            std::vector<vec4f> turns;
            for (int i = 0; i < 2; ++i) {
                const quat q = glm::angleAxis(rng.rngf(-0.8F, 0.8F), glm::normalize(vec3f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), rng.rngf(0.1F, 1.0F)}));
                turns.emplace_back(q.x, q.y, q.z, q.w);
            }
            channels.push_back(fmt::format(R"({{"sampler":{},"target":{{"node":{},"path":"rotation"}}}})", node - 1, node));
            samplers.push_back(fmt::format(R"({{"input":{},"output":{}}})", times, glb.addValues(turns)));
        }
        glb.add("animations", fmt::format(R"("name":"{}","channels":[{}],"samplers":[{}])", name, fmt::join(channels, ","), fmt::join(samplers, ",")));
    }
    return glb;
}

class AnimOverTest : public AnimTest {
  public:
    AnimOverTest() {
        writeModel("walker.glb", walker());
        writeModel("orc.glb", orc());
        tell();
        walker_ = Assets::i().model("walker.glb");
        run_ = Assets::i().clip("walker.glb#Run");
        cast_ = Assets::i().clip("walker.glb#Cast");
        wave_ = Assets::i().clip("walker.glb#Wave");
        settle();
    }

  protected:
    using Pose = std::vector<cook::Transform>;
    [[nodiscard]] Pose poseOf(const AnimPlayer& anim) const {
        Pose ret(walker_->skeleton()->joints.size());
        anim.sample(1.0F, *walker_->skeleton(), ret);
        return ret;
    }
    [[nodiscard]] Pose poseOf(const AnimPlayer& anim, const AnimPlayer& over, u32 from, f32 alpha = 1.0F) const {
        Pose ret(walker_->skeleton()->joints.size());
        anim.sample(alpha, *walker_->skeleton(), ret);
        over.sampleOver(alpha, *walker_->skeleton(), from, ret);
        return ret;
    }
    /// In the space of the model
    [[nodiscard]] quat turnOf(const Pose& pose, u32 joint) const {
        quat ret = glm::identity<quat>();
        for (u32 i = joint; i != cook::NONE; i = walker_->skeleton()->joints[i].parent) {
            ret = pose[i].rotation * ret;
        }
        return ret;
    }
    static f32 angle(const quat& a, const quat& b) { return 2.0F * std::acos(std::min(1.0F, std::abs(glm::dot(a, b)))); }
    static f32 off(const Pose& a, const Pose& b) {
        f32 ret = 0.0F;
        for (usize i = 0; i < a.size(); ++i) {
            ret = std::max({ret, angle(a[i].rotation, b[i].rotation), glm::distance(a[i].position, b[i].position)});
        }
        return ret;
    }

    ModelHnd walker_;
    ClipHnd run_;
    ClipHnd cast_;
    ClipHnd wave_;
};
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

// The last picture can have been before the last two steps.
TEST_F(AnimTest, KnowsHowItWasEarlier) {
    settle();
    AnimPlayer once;
    once.play(up_);
    step(once, 0.25F);
    EXPECT_LT(glm::length(arm(once, -1.0F).position), NEAR) << "Before its beginning it stands still.";
    AnimPlayer anim;
    anim.play(right_);
    step(anim, 0.25F);
    EXPECT_LT(glm::distance(arm(anim, -1.0F).position, {3, 0, 0}), NEAR) << "This one goes around.";
    anim.play(up_, {.fade = 0.5F});
    step(anim, 0.25F);
    EXPECT_LT(glm::length(arm(anim, -1.0F).position), NEAR) << "Nothing of the new one was there yet.";
    EXPECT_LT(glm::distance(arm(anim, 0.0F).position, {1, 0, 0}), NEAR);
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

TEST_F(AnimOverTest, TheUpperHalfDoesSomethingElse) {
    const u32 hips = walker_->joint("hips");
    const u32 spine = walker_->joint("spine");
    const u32 arm = walker_->joint("arm");
    const u32 thigh = walker_->joint("thigh");
    ASSERT_GT(thigh, arm);
    AnimPlayer legs;
    legs.play(run_);
    step(legs, 0.3F);
    AnimPlayer cast;
    cast.play(cast_);
    step(cast, 0.6F);
    const auto run = poseOf(legs);
    const auto alone = poseOf(cast);
    const auto both = poseOf(legs, cast, spine);
    EXPECT_LT(angle(both[hips].rotation, run[hips].rotation), NEAR);
    EXPECT_LT(angle(both[thigh].rotation, run[thigh].rotation), NEAR);
    EXPECT_LT(angle(both[arm].rotation, alone[arm].rotation), NEAR);
    EXPECT_GT(angle(both[arm].rotation, run[arm].rotation), 0.03F);
    EXPECT_LT(angle(turnOf(both, spine), turnOf(alone, spine)), NEAR) << "It does not sway with the hips.";
    EXPECT_GT(angle(both[spine].rotation, alone[spine].rotation), 0.1F);

    EXPECT_LT(off(poseOf(legs, cast, 0), alone), NEAR) << "Over everything";
    EXPECT_LT(off(poseOf(legs, cast, cook::NONE), run), NEAR);
    EXPECT_LT(off(poseOf(legs, AnimPlayer{}, spine), run), NEAR);
    EXPECT_LT(off(poseOf(legs, AnimPlayer::over(), spine), run), NEAR);
}

TEST_F(AnimOverTest, ItComesAndGoesWithAFade) {
    const u32 spine = walker_->joint("spine");
    const u32 arm = walker_->joint("arm");
    AnimPlayer legs;
    legs.play(run_, {.speed = 0.0F});
    step(legs, 0.0F);
    const auto run = poseOf(legs);
    AnimPlayer over = AnimPlayer::over();
    over.play(cast_, {.fade = 0.2F, .speed = 0.0F});
    EXPECT_LT(off(poseOf(legs, over, spine), run), NEAR);
    step(over, 0.1F);
    AnimPlayer whole;
    whole.play(cast_);
    const auto cast = poseOf(legs, whole, spine);
    const auto half = [&](u32 joint) { return glm::slerp(run[joint].rotation, cast[joint].rotation, 0.5F); };
    EXPECT_LT(angle(poseOf(legs, over, spine)[arm].rotation, half(arm)), NEAR);
    EXPECT_LT(angle(poseOf(legs, over, spine)[spine].rotation, half(spine)), NEAR);
    step(over, 0.1F);
    EXPECT_LT(off(poseOf(legs, over, spine), cast), NEAR);
    over.play({}, {.fade = 0.2F});
    step(over, 0.1F);
    EXPECT_LT(angle(poseOf(legs, over, spine)[arm].rotation, half(arm)), NEAR);
    step(over, 0.1F);
    EXPECT_LT(off(poseOf(legs, over, spine), run), NEAR);
    EXPECT_TRUE(over.playing({}));

    // Whoever changes their mind all the time never jumps.
    RNG rng{9};
    constexpr f32 STEP = 1.0F / 60.0F;
    auto last = poseOf(legs, over, spine);
    f32 most = 0.0F;
    for (int i = 0; i < 1000; ++i) {
        if (rng.rngf() < 0.15F) {
            const f32 what = rng.rngf();
            over.play(what < 0.3F ? ClipHnd{} : what < 0.6F ? cast_ : wave_, {.fade = 0.2F, .speed = 0.5F});
        }
        step(over, STEP);
        const auto now = poseOf(legs, over, spine);
        most = std::max(most, off(last, now));
        last = now;
    }
    EXPECT_LT(most, 0.4F);
    EXPECT_GT(most, 0.02F);
}

TEST_F(AnimOverTest, EachHasItsOwnEvents) {
    AnimPlayer legs;
    AnimPlayer over = AnimPlayer::over();
    legs.play(right_);
    over.play(up_, {.speed = 2.0F});
    EXPECT_EQ(step(legs, 0.3F), "begin quarter ");
    EXPECT_EQ(step(over, 0.3F), "begin half ");
    EXPECT_EQ(step(over, 0.3F), "end ");
    EXPECT_TRUE(over.done());
    EXPECT_FALSE(legs.done());
    EXPECT_EQ(legs.time(), 0.3F);
}

TEST_F(AnimOverTest, WhatDoesNotFitChangesNothing) {
    const u32 spine = walker_->joint("spine");
    AnimPlayer legs;
    legs.play(run_);
    step(legs, 0.3F);
    AnimPlayer over = AnimPlayer::over();
    const auto bow = Assets::i().clip("orc.glb#Bow");
    over.play(bow, {.fade = 0.0F});
    settle();
    ASSERT_TRUE(bow.ready());
    step(over, 0.1F);
    EXPECT_LT(off(poseOf(legs, over, spine), poseOf(legs)), NEAR);
    EXPECT_EQ(walker_->joint("tail"), cook::NONE);
}

// The order in the file does not matter: below a joint is what hangs on it.
TEST_F(AnimOverTest, JointsInAnotherOrder) {
    writeModel("other.glb", walker(false));
    tell();
    const auto other = Assets::i().model("other.glb");
    settle();
    ASSERT_EQ(other->skeleton()->joints.size(), walker_->skeleton()->joints.size());
    for (usize i = 0; i < other->skeleton()->joints.size(); ++i) {
        EXPECT_EQ(other->skeleton()->joints[i].name, walker_->skeleton()->joints[i].name);
        EXPECT_EQ(other->skeleton()->joints[i].parent, walker_->skeleton()->joints[i].parent);
    }
    const auto pose = [](const ModelHnd& model, const char* file) {
        AnimPlayer legs;
        legs.play(Assets::i().clip(fmt::format("{}#Run", file)));
        AnimPlayer cast;
        cast.play(Assets::i().clip(fmt::format("{}#Cast", file)));
        settle();
        step(legs, 0.3F);
        step(cast, 0.6F);
        Pose ret(model->skeleton()->joints.size());
        legs.sample(1.0F, *model->skeleton(), ret);
        cast.sampleOver(1.0F, *model->skeleton(), model->joint("spine"), ret);
        return ret;
    };
    EXPECT_LT(off(pose(other, "other.glb"), pose(walker_, "walker.glb")), NEAR);
}

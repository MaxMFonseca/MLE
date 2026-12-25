#include <array>
#include <string>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/gpu/PictureFlow.h"

namespace {
enum class Answer : u8 { OK, SUBOPTIMAL, OUT_OF_DATE, ZERO_SIZE, TIMEOUT };
using enum Answer;

/// Gives the answers of a script, one after the other, and then only OK. Writes down what it was asked for, and complains about everything that
/// a real driver forbids.
class Driver final {
  public:
    explicit Driver(std::vector<Answer> script) :
        script_(std::move(script)) {}

    /// A whole frame, like Swapchain does it
    void frame(PictureFlow& flow) {
        calls_ = 0;
        const bool has = flow.begin([this] { return build(); }, [this] { return acquire(); });
        rule(has == holds_, "the frame does not know whether it has a picture");
        if (has) {
            log += "draw ";
            flow.end([this] { return present(); });
        }
        rule(!holds_, "a picture was taken and never shown");
        rule(calls_ <= 7, "one frame asks forever");
        log += "| ";
    }
    /// The next answers, when all others are given
    void say(std::vector<Answer> script) {
        script_ = std::move(script);
        next_ = 0;
    }
    [[nodiscard]] bool hasMore() const { return next_ < script_.size(); }

    std::string log;
    std::string broken_rules;
    u32 builds = 0;
    u32 shown = 0;

  private:
    Answer next(const char* what) {
        log += what;
        ++calls_;
        return hasMore() ? script_[next_++] : OK;
    }
    void rule(bool ok, const char* text) { broken_rules += ok ? "" : fmt::format("{}: {}\n", log, text); }

    PictureAnswer build() {
        rule(!holds_, "new pictures while a frame draws into an old one");
        ++builds;
        works_ = next("new ") <= SUBOPTIMAL;  // The old ones are gone in any case.
        return works_ ? PictureAnswer::OK : PictureAnswer::NOT_NOW;
    }
    PictureAnswer acquire() {
        rule(works_, "takes one of the pictures that do not work any more");
        rule(!holds_, "takes a second picture");
        const auto answer = next("take ");
        holds_ = answer <= SUBOPTIMAL;
        works_ = answer != OUT_OF_DATE && answer != ZERO_SIZE;
        return holds_ ? as<PictureAnswer>(answer) : (works_ ? PictureAnswer::NOT_NOW : PictureAnswer::OUT_OF_DATE);
    }
    PictureAnswer present() {
        rule(holds_, "shows a picture that it does not have");
        const auto answer = next("show ");
        holds_ = false;
        works_ = answer != OUT_OF_DATE && answer != ZERO_SIZE;
        shown += works_ ? 1 : 0;
        return !works_ ? PictureAnswer::OUT_OF_DATE : (answer == SUBOPTIMAL ? PictureAnswer::SUBOPTIMAL : PictureAnswer::OK);
    }

    std::vector<Answer> script_;
    usize next_ = 0;
    bool works_ = false;
    bool holds_ = false;
    u32 calls_ = 0;
};

/// What the driver was asked for in so many frames
std::string play(const std::vector<Answer>& script, u32 frames) {
    Driver driver{script};
    PictureFlow flow;
    for (u32 i = 0; i < frames; ++i) {
        driver.frame(flow);
    }
    EXPECT_EQ(driver.broken_rules, "");
    return driver.log;
}
}  // namespace

TEST(PictureFlow, OutOfDateCostsNoFrame) {
    EXPECT_EQ(play({OK, OUT_OF_DATE}, 2), "new take new take draw show | take draw show | ");
    EXPECT_EQ(play({OK, OK, OUT_OF_DATE}, 2), "new take draw show | new take draw show | ");
}

TEST(PictureFlow, SuboptimalIsShownBeforeThereAreNewPictures) {
    EXPECT_EQ(play({OK, SUBOPTIMAL}, 2), "new take draw show | new take draw show | ");
    EXPECT_EQ(play({OK, OK, SUBOPTIMAL}, 2), "new take draw show | new take draw show | ");
}

TEST(PictureFlow, WithoutASizeItAsksAgainInEveryFrame) {
    EXPECT_EQ(play({OK, OUT_OF_DATE, ZERO_SIZE, ZERO_SIZE}, 4), "new take new | new | new take draw show | take draw show | ");
}

TEST(PictureFlow, ALatePictureChangesNothing) {
    EXPECT_EQ(play({OK, TIMEOUT, TIMEOUT}, 3), "new take | take | take draw show | ");
}

TEST(PictureFlow, NoFrameTriesForever) {
    EXPECT_EQ(play({OK, OUT_OF_DATE, OK, OUT_OF_DATE, OK, OUT_OF_DATE}, 2), "new take new take new take | new take draw show | ");
}

TEST(PictureFlow, ADriverThatIsNeverContentDoesNotGetNewPicturesInEveryFrame) {
    Driver driver{std::vector(100, SUBOPTIMAL)};
    PictureFlow flow;
    while (driver.hasMore()) {
        driver.frame(flow);
    }
    EXPECT_EQ(driver.builds, 2U);

    // It says so only every few frames.
    std::vector<Answer> sometimes;
    for (u32 i = 0; i < 50; ++i) {
        sometimes.insert(sometimes.end(), {OK, OK, OK, OK, OK, SUBOPTIMAL});
    }
    driver.say(sometimes);
    while (driver.hasMore()) {
        driver.frame(flow);
    }
    EXPECT_EQ(driver.builds, 2U);

    for (u32 i = 0; i < 100; ++i) {
        driver.frame(flow);  // It is content now.
    }
    driver.log.clear();
    driver.say({SUBOPTIMAL});  // Something has changed, so new pictures can help again.
    driver.frame(flow);
    driver.frame(flow);
    EXPECT_EQ(driver.log, "take draw show | new take draw show | ");
    EXPECT_EQ(driver.broken_rules, "");
}

TEST(PictureFlow, AChangedSettingNeedsNewPictures) {
    Driver driver{{}};
    PictureFlow flow;
    driver.frame(flow);
    flow.renew();
    driver.frame(flow);
    EXPECT_EQ(driver.log, "new take draw show | new take draw show | ");
}

// Whatever a driver says, all rules are kept, and as soon as it is content again there is a picture.
TEST(PictureFlow, EverySequenceOfAnswersEndsWell) {
    constexpr std::array ANSWERS{OK, SUBOPTIMAL, OUT_OF_DATE, ZERO_SIZE, TIMEOUT};
    std::vector<std::vector<Answer>> scripts{{}};
    for (usize i = 0; scripts[i].size() < 6; ++i) {
        for (const auto answer : ANSWERS) {
            scripts.push_back(scripts[i]);
            scripts.back().push_back(answer);
        }
    }
    EXPECT_EQ(scripts.size(), 19'531U);  // 1 + 5 + 25 + ... + 15,625
    for (const auto& script : scripts) {
        Driver driver{script};
        PictureFlow flow;
        while (driver.hasMore()) {
            driver.frame(flow);
        }
        const u32 before = driver.shown;
        driver.frame(flow);
        EXPECT_EQ(driver.shown, before + 1) << driver.log;
        driver.frame(flow);
        driver.log.clear();
        driver.frame(flow);
        EXPECT_EQ(driver.log, "take draw show | ") << "It does not calm down.";
        ASSERT_EQ(driver.broken_rules, "");
    }
}

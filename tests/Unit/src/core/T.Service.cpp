#include <vector>

#include "TestUtils.h"
#include "mle/core/Service.h"

namespace {
std::vector<std::string> events_;

class Lower final {
    MLE_SERVICE(Lower)
  public:
    void init(int value) {
        value_ = value;
        events_.emplace_back("lower starts");
    }
    void shutdown() {
        EXPECT_TRUE(running()) << "what still runs may use it until the end";
        events_.emplace_back("lower stops");
    }

    int value_ = 0;
    int counter_ = 0;
};

class Upper final {
    MLE_SERVICE(Upper)
  public:
    void init() { events_.push_back(fmt::format("upper starts with {}", Lower::i().value_)); }
    void shutdown() { events_.push_back(fmt::format("upper stops with {}", Lower::i().value_)); }
};

class Broken final {
    MLE_SERVICE(Broken)
  public:
    Result init(Result r) { return r; }
    void shutdown() { events_.emplace_back("broken stops"); }
};

class ServiceTest : public ::testing::Test {
  protected:
    void SetUp() override { events_.clear(); }
};
}  // namespace

TEST_F(ServiceTest, StopInTheReverseOrder) {
    {
        const ServiceScope<Lower> lower{7};
        const ServiceScope<Upper> upper;
        EXPECT_TRUE(Lower::running());
        EXPECT_TRUE(Upper::running());
    }
    EXPECT_EQ(events_, (std::vector<std::string>{"lower starts", "upper starts with 7", "upper stops with 7", "lower stops"}));
    EXPECT_FALSE(Lower::running());
}

TEST_F(ServiceTest, StartFreshTheSecondTime) {
    {
        const ServiceScope<Lower> lower{1};
        Lower::i().counter_ = 5;
    }
    const ServiceScope<Lower> lower{2};
    EXPECT_EQ(Lower::i().value_, 2);
    EXPECT_EQ(Lower::i().counter_, 0);
}

TEST_F(ServiceTest, AreGoneAfterAFailedStart) {
    {
        const ServiceScope<Broken> broken{Result::NOT_FOUND};
        EXPECT_EQ(broken.result(), Result::NOT_FOUND);
        EXPECT_FALSE(Broken::running());
    }
    EXPECT_TRUE(events_.empty());  // Nothing to stop

    const ServiceScope<Broken> works{Result::OK};
    EXPECT_EQ(works.result(), Result::OK);
    EXPECT_TRUE(Broken::running());
}

using ServiceDeathTest = ServiceTest;

TEST_F(ServiceDeathTest, EndTheProgramWhenUsedWhileNotRunning) {
    EXPECT_DEATH((void)Lower::i(), "Lower is used while it is not running");
}

TEST_F(ServiceDeathTest, EndTheProgramWhenStartedTwice) {
    const ServiceScope<Lower> lower{1};
    EXPECT_DEATH(ServiceScope<Lower>{2}, "started twice");
}

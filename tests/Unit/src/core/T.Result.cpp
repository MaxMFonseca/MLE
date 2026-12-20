#include "TestUtils.h"
#include "mle/core/Assert.h"

TEST(Result, IsAnErrorFromNokOn) {
    EXPECT_FALSE(isError(Result::OK));
    EXPECT_FALSE(isError(Result::CANCELLED));
    EXPECT_TRUE(isError(Result::NOK));
    EXPECT_TRUE(isError(Result::TIMEOUT));
    EXPECT_TRUE(isError(Result::DEVICE_LOST));
}

TEST(Result, TryReturnsErrorsOnly) {
    int passed = 0;
    const auto f = [&](Result r) {
        MLE_TRY(r);
        ++passed;
        return Result::OK;
    };
    EXPECT_EQ(f(Result::NOT_READY), Result::OK);
    EXPECT_EQ(f(Result::NOT_FOUND), Result::NOT_FOUND);
    EXPECT_EQ(passed, 1);
}

TEST(ResultDeathTest, ErrorsThatCannotHappenEndTheProgram) {
    check(Result::NOT_READY);
    MLE_CHECK(Result::NOT_READY);
    EXPECT_EQ(unwrap(Expected<int>{7}), 7);

    EXPECT_DEATH(check(Result::NOT_FOUND), "Check error: NOT_FOUND");
    EXPECT_DEATH(MLE_CHECK(Result::NOT_FOUND), "Check failed: Result::NOT_FOUND");
    EXPECT_DEATH((void)unwrap(Expected<int>{std::unexpected(Result::NOT_FOUND)}), "Unwrapping an error: NOT_FOUND");
}

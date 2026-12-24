#include <chrono>
#include <thread>

#include "TestUtils.h"
#include "mle/utils/Stopwatch.h"

TEST(Stopwatch, CountsFractions) {
    Stopwatch sw;
    std::this_thread::sleep_for(std::chrono::milliseconds{5});
    EXPECT_GE(sw.elapsedMSFloat(), 5.0F);
    EXPECT_GE(sw.elapsedSec(), 0.005);
    EXPECT_EQ(sw.elapsedSecInt(), 0);
    const auto before = sw.elapsedSec();
    sw.reset();
    EXPECT_LT(sw.elapsedSec(), before);
}

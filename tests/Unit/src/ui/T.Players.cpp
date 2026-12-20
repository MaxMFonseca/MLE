#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>
#include <vector>

#include "Players.h"

// More of them play in the Stress program.
TEST_F(PlayersTest, RandomInputsIntoEveryScreen) {
    u32 seed = 0;
    for (const auto& page : PAGES) {
        ASSERT_NO_FATAL_FAILURE(play(page, ++seed, 200));
        ASSERT_FALSE(HasFailure());
    }
}

// The one with 300 nodes takes long, so it is in there too.
TEST_F(PlayersTest, NobodyGetsLost) {
    for (const auto& page : PAGES) {
        if (page.module != LARGEST) {
            ASSERT_NO_FATAL_FAILURE(reachEverything(page));
        }
    }
}

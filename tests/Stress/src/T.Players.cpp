#include <gtest/gtest.h>

#include <algorithm>

#include "Unit/src/ui/Players.h"

// The same as in the program Unit, with ten times as many inputs
TEST_F(PlayersTest, ManyRandomInputsIntoEveryScreen) {
    u32 seed = 1'000;
    for (const auto& page : PAGES) {
        ASSERT_NO_FATAL_FAILURE(play(page, ++seed, 2'000));
        ASSERT_FALSE(HasFailure());
    }
}

TEST_F(PlayersTest, NobodyGetsLostInTheLargestOne) {
    const auto* const page = std::ranges::find(PAGES, LARGEST, &Page::module);
    ASSERT_NO_FATAL_FAILURE(reachEverything(*page));
}

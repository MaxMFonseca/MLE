#include <gtest/gtest.h>

#include "Unit/src/ui/RandomTrees.h"
#include "mle/utils/Types.h"

TEST_F(RandomTrees, ManyChanges) {
    for (u32 seed = 100; seed < 104; ++seed) {
        tryChanges(seed, 5'000);
    }
}

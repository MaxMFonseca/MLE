#include <gtest/gtest.h>

#include "Unit/src/ui/RandomData.h"
#include "mle/utils/Types.h"

TEST_F(RandomData, ManyChanges) {
    for (u32 seed = 100; seed < 120; ++seed) {
        tryChanges(seed, 500);
    }
}

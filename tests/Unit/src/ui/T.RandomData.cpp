#include <gtest/gtest.h>

#include "RandomData.h"

// tests/Stress tries many more.

TEST_F(RandomData, WhatIsOnTheScreenIsWhatIsTrue) {
    tryChanges(1, 150);
}

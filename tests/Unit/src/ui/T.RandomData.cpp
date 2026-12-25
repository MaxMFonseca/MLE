#include <gtest/gtest.h>

#include "RandomData.h"

// tests/Stress tries many more.

TEST_F(RandomData, WhatIsOnTheScreenIsWhatIsTrue) {
    tryChanges(1, 150);
}

TEST_F(RandomData, TheEngineDoesNotComplainAboutItself) {
    tryChanges(2, 150);
}

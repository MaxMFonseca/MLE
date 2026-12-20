#include <gtest/gtest.h>

#include "RandomTrees.h"
#include "mle/ui/UI.h"

// tests/Stress tries many more.

TEST_F(RandomTrees, WhatChangedIsLaidOutLikeEverything) {
    tryChanges(1, 300);
}

TEST_F(RandomTrees, TheOrderOfKeysDoesNotMatter) {
    begin(7);
    const auto expected = picture();
    eval("require(\"test/random\").shuffle(true)");
    for (int i = 0; i < 100; ++i) {
        eval("live.version = live.version + 1");
        layOutAll();
        ASSERT_EQ(difference(expected, picture()), "");
    }
    EXPECT_EQ(messages(), "");
}

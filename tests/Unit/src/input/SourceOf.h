#pragma once

#include <string_view>

#include "TestUtils.h"
#include "mle/input/Source.h"

/// The key or button with this name. A name that does not exist fails the test.
inline input::Source sourceOf(std::string_view name) {
    const auto source = input::sourceFrom(name);
    EXPECT_TRUE(source.has_value()) << "There is no " << name;
    return source.value_or(input::Source::NONE);
}

#pragma once

#include <string>

#include "TestUtils.h"
#include "mle/graph/Graph.h"

// Everything here runs without a graphics card: a graph is declared and planned, but never executed.

/// An image that exists only by name
inline ImageHnd fakeImage(const std::string& name, const GraphImageCI& ci, bool filled = true) {
    ImageHnd ret{new Image(ImageCI{.name = name, .format = ci.format, .extent = ci.extent, .mips = ci.mips, .layers = ci.layers})};
    ret->filled_ = filled;
    return ret;
}
inline BufferHnd fakeBuffer(const std::string& name, bool readback = false) {
    static u8 memory = 0;
    BufferHnd ret{new Buffer(BufferCI{.name = name, .size = 256, .readback = readback})};
    ret->mapped_ = readback ? &memory : nullptr;
    return ret;
}

/// Plans the graph. The checker has to like it.
inline const GraphPlan& planOf(Graph& g) {
    auto& cache = g.cache_;
    cache.plan_.build(cache.desc_);
    EXPECT_EQ(cache.checker_.check(cache.desc_, cache.plan_), "") << cache.plan_.toText(cache.desc_);
    return cache.plan_;
}

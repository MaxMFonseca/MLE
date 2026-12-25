#pragma once

#include <utility>

#include "../GpuTest.h"
#include "mle/graph/Graph.h"

/// A whole frame with one graph. declare(g) adds the passes.
template <typename F>
GpuPoint runGraph(GraphCache& cache, F&& declare) {
    return runFrame([&](GpuFrame& frame) {
        Graph g{frame, cache};
        std::forward<F>(declare)(g);
        g.execute();
    });
}

#pragma once

#include <string>
#include <vector>

#include "TestUtils.h"
#include "mle/graph/Graph.h"
#include "mle/utils/RNG.h"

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

/// Judges a plan by looking at every pair of uses of every part on its own, back to the first one. Slow and simple, and with nothing from
/// GraphPlan or GraphChecker. Returns the first thing that goes wrong on a card, or nothing. When only one barrier has changed since the plan
/// was right, the rest needs no second look.
std::string judge(const GraphDesc& desc, const GraphPlan& plan, const GraphPlan::Barrier* changed = nullptr);

/// Declares a valid graph of random passes. The images and buffers for it must be there until it is planned.
class RandomGraph final {
  public:
    explicit RandomGraph(u64 seed);
    void declare(Graph& g);

  private:
    struct Thing {
        bool is_image = false;
        GraphImage image{};
        GraphBuffer buffer{};
        std::vector<bool> written{};  // For each part
    };
    /// What a pass does with a part of a thing
    struct Use {
        usize thing = 0;
        ImageRange range{};
        bool target = false;
        bool readable = false;  // All of it has been written.
        bool writes = false;
    };

    void makeThings(Graph& g);
    Use randomUse(PassKind kind, u32 target_mip);
    [[nodiscard]] bool isPossible(const Use& use) const;
    [[nodiscard]] bool isDepth(const Use& use) const;
    /// A pass cannot do both.
    [[nodiscard]] bool areInTheWay(const Use& a, const Use& b) const;

    void add(PassBuilder<PassKind::GRAPHICS>& pass, const Use& use);
    void add(PassBuilder<PassKind::COMPUTE>& pass, const Use& use);
    void add(PassBuilder<PassKind::COPY>& pass, const Use& use);
    template <typename Builder>
    void addReader(Builder& pass, const Use& use);
    [[nodiscard]] GraphImage partOf(const Use& use) const;
    template <PassKind KIND>
    void fill(PassBuilder<KIND> pass);

    RNG rng_;
    std::vector<ImageHnd> images_;
    std::vector<BufferHnd> buffers_;
    std::vector<Thing> things_;
};

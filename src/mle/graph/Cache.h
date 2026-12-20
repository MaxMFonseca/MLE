#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Check.h"
#include "Plan.h"
#include "Times.h"
#include "mle/gpu/Buffer.h"

namespace mle {
/// Memory that is given back all at once. After some rounds it is large enough, and asks the system for nothing any more.
class Arena final {
  public:
    MLE_NO_COPY_MOVE(Arena)

    Arena() = default;
    ~Arena() = default;

    /// Random bytes. They stay where they are until clear().
    [[nodiscard]] void* alloc(usize size, usize alignment);
    /// Whoever put objects into it has destroyed them.
    void clear();

  private:
    std::vector<std::unique_ptr<std::byte[]>> blocks_;  // Only the last one is in use, and it has more space than all before it together.
    usize size_ = 0;
    usize used_ = 0;
};

/// What a Graph keeps from frame to frame: images and buffers, all of its lists, and the times of the graphics card. Render thread.
///
/// One is enough for everything that belongs to a frame. It must not be older than Gpu.
class GraphCache final {
  public:
    MLE_NO_COPY_MOVE(GraphCache)

    GraphCache() = default;
    ~GraphCache() = default;

    /// Bytes of all images and buffers in it
    [[nodiscard]] u64 memory() const;
    /// The passes of the newest graph that the card has finished, in their order
    [[nodiscard]] std::span<const GraphTime> times() const { return times_.last(); }
    /// For the log, after the card is lost: which pass it was working on
    [[nodiscard]] std::string lastWork() const { return times_.lastWork(); }

  private:
    friend class Graph;
    friend class Pass;
    template <PassKind KIND>
    friend class PassBuilder;

    /// What is behind a resource or a slot
    struct Real {
        Image* image = nullptr;
        Buffer* buffer = nullptr;
        u32 history = NO_INDEX;  // It is the next image of this one.
    };
    /// Belongs to the cache, and to another temporary resource in each frame.
    struct Kept {
        GraphDesc::Resource like{};
        ImageUseFlags use{};
        ImageHnd image{};
        BufferHnd buffer{};
        u32 graph = 0;  // The last one that used it,
        u64 frame = 0;  // and when that was
    };
    struct History {
        Literal name = "";
        GraphImageCI like{};
        std::array<ImageHnd, 2> images{};
        usize newest = 0;  // The one that was drawn last
        u64 drawn = 0;     // The frame of that. 0: there is nothing useful in it.
        u32 graph = 0;     // The last one that asked for it,
        u64 frame = 0;     // and when that was
    };

    /// Finds or makes something for each slot of the plan.
    void findReal();
    Real keep(const GraphPlan::Slot& slot);
    /// Drops what no graph has used for a while.
    void dropOld();

  private:
    u32 graph_ = 0;      // The number of the last one
    u64 frame_ = 0;      // Of the last one
    bool open_ = false;  // The last one still exists.
    std::vector<Kept> kept_;
    std::vector<History> histories_;
    GraphTimes times_;
    std::string not_there_;  // What graph.show asks for, when the log has said that it does not exist

    // Of the last graph
    GraphDesc desc_;
    std::vector<Real> behind_;  // For each resource, as far as it is known before the plan
    Arena functions_;
    GraphPlan plan_;
    GraphChecker checker_;
    std::vector<Real> real_;  // For each slot
    std::vector<vk::MemoryBarrier2> memory_barriers_;
    std::vector<vk::ImageMemoryBarrier2> image_barriers_;
};
}  // namespace mle

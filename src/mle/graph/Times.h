#pragma once

#include <chrono>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "Plan.h"
#include "mle/core/Profiler.h"
#include "mle/gpu/Buffer.h"

namespace mle {
class GpuFrame;

/// How long the card needed for a pass
struct GraphTime {
    Literal name = "";
    u32 number = NO_INDEX;  ///< NO_INDEX when the pass has none.
    f32 ms = 0;
};

/// Lets the card write down when passes begin and end, for the profiler, which shows it as the thread "GPU", and for the log when the card stops
/// working. Render thread.
///
/// A pass begins when everything before it is over. So of two passes that run at the same time, the second one only gets what it adds.
class GraphTimes final {
  public:
    MLE_NO_COPY_MOVE(GraphTimes)

    GraphTimes() = default;
    ~GraphTimes();

    /// Reads what the card has finished, without waiting, and gets ready for so many passes.
    void begin(const GpuFrame& frame, usize passes);
    void beginPass(const GraphDesc::PassDesc& pass);
    void endPass();
    /// The card gets the frame now.
    void end();

    /// The passes of the newest graph that the card has finished
    [[nodiscard]] std::span<const GraphTime> last() const { return last_; }
    /// Which pass the card has finished last, and which one it has not
    [[nodiscard]] std::string lastWork() const;

  private:
    /// The times of one graph
    struct Shot {
        usize size = 0;        // So many passes fit in.
        vk::QueryPool pool{};  // Null when this card has no clock
        BufferHnd marks{};     // When a pass is over, it has the number of the frame here. Only with buffer_marker
        u64 frame = 0;
        PerfClock::time_point submitted{};
        std::vector<GraphTime> passes{};
    };

    void read(Shot& shot);
    void tellProfiler(PerfClock::time_point start);

  private:
    std::vector<Shot> free_;
    std::vector<Shot> running_;  // Oldest first
    Shot open_;                  // Its frame is 0 when there is none.
    vk::CommandBuffer cmd_;

    // Of the shot that was read last
    std::vector<GraphTime> last_;
    std::vector<u64> ticks_;                    // When each pass began and ended
    std::vector<std::chrono::nanoseconds> ns_;  // The same, since the first one began
    PerfClock::time_point end_;

    std::shared_ptr<PerfTrack> track_;
    std::unordered_map<const char*, PerfScopeId> name_ids_;
    std::unordered_map<u32, PerfScopeId> number_ids_;
};
}  // namespace mle

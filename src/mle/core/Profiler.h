#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ConCmd.h"
#include "Service.h"
#include "Threads.h"
#include "mle/utils/containers/SPSCQueue.h"

namespace mle {
using PerfScopeId = u32;
using PerfClock = std::chrono::steady_clock;

/// What one thread has measured, on its way to the profiler. Threads have one of their own.
/// Make another one for something that has no thread, like the graphics card. Only one thread may write to it.
class PerfTrack final {
  public:
    MLE_NO_COPY_MOVE(PerfTrack)

    PerfTrack(ThreadRole role, std::string name);
    ~PerfTrack() = default;

    static std::shared_ptr<PerfTrack> create(ThreadRole role, std::string name);

    /// Opens a scope inside the last one that is still open.
    void begin(PerfScopeId id, PerfClock::time_point time, u32 allocations = 0);
    /// Closes the last one.
    void end(PerfClock::time_point time, u32 allocations = 0);

  private:
    friend class Profiler;
    static constexpr usize EVENTS = 8192;
    static constexpr PerfScopeId END = max<PerfScopeId>();

    struct Event {
        i64 ns = 0;
        PerfScopeId id = END;
        u32 allocations = 0;
    };

    static inline std::atomic<u32> count_ = 0;
    u32 id_ = ++count_;  // Names are not unique.
    ThreadRole role_;
    std::string name_;
    SPSCQueue<Event> events_{EVENTS};
    usize open_ = 0;             // There is always room for their ends.
    usize skipped_ = 0;          // Open as well, but the queue was full.
    std::atomic<u64> lost_ = 0;  // Skipped so far

    // Only for the profiler:
    std::vector<Event> run_;  // Since the outermost scope began
    usize depth_ = 0;
};

/// Measures how long parts of the code take:
///
/// void Enemies::update() {
///     MLE_PERF_SCOPE("Enemies");  // From here to the end of the block
///
/// Scopes inside each other make a tree. Numbers are per run of the outermost scope: that is one frame on the main and the render thread, and
/// one job on a worker. "perf.capture 300" writes the next frames to a file for ui.perfetto.dev.
class Profiler final {
    MLE_SERVICE(Profiler)

  public:
    /// Averages are over this many runs.
    static constexpr usize HISTORY = 120;

    /// Until the end of the block. Use MLE_PERF_SCOPE.
    class Scoped final {
      public:
        MLE_NO_COPY_MOVE(Scoped)
        explicit Scoped(PerfScopeId id);
        ~Scoped();

      private:
        PerfTrack* track_ = nullptr;
    };

    struct Row {
        std::string name;
        usize depth = 0;  ///< 0 is the outermost scope. Children come right after their parent.
        f32 avg_ms = 0;
        f32 p99_ms = 0;
        f32 worst_ms = 0;
        f32 calls = 0;        ///< Per run.
        f32 allocations = 0;  ///< Per run, in debug builds.
        u64 runs = 0;         ///< Since the start.
        f64 total_ms = 0;     ///< Since the start.
    };
    struct ThreadRows {
        std::string name;
        std::vector<Row> rows;
    };

    void init(const Path& capture_dir);
    void shutdown();

    /// The same name always has the same id, for the whole life of the program.
    static PerfScopeId scopeId(std::string_view name);

    /// Takes in what the threads have measured. Once per update.
    void collect();

    [[nodiscard]] std::vector<ThreadRows> rows() const;
    /// Milliseconds of the last runs of an outermost scope, oldest first.
    [[nodiscard]] std::vector<f32> history(std::string_view thread, std::string_view scope) const;
    /// All rows as a table.
    [[nodiscard]] std::string toText() const;

    /// Writes everything that happens in the next runs of the main thread to a file.
    void capture(usize runs);

  private:
    struct Run {
        f32 ms = 0;
        u32 calls = 0;
        u32 allocations = 0;
    };
    struct Node {
        PerfScopeId id = PerfTrack::END;
        std::vector<std::unique_ptr<Node>> children;

        i64 ns = 0;  // These three are the run that is being added.
        u32 calls = 0;
        u32 allocations = 0;

        std::array<Run, HISTORY> last{};
        u64 runs = 0;  // Of the outermost scope
        u64 total_ns = 0;

        Node& child(PerfScopeId child_id);
    };
    struct Open {
        Node* node;
        i64 ns;
        u32 allocations;
    };

    void addRun(const PerfTrack& track);
    static void finishRun(Node& node, u64 run);
    static void addRows(std::vector<Row>& rows, const Node& node, const Node& outermost, usize depth);

    void addToCapture(const PerfTrack& track);
    void finishCapture();

  private:
    std::map<std::string, Node, std::less<>> threads_;
    std::vector<std::shared_ptr<PerfTrack>> tracks_;  // Both only for collect(), so it does not need new memory every time.
    std::vector<Open> open_;

    Path capture_dir_;
    usize capture_runs_ = 0;  // Still to come. 0 is off.
    std::string capture_text_;
    std::vector<u32> capture_threads_;
    std::optional<ConCmd> capture_cmd_;
    std::optional<ConCmd> print_cmd_;
};
}  // namespace mle

/// The id of a scope with a fixed name, looked up only once.
#define MLE_PERF_ID(name_literal)                                     \
    []() {                                                            \
        static const auto id_ = mle::Profiler::scopeId(name_literal); \
        return id_;                                                   \
    }()

#define MLE_PERF_JOIN_IMPL(a, b) a##b
#define MLE_PERF_JOIN(a, b) MLE_PERF_JOIN_IMPL(a, b)

/// Measures from here to the end of the block.
#define MLE_PERF_SCOPE(name_literal)                                   \
    const mle::Profiler::Scoped MLE_PERF_JOIN(perf_scope_, __LINE__) { \
        MLE_PERF_ID(name_literal)                                      \
    }

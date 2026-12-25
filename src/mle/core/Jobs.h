#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "CVar.h"
#include "Service.h"
#include "Threads.h"
#include "mle/utils/RNG.h"
#include "mle/utils/String.h"

namespace mle {
enum class JobPrio : u8 {
    FRAME,       ///< Somebody waits for it before this frame can go on.
    NORMAL,      ///< Soon.
    BACKGROUND,  ///< Loading and everything else that takes long. If there are two workers or more, one stays free of these.
};

/// Who runs a job. Main and the render thread can block each other when some jobs wait() for MAIN and others for RENDER. An .after blocks nobody.
enum class JobLane : u8 {
    WORKER,  ///< Any worker.
    MAIN,    ///< The main thread, at the start of its next update, or while it waits for a job that needs this one.
    RENDER,  ///< The render thread, at the start of its next frame, or while it waits like that. When Gpu::lost(), they run without a Gpu::frame().
};

namespace detail {
struct Job;
}

/// Refers to a job that was started. An empty one counts as done.
class JobHnd final {
  public:
    JobHnd() = default;

    [[nodiscard]] bool done() const;

  private:
    friend class Jobs;
    explicit JobHnd(std::shared_ptr<detail::Job> job) :
        job_(std::move(job)) {}

    std::shared_ptr<detail::Job> job_;
};

struct JobInfo {
    Literal name = "Job";  ///< Shown by the profiler.
    JobPrio prio = JobPrio::NORMAL;
    JobLane lane = JobLane::WORKER;
    std::vector<JobHnd> after{};  ///< It starts when all of these are done.
};

/// Spreads work over all processor cores.
///
/// const auto cull = Jobs::i().run({.name = "Cull", .prio = JobPrio::FRAME}, [&] { ... });
/// const auto sort = Jobs::i().run({.name = "Sort", .prio = JobPrio::FRAME, .after = {cull}}, [&] { ... });
/// Jobs::i().wait(sort);
///
/// A job may start more jobs, and may wait for those it has started itself. If there are many, wait for one that has all of them in its .after:
/// then this job can help with each of them.
class Jobs final {
    MLE_SERVICE(Jobs)

  public:
    struct CreateInfo {
        i32 workers = -1;  ///< -1: the setting jobs.workers decides. 0: no threads, run() does the work itself.
        u64 shuffle = 0;   ///< Without threads: run jobs late and in a random order. Finds a missing .after in tests.
    };
    using CI = CreateInfo;

    void init() { init(CI{}); }
    void init(const CI& ci);
    void shutdown() { stop(); }
    /// Finishes the jobs, and drops those that have not started and are in a lane or have the priority BACKGROUND. Wait for those that matter. A job that
    /// still waits for one of these goes on without it. After that there are no threads, and run() does the work itself. For the end, while everything that
    /// jobs use is there.
    void stop();

    JobHnd run(const JobInfo& info, std::move_only_function<void()> fn);

    /// Returns when the job is done. Meanwhile this thread helps, but only with FRAME jobs, so it cannot get stuck in something long.
    /// The job and everything it needs become FRAME jobs too. Inside of another job they only become as important as that one, and it helps
    /// with nothing else.
    void wait(const JobHnd& job);

    /// Calls fn(begin, end) for parts of 0..count, on this thread and on free workers, and returns when all are done.
    /// A part has `grain` elements, the last one maybe less. The parts are the same however many threads there are.
    /// They must not wait for jobs, but may use parallelFor() themselves.
    template <typename F>
    void parallelFor(Literal name, usize count, usize grain, const F& fn) {
        parallelForImpl(name, count, grain, {.fn = &fn, .call = [](const void* f, usize begin, usize end) { (*as<const F*>(f))(begin, end); }});
    }

    /// Runs the jobs that wait for this thread. MAIN and RENDER only.
    void runLane(JobLane lane);

  private:
    using JobRef = std::shared_ptr<detail::Job>;
    using Queue = std::deque<JobRef>;

    struct RangeFn {
        const void* fn;
        void (*call)(const void* fn, usize begin, usize end);
    };
    void parallelForImpl(Literal name, usize count, usize grain, RangeFn fn);

    void workerLoop(usize id);

    // All of these need the lock. execute() lets go of it while the job runs.
    void execute(const JobRef& job, std::unique_lock<std::mutex>& lock);
    void finish(const JobRef& job);
    bool dropOne(std::span<Queue> queues, std::unique_lock<std::mutex>& lock);
    void drop(const JobRef& job, std::unique_lock<std::mutex>& lock);
    void makeReady(const JobRef& job);
    void addNeed(const JobRef& job, const JobRef& need);
    void raisePrio(const JobRef& job, JobPrio prio);
    JobRef pop(Queue& queue);
    JobRef popForWorker();
    /// `path` begins with the job to wait for and leads to something that it needs. It is kept, so a long chain is walked only once.
    JobRef popForWaiter(std::vector<JobRef>& path);
    /// Without threads, whoever comes by does the work.
    void runWithoutThreads(std::unique_lock<std::mutex>& lock);

  private:
    CVar<i32> worker_setting_{"jobs.workers", -1, "Threads for jobs, after a restart. -1 fits the processor, 0 uses none", {.min = -1, .max = 256}};

    std::atomic<usize> worker_count_ = 0;  // Only init() and stop() change it.
    std::optional<RNG> shuffle_;           // Only init() changes it.

    std::mutex mutex_;                   // For everything below, and for the fields of every job
    std::condition_variable work_cv_;    // Workers with nothing to do
    std::condition_variable waiter_cv_;  // Threads in wait()
    usize waiters_ = 0;
    std::array<Queue, 3> ready_;      // JobPrio
    std::array<Queue, 2> lanes_;      // JobLane::MAIN and RENDER
    std::array<Queue, 2> lanes_now_;  // What runLane() is at
    usize background_running_ = 0;
    usize dropped_ = 0;
    bool stop_ = false;  // Stays true, so nobody waits for a lane any more.

    std::vector<std::thread> workers_;
};
}  // namespace mle

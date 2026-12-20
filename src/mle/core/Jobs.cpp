#include "Jobs.h"

#include <algorithm>
#include <numeric>
#include <span>
#include <unordered_map>

#include "Logger.h"
#include "Profiler.h"

namespace mle {
namespace detail {
struct Job {
    Literal name = "";
    JobPrio prio = JobPrio::NORMAL;
    JobLane lane = JobLane::WORKER;
    bool started = false;  // A queue may still have it.
    bool late = false;     // Started by a job that Jobs::stop() has run. If those ran too, it might never end.
    std::move_only_function<void()> fn;
    std::vector<std::shared_ptr<Job>> after;  // Only those that are not done. It is ready once this is empty. While it runs: what it waits for.
    std::vector<std::shared_ptr<Job>> next;   // Have this one in their `after`.
    std::atomic<bool> done = false;
};
}  // namespace detail

namespace {
thread_local const std::shared_ptr<detail::Job>* current_job_ = nullptr;
thread_local bool stopping_ = false;  // This thread is in Jobs::stop() and runs a job there.

bool runsHere(JobLane lane) {
    return lane == JobLane::WORKER || threads::currentRole() == (lane == JobLane::MAIN ? ThreadRole::MAIN : ThreadRole::RENDER);
}

// Profiler::scopeId() has to lock and to compare text. The address of a literal is enough.
PerfScopeId scopeId(Literal name) {
    thread_local std::unordered_map<const char*, PerfScopeId> ids;
    const auto [it, added] = ids.try_emplace(name.text, 0);
    if (added) {
        it->second = Profiler::scopeId(name.text);
    }
    return it->second;
}
}  // namespace

bool JobHnd::done() const {
    return !job_ || job_->done.load(std::memory_order_acquire);
}

void Jobs::init(const CI& ci) {
    i32 count = ci.workers < 0 ? worker_setting_.get() : ci.workers;
    if (count < 0) {
        // The main and the render thread are busy too.
        count = std::max(1, as<i32>(std::thread::hardware_concurrency()) - 2);
    }
    if (ci.shuffle != 0) {
        MLE_CHECK(count == 0, "jobs can only be shuffled without threads");
        shuffle_.emplace(ci.shuffle);
    }

    worker_count_ = as<usize>(count);
    for (usize i = 0; i < worker_count_; ++i) {
        workers_.emplace_back([this, i] { workerLoop(i); });
    }
    MLE_I("Jobs: {} workers", count);
}

void Jobs::stop() {
    {
        std::scoped_lock lock(mutex_);
        stop_ = true;
    }
    work_cv_.notify_all();
    waiter_cv_.notify_all();
    for (auto& worker : workers_) {
        worker.join();
    }
    workers_.clear();

    // Finishing or dropping a job makes those ready that waited for it, so this goes on until nothing is left.
    std::unique_lock lock(mutex_);
    for (bool more = true; more;) {
        auto job = pop(ready_[0]);
        if (!job) {
            job = pop(ready_[1]);
        }
        if (job && !job->late) {
            stopping_ = true;
            execute(job, lock);  // The render thread can be in the middle of a picture and need what it makes.
            stopping_ = false;
        } else if (job) {
            drop(job, lock);
        } else {
            more = dropOne(ready_, lock) || dropOne(lanes_, lock);
        }
    }
    if (dropped_ > 0) {
        MLE_I("Jobs: dropped {} that had not started", std::exchange(dropped_, 0));
    }
    worker_count_ = 0;
}

JobHnd Jobs::run(const JobInfo& info, std::move_only_function<void()> fn) {
    auto job = std::make_shared<detail::Job>();
    job->name = info.name;
    job->prio = info.prio;
    job->lane = info.lane;
    job->fn = std::move(fn);
    job->late = stopping_;

    std::unique_lock lock(mutex_);
    for (const auto& dep : info.after) {
        if (!dep.done() && !std::ranges::contains(job->after, dep.job_)) {
            addNeed(job, dep.job_);
        }
    }
    if (job->after.empty()) {
        makeReady(job);
    }
    if (worker_count_ == 0 && !shuffle_ && current_job_ == nullptr) {
        runWithoutThreads(lock);
    }
    return JobHnd{std::move(job)};
}

void Jobs::wait(const JobHnd& hnd) {
    std::unique_lock lock(mutex_);
    if (hnd.done()) {
        return;
    }
    if (current_job_ != nullptr) {
        addNeed(*current_job_, hnd.job_);
        waiter_cv_.notify_all();  // Who waits for this job may be able to help now.
    } else {
        raisePrio(hnd.job_, JobPrio::FRAME);
    }

    std::vector<JobRef> path{hnd.job_};
    ++waiters_;
    while (!hnd.done()) {
        if (const auto job = popForWaiter(path)) {
            execute(job, lock);
        } else if (!stop_ || !dropOne(lanes_, lock)) {  // Nobody runs the lanes any more when the service stops.
            waiter_cv_.wait(lock);
        }
    }
    --waiters_;
}

void Jobs::parallelForImpl(Literal name, usize count, usize grain, RangeFn fn) {
    MLE_CHECK(grain > 0);
    const u32 parts = as<u32>((count / grain) + (count % grain > 0 ? 1 : 0));
    const auto run_part = [=](usize i) { fn.call(fn.fn, i * grain, std::min(count, (i + 1) * grain)); };
    const Profiler::Scoped scope{scopeId(name)};

    if (shuffle_) {
        std::vector<usize> order(parts);
        std::iota(order.begin(), order.end(), 0);
        {
            std::scoped_lock lock(mutex_);
            shuffle_->shuffle(std::span<usize>{order});
        }
        std::ranges::for_each(order, run_part);
        return;
    }
    const usize helpers = std::min<usize>(worker_count_, parts > 0 ? parts - 1 : 0);
    if (helpers == 0) {
        for (usize i = 0; i < parts; ++i) {
            run_part(i);
        }
        return;
    }

    struct Progress {
        std::atomic<u32> next = 0;
        std::atomic<u32> finished = 0;
    };
    const auto progress = std::make_shared<Progress>();
    // A helper that comes too late finds no part left, and then it must not touch fn: that is gone already.
    const auto work = [=] {
        u32 finished = 0;
        for (u32 i = progress->next.fetch_add(1, std::memory_order_relaxed); i < parts; i = progress->next.fetch_add(1, std::memory_order_relaxed)) {
            run_part(i);
            ++finished;
        }
        if (finished > 0 && progress->finished.fetch_add(finished, std::memory_order_acq_rel) + finished == parts) {
            progress->finished.notify_all();
        }
    };

    auto prio = JobPrio::FRAME;
    if (current_job_ != nullptr) {
        std::scoped_lock lock(mutex_);  // Somebody can start to wait for this job at any time.
        prio = (*current_job_)->prio;
    }
    for (usize i = 0; i < helpers; ++i) {
        run({.name = name, .prio = prio}, work);
    }
    work();
    for (u32 v = progress->finished.load(std::memory_order_acquire); v != parts; v = progress->finished.load(std::memory_order_acquire)) {
        progress->finished.wait(v, std::memory_order_acquire);
    }
}

void Jobs::runLane(JobLane lane) {
    MLE_CHECK(lane != JobLane::WORKER);
    MLE_ASSERT(runsHere(lane));

    std::unique_lock lock(mutex_);
    // Not those that are started meanwhile, or a job that starts itself again would never let the frame go on.
    auto& queue = lanes_now_.at(std::to_underlying(lane) - 1);
    queue.swap(lanes_.at(std::to_underlying(lane) - 1));
    while (const auto job = pop(queue)) {
        execute(job, lock);
    }
    if (worker_count_ == 0) {
        runWithoutThreads(lock);
    }
}

void Jobs::workerLoop(usize id) {
    threads::setCurrent(ThreadRole::WORKER, fmt::format("worker {}", id));

    std::unique_lock lock(mutex_);
    while (!stop_) {
        const auto job = popForWorker();
        if (!job) {
            work_cv_.wait(lock);
            continue;
        }
        const bool background = job->prio == JobPrio::BACKGROUND;
        background_running_ += background ? 1 : 0;
        execute(job, lock);
        if (background) {
            --background_running_;
            work_cv_.notify_one();
        }
    }
}

void Jobs::execute(const JobRef& job, std::unique_lock<std::mutex>& lock) {
    lock.unlock();
    const auto* outer = std::exchange(current_job_, &job);
    {
        const Profiler::Scoped scope{scopeId(job->name)};
        job->fn();
        job->fn = nullptr;  // What it holds is gone before anybody sees that it is done.
    }
    current_job_ = outer;
    lock.lock();
    finish(job);
}

void Jobs::finish(const JobRef& job) {
    job->done.store(true, std::memory_order_release);
    for (const auto& next : std::exchange(job->next, {})) {
        std::erase(next->after, job);
        if (next->after.empty() && !next->started) {
            makeReady(next);
        }
    }
    if (waiters_ > 0) {
        waiter_cv_.notify_all();
    }
}

bool Jobs::dropOne(std::span<Queue> queues, std::unique_lock<std::mutex>& lock) {
    for (auto& queue : queues) {
        if (const auto job = pop(queue)) {
            drop(job, lock);
            return true;
        }
    }
    return false;
}

void Jobs::drop(const JobRef& job, std::unique_lock<std::mutex>& lock) {
    lock.unlock();
    job->fn = nullptr;
    lock.lock();
    finish(job);
    ++dropped_;
}

void Jobs::makeReady(const JobRef& job) {
    if (job->lane == JobLane::WORKER) {
        ready_.at(std::to_underlying(job->prio)).push_back(job);
        work_cv_.notify_one();
    } else {
        lanes_.at(std::to_underlying(job->lane) - 1).push_back(job);
    }
    if (waiters_ > 0) {
        waiter_cv_.notify_all();
    }
}

void Jobs::addNeed(const JobRef& job, const JobRef& need) {
    need->next.push_back(job);
    job->after.push_back(need);
    raisePrio(need, job->prio);
}

void Jobs::raisePrio(const JobRef& job, JobPrio prio) {
    // What a job needs is never less important than the job itself, so this ends where nothing changes.
    std::vector<JobRef> todo{job};
    while (!todo.empty()) {
        const auto j = std::move(todo.back());
        todo.pop_back();
        if (j->prio <= prio) {
            continue;
        }
        j->prio = prio;
        todo.insert(todo.end(), j->after.begin(), j->after.end());
        if (j->lane == JobLane::WORKER && j->after.empty() && !j->started) {
            makeReady(j);  // Once more, in the queue where it belongs now.
        }
    }
}

Jobs::JobRef Jobs::pop(Queue& queue) {
    while (!queue.empty()) {
        if (shuffle_) {
            std::swap(queue.front(), queue[shuffle_->rngu(0, queue.size() - 1)]);
        }
        auto job = std::move(queue.front());
        queue.pop_front();
        if (!std::exchange(job->started, true)) {
            return job;
        }
    }
    return nullptr;
}

Jobs::JobRef Jobs::popForWorker() {
    if (shuffle_) {
        // A priority is only a wish, so jobs must not rely on it either.
        std::array<usize, 3> order{0, 1, 2};
        shuffle_->shuffle(std::span<usize>{order});
        for (const usize i : order) {
            if (auto job = pop(ready_.at(i))) {
                return job;
            }
        }
        return nullptr;
    }
    if (auto job = pop(ready_[0])) {
        return job;
    }
    if (auto job = pop(ready_[1])) {
        return job;
    }
    // One worker stays free, or a frame has to wait for a texture. With a single one that is not possible.
    const bool free_worker = background_running_ + 1 < std::max<usize>(worker_count_, 2);
    return free_worker ? pop(ready_[2]) : nullptr;
}

Jobs::JobRef Jobs::popForWaiter(std::vector<JobRef>& path) {
    // On top of a job runs only what that one needs. Anything else could wait for it in turn, and both would stay there forever.
    if (current_job_ == nullptr) {
        if (auto job = worker_count_ == 0 ? popForWorker() : pop(ready_[0])) {
            return job;
        }
    }
    while (path.back()->done) {
        path.pop_back();
    }
    while (!path.back()->after.empty()) {
        path.push_back(path.back()->after.back());
        // In a circle the end of the path meets its middle after a while.
        MLE_CHECK(path.back() != path[(path.size() - 1) / 2], "jobs wait for each other, starting with '{}'", path.back()->name.text);
    }
    const auto& job = path.back();
    return runsHere(job->lane) && !std::exchange(job->started, true) ? job : nullptr;
}

void Jobs::runWithoutThreads(std::unique_lock<std::mutex>& lock) {
    while (const auto job = popForWorker()) {
        execute(job, lock);
    }
}
}  // namespace mle

#include "PerfTracker.h"

#include <unordered_map>

#include "mle/core/Logger.h"

namespace mle {
namespace {
// Not part of the service: ids live in static variables all over the code, so their names must live as long.
struct CounterNames {
    std::mutex mutex;
    std::unordered_map<std::string, PerfTracker::CounterId> ids;
    std::vector<std::string> names;
};

CounterNames& counterNames() {
    static CounterNames instance;
    return instance;
}

f64 microsPerCall(u64 ns, u64 calls) {
    return as<f64>(ns) / as<f64>(calls) / 1000.0;
}
}  // namespace

PerfTracker::CounterId PerfTracker::registerCounter(const char* name) {
    auto& cn = counterNames();
    std::scoped_lock lock(cn.mutex);
    const auto [it, added] = cn.ids.try_emplace(name, as<CounterId>(cn.names.size()));
    if (added) {
        MLE_CHECK(cn.names.size() < MAX_COUNTERS, "too many perf counters");
        cn.names.emplace_back(name);
    }
    return it->second;
}

void PerfTracker::record(CounterId id, std::chrono::nanoseconds ns) {
    if (!running()) {
        return;
    }
    auto& e = i().entries_.at(id);
    e.ns.fetch_add(as<u64>(ns.count()), std::memory_order_relaxed);
    e.calls.fetch_add(1, std::memory_order_relaxed);
}

void PerfTracker::init() {
    first_time_ = Clock::now();
    update_thread_ = std::jthread([this](const std::stop_token& st) { update(st); });
}

void PerfTracker::shutdown() {
    update_thread_.request_stop();
    update_thread_.join();

    MLE_I("PerfTracker: averages of {:.1f}s", std::chrono::duration<f64>(Clock::now() - first_time_).count());
    auto& cn = counterNames();
    std::scoped_lock lock(cn.mutex);
    for (usize id = 0; id < cn.names.size(); ++id) {
        if (const auto& e = lifetime_.at(id); e.calls > 0) {
            MLE_I("  {}: {:.3f} µs ({} calls)", cn.names[id], microsPerCall(e.ns, e.calls), e.calls);
        }
    }
}

void PerfTracker::update(const std::stop_token& st) {
    auto next = Clock::now() + 1s;
    std::unique_lock lock(wait_mtx_);
    while (!wait_cv_.wait_until(lock, st, next, [] { return false; }) && !st.stop_requested()) {
        publish();
        next += 1s;
    }
}

void PerfTracker::publish() {
    Samples samples;
    {
        auto& cn = counterNames();
        std::scoped_lock lock(cn.mutex);
        for (usize id = 0; id < cn.names.size(); ++id) {
            const u64 ns = entries_.at(id).ns.exchange(0, std::memory_order_relaxed);
            const u64 calls = entries_.at(id).calls.exchange(0, std::memory_order_relaxed);
            if (calls == 0) {
                continue;
            }
            lifetime_.at(id).ns += ns;
            lifetime_.at(id).calls += calls;
            samples.push_back({.name = cn.names[id], .last_sec_ns = ns, .per_call_us = microsPerCall(ns, calls), .calls_last_sec = calls});
        }
    }

    for (const auto& s : samples) {
        MLE_D("Perf: {}: {:.3f} µs ({} calls)", s.name, s.per_call_us, s.calls_last_sec);
    }

    // The lock stays, so nobody can destroy a listener while it runs.
    std::scoped_lock lock(new_samples_listeners_mtx_);
    for (auto* listener : new_samples_listeners_) {
        listener->cb_(samples);
    }
}

void PerfTracker::addNewSamplesListener(PerfNewSamplesListenerRef l) {
    std::scoped_lock lock(new_samples_listeners_mtx_);
    new_samples_listeners_.insert(l);
}

void PerfTracker::removeNewSamplesListener(PerfNewSamplesListenerRef l) {
    std::scoped_lock lock(new_samples_listeners_mtx_);
    new_samples_listeners_.erase(l);
}
}  // namespace mle

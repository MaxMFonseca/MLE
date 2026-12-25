#include "Fronts.h"

#include <algorithm>
#include <thread>
#include <utility>

#include "OwnCook.h"
#include "mle/core/Logger.h"

namespace mle::assets {
FrontHnd Fronts::known(std::string_view file) const {
    const std::scoped_lock lock{mutex_};
    const auto it = entries_.find(file);
    return it != entries_.end() ? it->second.front : nullptr;
}

FrontHnd Fronts::get(const std::string& file) {
    std::unique_lock lock{mutex_};
    while (true) {
        auto& entry = entries_[file];  // Nobody ever removes one.
        if (entry.front || entry.is_busy) {
            return entry.front;
        }
        const u64 changes = changes_;
        lock.unlock();
        FrontHnd front = Front::read(file);  // Two threads may do this at the same time. Then the first result counts for both.
        lock.lock();
        if (entry.front || entry.is_busy || changes != changes_) {
            continue;  // After a change nobody knows whether this is the old file or the new one.
        }
        if (!front->is_raw) {
            report(front->error);
            entry.is_new = false;
            return entry.front = std::move(front);
        }
        lookAgain(file);
        break;
    }
    lock.unlock();
    startLooking();
    return nullptr;
}

void Fronts::whenCooked(const std::string& file, std::move_only_function<void()> fn, bool newest) {
    {
        const std::scoped_lock lock{mutex_};
        if (auto& entry = entries_[file]; entry.is_busy && (newest || !entry.front)) {
            entry.waiting.push_back(std::move(fn));
            return;
        }
    }
    fn();
}

void Fronts::forget(const FrontHnd& front) {
    const std::scoped_lock lock{mutex_};
    if (const auto it = entries_.find(front->name); it != entries_.end() && it->second.front == front) {
        it->second.front = nullptr;
    }
}

bool Fronts::check(const FrontHnd& front) {
    {
        const std::scoped_lock lock{mutex_};
        auto& entry = entries_[front->name];
        const u64 now = changes_ + 1;
        if (entry.is_busy || !front->error.empty() || front->is_checked.exchange(true) || std::exchange(entry.checked, now) == now) {
            return entry.is_busy;
        }
        entry.is_busy = true;
        entry.is_stale = false;
    }
    const bool is_old = isOld(*front, false);
    bool is_busy = false;
    std::vector<std::move_only_function<void()>> waiting;
    {
        const std::scoped_lock lock{mutex_};
        auto& entry = entries_[front->name];
        is_busy = entry.is_busy = is_old || entry.is_stale;
        if (is_busy) {
            queue_.push_back(front->name);
        } else {
            waiting = std::exchange(entry.waiting, {});
        }
    }
    std::ranges::for_each(waiting, [](auto& fn) { fn(); });
    startLooking();
    return is_busy;
}

void Fronts::reload(std::span<const std::string> files) {
    {
        const std::scoped_lock lock{mutex_};
        ++changes_;
        said_.clear();
        for (const auto& [file, entry] : entries_) {
            // Without a front somebody has thrown the old one away, but others still show what was in it.
            if (entry.is_busy || (entry.front ? entry.front->comesFrom(files) : !entry.is_new)) {
                lookAgain(file);
            }
        }
    }
    startLooking();
}

void Fronts::close() {
    const std::scoped_lock lock{mutex_};
    closed_ = true;
}

void Fronts::report(const std::string& mistake) {
    if (!mistake.empty() && said_.insert(mistake).second) {
        MLE_E("{}", mistake);
    }
}

void Fronts::lookAgain(const std::string& file) {
    auto& entry = entries_[file];
    if (std::exchange(entry.is_busy, true)) {
        entry.is_stale = true;
    } else {
        queue_.push_back(file);
    }
}

void Fronts::startLooking() {
    // Cooking takes seconds and a lot of memory, and everything else that loads needs the processor too.
    static const usize MAX_JOBS = std::max(std::thread::hardware_concurrency() / 2, 1U);
    while (true) {
        {
            const std::scoped_lock lock{mutex_};
            if (closed_ || queue_.empty() || looking_ >= MAX_JOBS) {
                return;
            }
            ++looking_;
        }
        jobs_.run(JobPrio::BACKGROUND, [this] { lookAtNext(); });
    }
}

void Fronts::lookAtNext() {
    std::string file;
    {
        const std::scoped_lock lock{mutex_};
        --looking_;
        if (closed_ || queue_.empty()) {
            return;
        }
        ++looking_;
        file = std::move(queue_.front());
        queue_.pop_front();
        entries_[file].is_stale = false;
    }

    auto front = Front::read(file);
    std::string error;
    if (front->is_raw || (front->error.empty() && isOld(*front, true))) {
        if (auto own = cookOwn(file); own->error.empty() || front->is_raw) {
            front = std::move(own);
        } else {
            error = own->error;  // Then the last good one stays.
            front->asked = own->asked;
        }
    }
    front->is_checked = true;

    std::vector<std::move_only_function<void()>> waiting;
    bool is_new = false;
    {
        const std::scoped_lock lock{mutex_};
        report(error.empty() ? front->error : error);
        auto& entry = entries_[file];
        --looking_;
        is_new = std::exchange(entry.is_new, false);
        entry.front = std::move(front);
        entry.is_busy = entry.is_stale;
        if (entry.is_busy) {
            queue_.push_back(file);
        }
        waiting = std::exchange(entry.waiting, {});
    }
    if (!is_new) {
        changed_(file);  // First, or those who have waited would do everything twice.
    }
    std::ranges::for_each(waiting, [](auto& fn) { fn(); });
    startLooking();
}
}  // namespace mle::assets

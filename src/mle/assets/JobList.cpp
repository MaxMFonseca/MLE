#include "JobList.h"

namespace mle::assets {
void JobList::run(JobPrio prio, std::move_only_function<void()> fn) {
    auto job = Jobs::i().run({.name = "Load assets", .prio = prio}, std::move(fn));
    const std::scoped_lock lock{mutex_};
    std::erase_if(jobs_, [](const JobHnd& other) { return other.done(); });
    jobs_.push_back(std::move(job));
}

void JobList::wait() {
    while (true) {
        JobHnd job;
        {
            const std::scoped_lock lock{mutex_};
            if (jobs_.empty()) {
                return;
            }
            job = std::move(jobs_.back());
            jobs_.pop_back();
        }
        Jobs::i().wait(job);
    }
}
}  // namespace mle::assets

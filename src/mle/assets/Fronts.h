#pragma once

#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Front.h"
#include "JobList.h"

namespace mle::assets {
/// The facts about all files that somebody has asked for. When a file has to be cooked first, a job does that. Any thread.
class Fronts final {
  public:
    MLE_NO_COPY_MOVE(Fronts)

    using ChangedFn = std::function<void(const std::string& file)>;
    /// `changed` runs in a job after somebody has looked at a file again. It may be the same as before.
    Fronts(JobList& jobs, ChangedFn changed) :
        jobs_(jobs),
        changed_(std::move(changed)) {}
    ~Fronts() = default;

    [[nodiscard]] FrontHnd known(std::string_view file) const;
    /// Reads them when nobody has done so before. Null when the file has to be cooked first, which begins with this.
    [[nodiscard]] FrontHnd get(const std::string& file);
    /// Runs fn when get() has an answer: in another job, or right here when it has one already. With `newest`, an old answer is not enough while
    /// somebody looks at the file again.
    void whenCooked(const std::string& file, std::move_only_function<void()> fn, bool newest = false);
    /// They do not fit to what is on the disk any more.
    void forget(const FrontHnd& front);
    /// Cooks it again when its source is newer. Returns whether somebody does that, or still finds it out. Only for jobs.
    bool check(const FrontHnd& front);
    /// These files have changed.
    void reload(std::span<const std::string> files);

    /// Nothing new begins after this.
    void close();

  private:
    struct Entry {
        FrontHnd front;
        bool is_new = true;     // Nobody has ever got an answer.
        bool is_busy = false;   // Somebody looks at it again, or is about to.
        bool is_stale = false;  // It has changed since he has begun.
        u64 checked = 0;        // After this many changes somebody has compared it with its source. It counts for all fronts since then.
        std::vector<std::move_only_function<void()>> waiting;
    };

    void lookAgain(const std::string& file);  // Needs the lock.
    void startLooking();
    void lookAtNext();
    void report(const std::string& mistake);  // Needs the lock.

  private:
    JobList& jobs_;
    ChangedFn changed_;

    mutable std::mutex mutex_;  // For everything below
    std::map<std::string, Entry, std::less<>> entries_;
    std::deque<std::string> queue_;
    usize looking_ = 0;           // Jobs that do this
    u64 changes_ = 0;             // How often somebody has called reload()
    std::set<std::string> said_;  // Mistakes since then. One in the rules counts for every file.
    bool closed_ = false;
};
}  // namespace mle::assets

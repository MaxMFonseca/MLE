#pragma once

#include "Consts.h"

#define SPDLOG_ACTIVE_LEVEL SPDLOG_LEVEL_TRACE  // MLE_LOG decides.
#include <spdlog/spdlog.h>

#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Service.h"

// MLE_I("Game started: version {}", version);
// MLE_VD(score);                      "score: <value>"
// MLE_I(MLE_3V(player, score, lvl));  "player: <value>, score: <value>, lvl: <value>"
//
// Levels below MAX_LOG_LEVEL cost nothing, but the compiler still checks the line.
#define MLE_LOG(s, ...)                                                             \
    do {                                                                            \
        if constexpr (SPDLOG_LEVEL_##s >= std::to_underlying(mle::MAX_LOG_LEVEL)) { \
            SPDLOG_##s(__VA_ARGS__);                                                \
        }                                                                           \
    } while (false)
#define MLE_T(...) MLE_LOG(TRACE, __VA_ARGS__)
#define MLE_D(...) MLE_LOG(DEBUG, __VA_ARGS__)
#define MLE_I(...) MLE_LOG(INFO, __VA_ARGS__)
#define MLE_W(...) MLE_LOG(WARN, __VA_ARGS__)
#define MLE_E(...) MLE_LOG(ERROR, __VA_ARGS__)
#define MLE_C(...) MLE_LOG(CRITICAL, __VA_ARGS__)

#define MLE_1V(e) "{}: {}", #e, (e)
#define MLE_2V(e1, e2) "{}: {}, {}: {}", #e1, (e1), #e2, (e2)
#define MLE_3V(e1, e2, e3) "{}: {}, {}: {}, {}: {}", #e1, (e1), #e2, (e2), #e3, (e3)
#define MLE_4V(e1, e2, e3, e4) "{}: {}, {}: {}, {}: {}, {}: {}", #e1, (e1), #e2, (e2), #e3, (e3), #e4, (e4)
#define MLE_5V(e1, e2, e3, e4, e5) "{}: {}, {}: {}, {}: {}, {}: {}, {}: {}", #e1, (e1), #e2, (e2), #e3, (e3), #e4, (e4), #e5, (e5)
#define MLE_6V(e1, e2, e3, e4, e5, e6) "{}: {}, {}: {}, {}: {}, {}: {}, {}: {}, {}: {}", #e1, (e1), #e2, (e2), #e3, (e3), #e4, (e4), #e5, (e5), #e6, (e6)

#define MLE_VT(e) MLE_T(MLE_1V(e))
#define MLE_VD(e) MLE_D(MLE_1V(e))
#define MLE_VI(e) MLE_I(MLE_1V(e))
#define MLE_VW(e) MLE_W(MLE_1V(e))
#define MLE_VE(e) MLE_E(MLE_1V(e))
#define MLE_VC(e) MLE_C(MLE_1V(e))

/// Logs only the first time this line is reached.
#define MLE_LOG_ONCE(s, ...)             \
    do {                                 \
        static std::atomic_flag logged_; \
        if (!logged_.test_and_set()) {   \
            MLE_LOG(s, __VA_ARGS__);     \
        }                                \
    } while (false)
#define MLE_W_ONCE(...) MLE_LOG_ONCE(WARN, __VA_ARGS__)
#define MLE_E_ONCE(...) MLE_LOG_ONCE(ERROR, __VA_ARGS__)

/// Logs at most once per period, for problems that show up every frame.
#define MLE_LOG_EVERY(s, period, ...)            \
    do {                                         \
        static mle::detail::LogLimiter limiter_; \
        if (limiter_.pass(period)) {             \
            MLE_LOG(s, __VA_ARGS__);             \
        }                                        \
    } while (false)
#define MLE_W_EVERY(period, ...) MLE_LOG_EVERY(WARN, period, __VA_ARGS__)
#define MLE_E_EVERY(period, ...) MLE_LOG_EVERY(ERROR, period, __VA_ARGS__)

namespace mle {
namespace detail {
class LogLimiter {
  public:
    bool pass(std::chrono::nanoseconds period);

  private:
    std::atomic<i64> next_ns_ = min<i64>();
};
}  // namespace detail

struct LoggerData;

/// Writes to the terminal and to logs/latest.log in the user folder. The logs of the last runs are kept.
/// The macros work before it runs, but then only print to the terminal.
class Logger final {
    MLE_SERVICE(Logger)

  public:
    void init(const Path& dir);
    void shutdown();

    void flush();

    /// The last lines, oldest first.
    [[nodiscard]] std::vector<std::string> recentLines(usize count) const;

  private:
    std::shared_ptr<LoggerData> data_;
};
}  // namespace mle

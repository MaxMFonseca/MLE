#pragma once

#include <spdlog/fmt/fmt.h>

#include <concepts>
#include <source_location>
#include <string>
#include <utility>

#include "Consts.h"
#include "Result.h"

namespace mle {
/// Logs the message, writes the crash report and ends the program.
[[noreturn]] void crash(const std::string& msg, const std::source_location& loc = std::source_location::current());

namespace detail {
template <typename T>
constexpr bool passed(const T& v) {
    if constexpr (std::same_as<T, Result>) {
        return !isError(v);
    } else {
        return static_cast<bool>(v);
    }
}

inline std::string failMessage(const char* what) {
    return what;
}

template <typename... Args>
std::string failMessage(const char* what, fmt::format_string<Args...> fmt_str, Args&&... args) {
    return fmt::format("{} ({})", fmt::format(fmt_str, std::forward<Args>(args)...), what);
}
}  // namespace detail

/// Value of an Expected that cannot be an error here. Ends the program when it is.
template <typename T>
[[nodiscard]] T unwrap(Expected<T>&& e, const std::source_location& loc = std::source_location::current()) {
    if (!e.has_value()) {
        crash(fmt::format("Unwrapping an error: {}", e.error()), loc);
    }
    return std::move(e).value();
}

/// Ends the program when the result is an error.
inline void check(Result res, const std::source_location& loc = std::source_location::current()) {
    if (isError(res)) {
        crash(fmt::format("Check error: {}", res), loc);
    }
}
}  // namespace mle

/// Ends the program with a formatted message.
#define MLE_CRASH(...) mle::crash(fmt::format(__VA_ARGS__))

/// Always checked, in release builds too: MLE_CHECK(cond) or MLE_CHECK(cond, "format", args...).
/// cond can be anything with a bool value, or a Result.
#define MLE_CHECK(cond, ...)                                                                         \
    do {                                                                                             \
        if (!mle::detail::passed(cond)) [[unlikely]] {                                               \
            mle::crash(mle::detail::failMessage("Check failed: " #cond __VA_OPT__(, ) __VA_ARGS__)); \
        }                                                                                            \
    } while (false)

/// Catches programmer errors in debug builds. Release builds skip it, so cond must not have side effects.
/// Never use it for files, scripts or anything else a player or modder can change.
#ifdef MLE_IS_DEBUG_BUILD
#define MLE_ASSERT(cond, ...)                                                                            \
    do {                                                                                                 \
        if (!mle::detail::passed(cond)) [[unlikely]] {                                                   \
            mle::crash(mle::detail::failMessage("Assertion failed: " #cond __VA_OPT__(, ) __VA_ARGS__)); \
        }                                                                                                \
    } while (false)
#else
#define MLE_ASSERT(cond, ...)                                            \
    do {                                                                 \
        if constexpr (false) {                                           \
            (void)mle::detail::passed(cond);                             \
            __VA_OPT__((void)mle::detail::failMessage("", __VA_ARGS__);) \
        }                                                                \
    } while (false)
#endif

/// For the end of a switch over all values and similar. Reaching it is undefined behaviour in release builds!
#ifdef MLE_IS_DEBUG_BUILD
#define MLE_UNREACHABLE mle::crash("Unreachable code reached.")
#else
#define MLE_UNREACHABLE std::unreachable()
#endif

#pragma once

#include <utility>

#include "mle/utils/Types.h"

#define MLE_NO_COPY(Class)        \
    Class(const Class&) = delete; \
    Class& operator=(const Class&) = delete;

#define MLE_NO_MOVE(Class)   \
    Class(Class&&) = delete; \
    Class& operator=(Class&&) = delete;

#define MLE_NO_COPY_MOVE(Class) \
    MLE_NO_COPY(Class)          \
    MLE_NO_MOVE(Class)

#define MLE_NOOP ((void)0)

/// One instance, created on first use and never destroyed. For tables and caches.
/// Everything that must start or stop at a known time is a service, see mle/core/Service.h.
#define MLE_SINGLETON(Class)                 \
  public:                                    \
    static Class& i() {                      \
        static auto* instance = new Class(); \
        return *instance;                    \
    }                                        \
    MLE_NO_COPY_MOVE(Class)                  \
    ~Class() = default;                      \
                                             \
  private:                                   \
    Class() = default;

namespace mle {
/// static_cast, but shorter.
/// I wish C++ had a built-in `as` keyword for this purpose.
/// Imagine... (a as f32) instead of static_cast<f32>(a).
template <typename T, typename U>
constexpr T as(U&& value) {
    return static_cast<T>(std::forward<U>(value));
}

/// reinterpret_cast, but shorter.
template <typename T, typename U>
constexpr T rAs(U value) {
    return reinterpret_cast<T>(value);
}

/// std::visit(Overloaded{[](int) {}, [](const std::string&) {}}, variant);
template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
}  // namespace mle

#pragma once

#include <memory>
#include <utility>

#include "Assert.h"
#include "mle/utils/Utils.h"

/// A class with one running instance, reached through X::i(). A ServiceScope starts it with init() and
/// stops it with shutdown(), so services stop in the reverse order and can be started again.
#define MLE_SERVICE(Class)                                                          \
  public:                                                                           \
    static Class& i() {                                                             \
        MLE_CHECK(instance_ != nullptr, #Class " is used while it is not running"); \
        return *instance_;                                                          \
    }                                                                               \
    [[nodiscard]] static bool running() {                                           \
        return instance_ != nullptr;                                                \
    }                                                                               \
    MLE_NO_COPY_MOVE(Class)                                                         \
    ~Class() = default;                                                             \
                                                                                    \
  private:                                                                          \
    friend class mle::ServiceScope<Class>;                                          \
    static inline Class* instance_ = nullptr;                                       \
    Class() = default;

namespace mle {
/// Runs a service for as long as it exists.
template <typename T>
class ServiceScope final {
  public:
    MLE_NO_COPY_MOVE(ServiceScope)

    template <typename... Args>
    explicit ServiceScope(Args&&... args) {
        MLE_CHECK(T::instance_ == nullptr, "a service was started twice");
        service_.reset(new T());  // The constructor is private
        T::instance_ = service_.get();
        if constexpr (std::is_same_v<decltype(service_->init(std::forward<Args>(args)...)), Result>) {
            result_ = service_->init(std::forward<Args>(args)...);
        } else {
            service_->init(std::forward<Args>(args)...);
        }
        if (isError(result_)) {
            T::instance_ = nullptr;
            service_.reset();
        }
    }

    ~ServiceScope() {
        if (service_) {
            service_->shutdown();
            T::instance_ = nullptr;
        }
    }

    /// What init() returned. After an error the service is not running, and init() has cleaned up after itself.
    [[nodiscard]] Result result() const { return result_; }

  private:
    std::unique_ptr<T> service_;
    Result result_ = Result::OK;
};
}  // namespace mle

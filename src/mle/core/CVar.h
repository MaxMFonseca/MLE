#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "Result.h"
#include "mle/utils/String.h"
#include "mle/utils/Utils.h"

namespace mle {
/// A named value the player, the terminal or the command line can change while the game runs.
class CVarBase {
  public:
    MLE_NO_COPY_MOVE(CVarBase)

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] const std::string& description() const { return description_; }
    [[nodiscard]] bool saved() const { return saved_; }

    [[nodiscard]] virtual std::string toString() const = 0;
    [[nodiscard]] virtual std::string defaultToString() const = 0;
    /// Changes the value, or returns the reason why the text is not allowed.
    virtual Result setFromString(std::string_view text) = 0;

    /// Called on the main thread at the start of the update after a change, however often it changed.
    void onChange(std::move_only_function<void()> cb) { on_change_ = std::move(cb); }

  protected:
    CVarBase(std::string name, std::string description, bool saved) :
        name_(std::move(name)),
        description_(std::move(description)),
        saved_(saved) {}
    ~CVarBase() = default;

    // Called by the final class, because the console uses the virtual functions above.
    void add();
    void remove();
    void markChanged() { changed_.store(true, std::memory_order_release); }

  private:
    friend class Console;

    std::string name_;
    std::string description_;
    bool saved_;
    std::atomic<bool> changed_ = false;
    std::move_only_function<void()> on_change_;
};

namespace detail {
template <typename T>
struct CVarStorage {
    [[nodiscard]] T load() const { return v.load(std::memory_order_relaxed); }
    void store(T n) { v.store(n, std::memory_order_relaxed); }
    std::atomic<T> v;
};

template <>
struct CVarStorage<std::string> {
    [[nodiscard]] std::string load() const {
        std::scoped_lock lock(m);
        return v;
    }
    void store(std::string n) {
        std::scoped_lock lock(m);
        v = std::move(n);
    }
    mutable std::mutex m;
    std::string v;
};

std::optional<bool> parseBool(std::string_view text);

template <typename T>
Expected<T> parseCVar(std::string_view text) {
    if constexpr (std::is_same_v<T, std::string>) {
        return std::string{text};
    } else if constexpr (std::is_same_v<T, bool>) {
        const auto v = parseBool(text);
        return v ? Expected<T>{*v} : std::unexpected(Result::PARSE_ERROR);
    } else if constexpr (std::is_enum_v<T>) {
        const auto v = enumFrom<T>(text);
        return v ? Expected<T>{*v} : std::unexpected(Result::PARSE_ERROR);
    } else {
        const auto v = strTo<T>(text);
        return v || v.error() == Result::OUT_OF_RANGE ? v : std::unexpected(Result::PARSE_ERROR);
    }
}
}  // namespace detail

template <typename T>
struct CVarOptions {
    bool saved = false;      ///< Kept in settings.cfg.
    std::optional<T> min{};  ///< Smaller values are refused.
    std::optional<T> max{};  ///< Larger values are refused.
};

/// CVar<u32> target_fps_{"renderer.target_fps", 0, "0 is unlimited", {.saved = true, .max = 1000}};
///
/// T is bool, a number, a string or an enum. Reading and changing it is safe from every thread.
template <typename T>
class CVar final : public CVarBase {
  public:
    MLE_NO_COPY_MOVE(CVar)

    CVar(std::string name, T default_value, std::string description, CVarOptions<T> options = {}) :
        CVarBase(std::move(name), std::move(description), options.saved),
        default_(std::move(default_value)),
        options_(std::move(options)) {
        value_.store(default_);
        add();
    }
    ~CVar() { remove(); }

    [[nodiscard]] T get() const { return value_.load(); }

    Result set(T value) {
        if constexpr (std::is_floating_point_v<T>) {
            if (!std::isfinite(value)) {
                return Result::OUT_OF_RANGE;
            }
        } else if constexpr (std::is_same_v<T, std::string>) {
            // settings.cfg has one line per value, so the rest would become a setting of its own.
            if (options_.saved && value.find_first_of("\r\n") != std::string::npos) {
                return Result::INVALID_ARGUMENT;
            }
        }
        if ((options_.min && value < *options_.min) || (options_.max && *options_.max < value)) {
            return Result::OUT_OF_RANGE;
        }
        value_.store(std::move(value));
        markChanged();
        return Result::OK;
    }

    [[nodiscard]] std::string toString() const override { return format(get()); }
    [[nodiscard]] std::string defaultToString() const override { return format(default_); }

    Result setFromString(std::string_view text) override {
        auto value_r = detail::parseCVar<T>(text);
        if (!value_r.has_value()) {
            return value_r.error();
        }
        return set(std::move(value_r).value());
    }

  private:
    static std::string format(const T& v) {
        if constexpr (std::is_enum_v<T>) {
            return toLower(enumName(v));
        } else {
            return fmt::format("{}", v);
        }
    }

  private:
    detail::CVarStorage<T> value_;
    T default_;
    CVarOptions<T> options_;
};
}  // namespace mle

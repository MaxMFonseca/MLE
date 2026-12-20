#pragma once

#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>
#include <variant>

#include "mle/core/Assert.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
namespace detail {
template <typename T>
struct IsNumbers : std::bool_constant<std::is_arithmetic_v<T> || std::is_enum_v<T>> {};
template <glm::length_t N, typename T, glm::qualifier Q>
struct IsNumbers<glm::vec<N, T, Q>> : std::true_type {};
template <typename T, glm::qualifier Q>
struct IsNumbers<glm::qua<T, Q>> : std::true_type {};
template <glm::length_t C, glm::length_t R, typename T, glm::qualifier Q>
struct IsNumbers<glm::mat<C, R, T, Q>> : std::true_type {};
}  // namespace detail

/// See atMost().
template <typename T, typename Most>
struct AtMost {
    T& value;
    Most most;
};
/// In fields(), around a number, an enum, a text or a list: what is more, or longer, or below 0 is a mistake in the bytes.
template <typename T, typename Most>
[[nodiscard]] AtMost<T, Most> atMost(T& value, Most most) {
    return {value, most};
}

/// Turns values into bytes: numbers, vectors, enums, texts, lists, variants, and structs that name their members once for both directions:
///
/// void fields(this auto& self, auto& archive) { archive(self.pos, atMost(self.kind, Kind::ROBE), atMost(self.name, 20)); }
class Writer final {
  public:
    template <typename... Ts>
    void operator()(const Ts&... values) {
        (write(values), ...);
    }
    [[nodiscard]] const Bytes& bytes() const { return bytes_; }
    [[nodiscard]] Bytes take() { return std::exchange(bytes_, {}); }

  private:
    template <typename T, typename Most>
    void write(const AtMost<T, Most>& limited) {
        if constexpr (requires { limited.value.size(); }) {
            MLE_ASSERT(std::cmp_less_equal(limited.value.size(), limited.most), "{} are too many, nobody will read them", limited.value.size());
        } else {
            MLE_ASSERT(limited.value <= as<T>(limited.most), "nobody will read a value above the largest one");
        }
        write(limited.value);
    }
    template <typename... Ts>
    void write(const std::variant<Ts...>& value) {
        write(as<u8>(value.index()));
        std::visit([&](const auto& v) { this->write(v); }, value);
    }
    template <typename T>
    void write(const T& value) {
        if constexpr (requires { value.fields(*this); }) {
            value.fields(*this);
        } else if constexpr (requires { value.begin(); }) {
            write(as<u32>(value.size()));
            for (const auto& element : value) {
                write(element);
            }
        } else {
            static_assert(detail::IsNumbers<T>::value, "it needs fields()");
            static_assert(std::endian::native == std::endian::little);
            const auto* const begin = rAs<const u8*>(&value);
            bytes_.insert(bytes_.end(), begin, begin + sizeof(T));
        }
    }

    Bytes bytes_;
};

/// The way back. Bytes from anywhere are fine: done() says whether they were right, and a wrong size never takes more memory than they do.
/// A number that is none, or infinite, is a mistake too. After the first one everything is 0 or empty.
class Reader final {
  public:
    explicit Reader(std::span<const u8> bytes) :
        rest_(bytes) {}

    template <typename... Ts>
    void operator()(Ts&&... values) {  // NOLINT(cppcoreguidelines-missing-std-forward): also for what atMost() returns
        (read(values), ...);
    }
    /// Until now there was something for every value.
    [[nodiscard]] bool ok() const { return !failed_; }
    /// And nothing is left.
    [[nodiscard]] bool done() const { return !failed_ && rest_.empty(); }
    [[nodiscard]] std::span<const u8> rest() const { return rest_; }

  private:
    template <typename T, typename Most>
    void read(AtMost<T, Most>& limited) {
        if constexpr (requires { limited.value.size(); }) {
            readList(limited.value, as<u32>(limited.most));
        } else {
            read(limited.value);
            if (limited.value > as<T>(limited.most) || limited.value < T{}) {
                failed_ = true;
                limited.value = {};
            }
        }
    }
    template <typename... Ts>
    void read(std::variant<Ts...>& value) {
        u8 index = 0;
        read(index);
        u8 i = 0;
        const bool known = ((i++ == index && (read(value.template emplace<Ts>()), true)) || ...);
        failed_ = failed_ || !known;
    }
    template <typename T>
    void read(T& value) {
        if constexpr (requires { value.fields(*this); }) {
            value.fields(*this);
        } else if constexpr (requires { value.begin(); }) {
            readList(value, max<u32>());
        } else if constexpr (std::is_same_v<T, bool>) {
            u8 number = 0;
            read(number);
            failed_ = failed_ || number > 1;
            value = number == 1;
        } else {
            static_assert(detail::IsNumbers<T>::value, "it needs fields()");
            failed_ = failed_ || rest_.size() < sizeof(T);
            if (!failed_) {
                std::memcpy(&value, rest_.data(), sizeof(T));
                rest_ = rest_.subspan(sizeof(T));
                failed_ = !isFinite(value);
            }
            if (failed_) {
                value = {};
            }
        }
    }
    template <typename T>
    void readList(T& value, u32 most) {
        u32 size = 0;
        read(size);
        value.clear();
        failed_ = failed_ || size > most;
        for (; size > 0 && !failed_; --size) {
            value.push_back({});
            read(value.back());
        }
        if (failed_) {
            value.clear();
        }
    }

    template <typename T>
    [[nodiscard]] static bool isFinite(const T& value) {
        if constexpr (std::is_floating_point_v<T>) {
            return std::isfinite(value);
        } else if constexpr (requires { value[0]; }) {
            for (glm::length_t i = 0; i < value.length(); ++i) {
                if (!isFinite(value[i])) {
                    return false;
                }
            }
        }
        return true;
    }

    std::span<const u8> rest_;
    bool failed_ = false;
};

/// All of it, for a message or a file.
template <typename T>
[[nodiscard]] Bytes toBytes(const T& value) {
    Writer writer;
    writer(value);
    return writer.take();
}
/// Nothing when these are not exactly the bytes of such a value.
template <typename T>
[[nodiscard]] std::optional<T> fromBytes(std::span<const u8> bytes) {
    std::optional<T> ret{std::in_place};
    Reader reader{bytes};
    reader(*ret);
    if (!reader.done()) {
        ret.reset();
    }
    return ret;
}
}  // namespace mle

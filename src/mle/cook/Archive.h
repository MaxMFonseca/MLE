#pragma once

#include <cstring>
#include <span>
#include <type_traits>
#include <variant>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::cook {
/// Turns values into bytes: numbers, vectors, enums, texts, lists, variants, and structs that name their members once for both directions:
///
/// void fields(this auto& self, auto& archive) { archive(self.name, self.joints); }
class Writer final {
  public:
    template <typename... Ts>
    void operator()(const Ts&... values) {
        (write(values), ...);
    }
    [[nodiscard]] const Bytes& bytes() const { return bytes_; }

  private:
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
            static_assert(std::is_trivially_copyable_v<T>);
            const auto* const begin = rAs<const u8*>(&value);
            bytes_.insert(bytes_.end(), begin, begin + sizeof(T));
        }
    }

    Bytes bytes_;
};

/// The way back. Bytes from anywhere are fine: done() says whether they were right, and a wrong size never takes more memory than they do.
class Reader final {
  public:
    explicit Reader(std::span<const u8> bytes) :
        rest_(bytes) {}

    template <typename... Ts>
    void operator()(Ts&... values) {
        (read(values), ...);
    }
    /// There was something for every value, and nothing is left.
    [[nodiscard]] bool done() const { return !failed_ && rest_.empty(); }

  private:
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
            u32 size = 0;
            read(size);
            value.clear();
            for (; size > 0 && !failed_; --size) {
                value.push_back({});
                read(value.back());
            }
        } else if constexpr (std::is_same_v<T, bool>) {
            u8 number = 0;
            read(number);
            value = number != 0;
        } else {
            static_assert(std::is_trivially_copyable_v<T>);
            if (rest_.size() < sizeof(T)) {
                failed_ = true;
                return;
            }
            std::memcpy(&value, rest_.data(), sizeof(T));
            rest_ = rest_.subspan(sizeof(T));
        }
    }

    std::span<const u8> rest_;
    bool failed_ = false;
};
}  // namespace mle::cook

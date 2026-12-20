#pragma once

#include <string>
#include <type_traits>

#include "mle/utils/Enum.h"

namespace mle {
/// A set of flags that cannot be mixed up with numbers or with other flags.
///
/// MLE_FLAGS_BEGIN(KeyMod, u8)
/// MLE_FLAG(KeyMod, SHIFT)
/// MLE_FLAG(KeyMod, CTRL)
/// MLE_FLAGS_END(KeyMod);
///
/// KeyModFlags mods = KeyModFlagBits::SHIFT | KeyModFlagBits::CTRL;
/// if (mods.have(KeyModFlagBits::SHIFT)) { ... }
template <typename BitType>
class Flags final {
  public:
    using MaskType = std::underlying_type_t<BitType>;

    constexpr Flags() = default;
    // Implicit on purpose, so a single flag can be passed as a set.
    constexpr Flags(BitType bit) :  // NOLINT(google-explicit-constructor)
        mask_(as<MaskType>(bit)) {}
    constexpr explicit Flags(MaskType mask) :
        mask_(mask) {}

    [[nodiscard]] constexpr MaskType get() const { return mask_; }
    [[nodiscard]] constexpr bool none() const { return mask_ == 0; }
    [[nodiscard]] constexpr bool have(BitType bit) const { return any(bit); }
    /// At least one of them.
    [[nodiscard]] constexpr bool any(Flags flags) const { return (mask_ & flags.mask_) != 0; }
    /// Every one of them.
    [[nodiscard]] constexpr bool all(Flags flags) const { return (mask_ & flags.mask_) == flags.mask_; }

    constexpr void set(BitType bit, bool value = true) { mask_ = as<MaskType>(value ? mask_ | mask(bit) : mask_ & ~mask(bit)); }
    constexpr void clear(BitType bit) { set(bit, false); }
    constexpr void clear() { mask_ = 0; }
    constexpr void toggle(BitType bit) { mask_ = as<MaskType>(mask_ ^ mask(bit)); }

    void fields(this auto& self, auto& archive) { archive(self.mask_); }

    constexpr auto operator<=>(const Flags&) const = default;
    constexpr explicit operator bool() const { return mask_ != 0; }

    friend constexpr Flags operator|(Flags a, Flags b) { return Flags{as<MaskType>(a.mask_ | b.mask_)}; }
    friend constexpr Flags operator&(Flags a, Flags b) { return Flags{as<MaskType>(a.mask_ & b.mask_)}; }
    friend constexpr Flags operator^(Flags a, Flags b) { return Flags{as<MaskType>(a.mask_ ^ b.mask_)}; }
    constexpr Flags& operator|=(Flags o) { return *this = *this | o; }
    constexpr Flags& operator&=(Flags o) { return *this = *this & o; }
    constexpr Flags& operator^=(Flags o) { return *this = *this ^ o; }

  private:
    static constexpr MaskType mask(BitType bit) { return as<MaskType>(bit); }

    MaskType mask_{};
};

template <typename BitType>
    requires(IS_FLAG_BITS<BitType>)
constexpr Flags<BitType> operator|(BitType a, BitType b) {
    return Flags{a} | Flags{b};
}
}  // namespace mle

/// Starts an enum class <name>FlagBits. MLE_FLAGS_END adds <name>Flags, a set of them.
#define MLE_FLAGS_BEGIN(name, type)                          \
    static constexpr auto name##_COUNTER_BASE = __COUNTER__; \
    enum class name##FlagBits : type {
#define MLE_FLAG(name, flag_name) flag_name = mle::bit<mle::u64>(__COUNTER__ - name##_COUNTER_BASE - 1),
#define MLE_FLAGS_END(name)                         \
    }                                               \
    ;                                               \
    using name##Flags = mle::Flags<name##FlagBits>; \
    void isFlagBits(name##FlagBits)

namespace fmt {
/// "SHIFT | CTRL", or "0" when nothing is set.
template <typename BitType>
struct formatter<mle::Flags<BitType>> : formatter<std::string_view> {
    template <typename FormatContext>
    auto format(mle::Flags<BitType> flags, FormatContext& ctx) const {
        std::string text;
        for (mle::usize i = 0; i < mle::detail::ENUM_NAMES<BitType>.size(); ++i) {
            const auto bit = mle::detail::enumValueAt<BitType>(i);
            if (flags.have(bit)) {
                text += text.empty() ? "" : " | ";
                text += mle::enumName(bit);
            }
        }
        return formatter<std::string_view>::format(text.empty() ? "0" : text, ctx);
    }
};
}  // namespace fmt

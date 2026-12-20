#include "Binding.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <ranges>

#include "mle/utils/Enum.h"
#include "mle/utils/String.h"

namespace mle::input {
namespace {
bool isTrigger(Source source) {
    return source == Source::PAD_LT || source == Source::PAD_RT;
}

/// How many numbers it tells. A trigger has one, and is a button too.
usize axesOf(Source source) {
    const bool two = source == Source::MOUSE || source == Source::PAD_LSTICK || source == Source::PAD_RSTICK;
    return two ? 2 : source == Source::WHEEL || source == Source::WHEEL_X || isTrigger(source) ? 1 : 0;
}

bool fits(std::span<const Source> sources, ActionType type) {
    if (type != ActionType::BUTTON && sources.size() == 1) {
        return axesOf(sources[0]) == as<usize>(type);
    }
    constexpr std::array BUTTONS = {1U, 2U, 4U};
    return sources.size() == BUTTONS.at(as<usize>(type)) && std::ranges::all_of(sources, [type](Source source) {
               const bool is_button = source != Source::NONE && (axesOf(source) == 0 || isTrigger(source));
               const bool can_be_held = whole(source) != Source::WHEEL && whole(source) != Source::WHEEL_X;
               return is_button && (can_be_held || type == ActionType::BUTTON);
           });
}

std::string unknown(std::string_view name) {
    if (enumFrom<KeyModFlagBits>(name)) {
        return fmt::format("\"{0}\" is two keys, left_{0} and right_{0}", name);
    }
    const auto all = names();
    const auto match = closestMatch(name, all);
    return fmt::format("there is no key or button \"{}\"{}", name, match.empty() ? "" : fmt::format(", did you mean \"{}\"?", match));
}

std::expected<Binding, std::string> parseBinding(std::string_view text, ActionType type) {
    Binding ret;
    if (text == "none") {
        return ret;
    }
    auto parts = split(text, '+');
    for (const auto part : parts | std::views::take(parts.size() - 1)) {
        const auto mod = enumFrom<KeyModFlagBits>(trim(part));
        if (!mod) {
            return std::unexpected(fmt::format("only shift, ctrl, alt and super can be in front of a +, not \"{}\"", trim(part)));
        }
        ret.mods.set(*mod);
    }

    std::vector<Source> sources;
    for (const auto name : split(parts.back(), ' ', false)) {
        const auto source = sourceFrom(name);
        if (!source) {
            return std::unexpected(unknown(name));
        }
        sources.push_back(*source);
    }
    if (!fits(sources, type)) {
        constexpr std::array EXPECTED = {"one key or button", "two keys for minus and plus, a trigger or the wheel",
                                         "four keys for up, left, down and right, a stick or the mouse"};
        return std::unexpected(fmt::format("expected {}, got \"{}\"", EXPECTED.at(as<usize>(type)), text));
    }
    std::ranges::copy(sources, ret.sources.begin());
    return ret;
}

/// Ctrl+W A S D, with names or labels
template <typename Fn>
std::string join(const Binding& binding, const Fn& textOf) {
    std::string ret;
    for (const auto mod : {KeyModFlagBits::CTRL, KeyModFlagBits::ALT, KeyModFlagBits::SHIFT, KeyModFlagBits::SUPER}) {
        const auto name = enumName(mod);
        ret += binding.mods.have(mod) ? fmt::format("{}{}+", name[0], toLower(name.substr(1))) : "";
    }
    const auto end = std::ranges::find(binding.sources, Source::NONE);
    return ret + fmt::format("{}", fmt::join(std::ranges::subrange(binding.sources.begin(), end) | std::views::transform(textOf), " "));
}
}  // namespace

bool Binding::uses(Source source) const {
    return std::ranges::any_of(sources, [source](Source s) { return s != Source::NONE && (s == source || whole(s) == source || s == whole(source)); });
}

std::expected<std::vector<Binding>, std::string> parseBindings(std::string_view text, ActionType type) {
    std::vector<Binding> ret;
    const auto lower = toLower(text);
    for (const auto part : split(lower, ',')) {
        const auto binding_r = parseBinding(trim(part), type);
        if (!binding_r.has_value()) {
            return std::unexpected(binding_r.error());
        }
        ret.push_back(*binding_r);
    }
    while (ret.size() > 1 && ret.back().empty()) {
        ret.pop_back();
    }
    return ret;
}

std::string toString(std::span<const Binding> bindings) {
    const auto text_of = [](const Binding& b) { return b.empty() ? "none" : toLower(join(b, name)); };
    return fmt::format("{}", fmt::join(bindings | std::views::transform(text_of), ", "));
}

std::string label(const Binding& binding, SDL_GamepadType pad) {
    return join(binding, [pad](Source source) { return label(source, pad); });
}
}  // namespace mle::input

#pragma once

#include <concepts>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Fn.h"
#include "mle/core/Assert.h"

namespace mle::lua {
class TableReader;

namespace detail {
template <typename T>
concept Readable = requires(T& v, TableReader& r) { v.read(r); };

template <typename T>
constexpr bool IS_MAP = false;
template <typename T, typename Compare>
constexpr bool IS_MAP<std::map<std::string, T, Compare>> = true;
}  // namespace detail

/// What a value has to be. In a vector or a list this goes for all of them.
struct Limits {
    f64 min = -std::numeric_limits<f64>::infinity();
    f64 max = std::numeric_limits<f64>::infinity();
    /// The name of something else in the data: {.kind = "skill"} finds "fireball" when there is a Data.skill.fireball. Only while all data is read,
    /// because it looks into the table that lua::read() has got.
    const char* kind = nullptr;

    bool operator==(const Limits&) const = default;
};

/// Moves a Lua table into a C++ struct. It goes on after a mistake, so all mistakes of a file show up at once, each with its line:
///
/// weapons/bow.lua:12: weapon.bow.attacks[2].damage: expected a number, got "big"
///
/// When a mod or a patch has written a wrong value, its file does not count any more, and everything is as if it was not there. In the other
/// files, a wrong value counts as if nobody had written it: opt() keeps the default, a list or a map goes without this one, and only a
/// struct whose req() finds nothing cannot be used.
///
/// struct Weapon {
///     std::string name;
///     f32 damage = 10.0F;
///     Element element = Element::PHYSICAL;  // Any enum, by name
///     std::vector<Attack> attacks;          // A struct with its own read()
///
///     void read(lua::TableReader& r) {
///         r.req("name", name);
///         r.opt("damage", damage, {.min = 0});
///         r.opt("element", element);
///         r.opt("attacks", attacks);
///     }
/// };
/// const auto bow_r = lua::read<Weapon>(table, "bow");
///
/// It can read everything that lua::to() can, structs with read(), and lists, optionals and std::map<std::string, T> of these. So one struct
/// with a map for each kind of thing reads all data of a game: r.opt("weapon", weapons); Structs have to be copyable.
///
/// A key can be a position too: { "w, up", repeats = true } has "[1]" and "repeats".
class TableReader final {
  public:
    MLE_NO_COPY_MOVE(TableReader)

    /// For lua::read(), where `name` is what messages call the table. Without read(), nobody hears about mistakes.
    TableReader(const sol::object& table, std::string name);
    ~TableReader() = default;

    /// This key has to be there. "[1]" is the first value of a list.
    template <typename T>
    void req(std::string_view key, T& out, const Limits& limits = {}) {
        const auto v = get(key);
        if (!v.valid()) {
            report({.parent = &place_, .key = key}, "this key has to be there");
            usable_ = false;
        } else if (!readValue({.parent = &place_, .key = key}, v, out, limits)) {
            usable_ = false;
        }
    }
    /// `out` keeps its value when the key is not there, or when something is wrong with it.
    template <typename T>
    void opt(std::string_view key, T& out, const Limits& limits = {}) {
        if (const auto v = get(key); v.valid()) {
            readValue({.parent = &place_, .key = key}, v, out, limits);
        }
    }

    [[nodiscard]] bool has(std::string_view key) { return get(key).valid(); }

    /// For rules that only you know: r.fail("max", "has to be larger than min"). Then the struct cannot be used.
    void fail(std::string_view key, std::string_view text) {
        known_keys_.emplace_back(key);
        report({.parent = &place_, .key = key}, text).is_rule = true;
        usable_ = false;
    }

    /// The keys that nobody has asked for yet, for names that only the file knows: for (const auto& key : r.otherKeys()) r.req(key, buses[key]);
    [[nodiscard]] std::vector<std::string> otherKeys() const;
    /// Otherwise each of them is reported as a typo in the end.
    void allowOtherKeys() { other_keys_allowed_ = true; }

    /// Reads all of the table. Without a value, something that has to be there is not, and everything is logged.
    template <typename T>
    std::optional<T> read() {
        return read([] { return T{}; });
    }
    /// The same, but keys that are not there keep the values of what make() returns.
    template <typename F>
    auto read(const F& make) -> std::optional<decltype(make())> {
        while (true) {  // Each time without the files that had a mistake the time before
            auto ret = make();
            const bool ok = readValue(place_, value_, ret, {});
            if (!finish()) {
                return ok ? std::optional{std::move(ret)} : std::nullopt;
            }
        }
    }

  private:
    /// One step on the way to a value. They only become a text when there is something to say.
    struct Place {
        const Place* parent = nullptr;
        std::string_view key{};
        usize index = 0;  // In a list, from 1
    };

    struct Mistake {
        std::string path;  // "weapon.bow.attacks[2].damage"
        std::string text;
        std::string file{};        // The one that has written the value
        std::string thing{};       // "skill.fireball", when this one is not there
        bool is_rule = false;      // Any value of the table may be the reason.
        bool is_harmless = false;  // Only something that nobody reads
    };

    /// Where a value was made: in the module that has returned the innermost table around it.
    struct Origin {
        std::string module{};  // Empty when a script has made the table, maybe to call a function with it
        std::string path{};    // In the table of this module
        std::string table{};   // The same without the last name
    };

    TableReader(TableReader& parent, const Place& place, sol::table table);

    /// True when the table was made again without the files that have mistakes, so it has to be read again. In the end, everything is logged.
    bool finish();
    void findFiles(std::vector<Mistake>& mistakes) const;
    [[nodiscard]] Origin originOf(std::string_view path) const;

    /// Also looks at the tables behind __index, the ones this one inherits from. No Lua code runs.
    sol::object get(std::string_view key);
    void checkOtherKeys();
    /// Whether a table contains itself, or whether so many are inside of each other that reading them would need too much stack.
    [[nodiscard]] bool isEndless(const sol::table& table) const;

    [[nodiscard]] static std::string pathOf(const Place& place);
    Mistake& report(const Place& place, std::string_view text);
    bool checkKind(const Place& place, const std::string& name, const char* kind);

    /// False when the value cannot be used. Then `out` has not changed.
    template <typename T>
    bool readValue(const Place& place, const sol::object& v, T& out, const Limits& limits) {
        if constexpr (detail::Readable<T>) {
            const auto table_r = to<sol::table>(v);
            if (!table_r || isEndless(*table_r)) {
                report(place, table_r ? "this table contains itself, or there are too many tables inside of each other" : table_r.error());
                return false;
            }
            T value = out;  // With its defaults
            TableReader reader{*this, place, *table_r};
            value.read(reader);
            reader.checkOtherKeys();
            if (reader.usable_) {
                out = std::move(value);
            }
            return reader.usable_;
        } else if constexpr (detail::IS_OPTIONAL<T>) {
            typename T::value_type inner{};
            const bool ok = readValue(place, v, inner, limits);
            if (ok) {
                out = std::move(inner);
            }
            return ok;
        } else if constexpr (detail::IS_LIST<T>) {
            return readList(place, v, out, limits);
        } else if constexpr (detail::IS_MAP<T>) {
            return readMap(place, v, out, limits);
        } else {
            auto value_r = to<T>(v);
            if (!value_r) {
                report(place, value_r.error());
            }
            const bool ok = value_r && checkLimits(place, *value_r, limits);
            if (ok) {
                out = std::move(*value_r);
            }
            return ok;
        }
    }

    /// Without the elements that cannot be used
    template <typename T>
    bool readList(const Place& place, const sol::object& v, std::vector<T>& out, const Limits& limits) {
        const auto size_r = detail::toListSize(v);
        if (!size_r) {
            report(place, size_r.error());
            return false;
        }
        out.clear();
        const auto list = v.as<sol::table>();
        for (usize i = 1; i <= *size_r; ++i) {
            if (T element{}; readValue({.parent = &place, .index = i}, list.raw_get<sol::object>(i), element, limits)) {
                out.push_back(std::move(element));
            }
        }
        return true;
    }

    /// Without the entries that cannot be used
    template <typename T, typename Compare>
    bool readMap(const Place& place, const sol::object& v, std::map<std::string, T, Compare>& out, const Limits& limits) {
        const auto table_r = to<sol::table>(v);
        if (!table_r) {
            report(place, table_r.error());
            return false;
        }
        out.clear();
        std::vector<std::pair<sol::object, sol::object>> entries;  // read() may call a script, and that one may change the table.
        for (const auto& [key, value] : *table_r) {
            entries.emplace_back(key, value);
        }
        for (const auto& [key, value] : entries) {
            const auto name_r = to<std::string>(key);
            if (!name_r) {
                report({.parent = &place, .key = fmt::format("[{}]", describe(key))}, fmt::format("only names can be keys here, not {}", describe(key)));
            } else if (T element{}; readValue({.parent = &place, .key = *name_r}, value, element, limits)) {
                out.emplace(*name_r, std::move(element));
            }
        }
        return true;
    }

    template <typename T>
    bool checkLimits(const Place& place, const T& v, const Limits& limits) {
        if constexpr (detail::VEC_SIZE<T> != 0) {
            bool ok = true;
            for (glm::length_t i = 0; i < T::length(); ++i) {
                ok = ok && checkLimits(place, v[i], limits);
            }
            return ok;
        } else if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) {
            using N = std::conditional_t<std::is_same_v<T, f32>, f32, f64>;  // 0.8F is a bit more than 0.8, and a file can only mean this one.
            const bool ok = as<N>(v) >= as<N>(limits.min) && as<N>(v) <= as<N>(limits.max);
            if (!ok) {
                reportLimits(place, fmt::format("{}", v), limits);
            }
            return ok;
        } else if constexpr (std::is_same_v<T, std::string>) {
            return limits.kind == nullptr || checkKind(place, v, limits.kind);
        } else {
            MLE_ASSERT(limits == Limits{}, "Limits are only for numbers and names");
            return true;
        }
    }
    void reportLimits(const Place& place, std::string_view got, const Limits& limits);

  private:
    TableReader* root_;                    // Collects the mistakes.
    const TableReader* parent_ = nullptr;  // For the table around this one
    usize depth_ = 0;
    Place place_{};
    sol::table table_;  // Empty when it was not a table. Then every key counts as missing, but nobody talks about it.
    std::vector<std::string> known_keys_;
    bool other_keys_allowed_ = false;
    bool usable_ = true;

    // Only the root has these.
    sol::object value_;
    std::string name_;
    std::string module_;
    std::vector<Mistake> mistakes_;
    std::vector<Mistake> found_;                // The mistakes of these files:
    std::set<std::string> wrong_;               // The ones that were left out in the last round
    std::vector<std::set<std::string>> maybe_;  // And in the rounds before that. Maybe they have only calculated with a value of the wrong ones.
};

/// Reads a table into a struct with read(), or into a map of these. Everything that is wrong is logged already. LUA_ERROR only when the result
/// cannot be used, because it is no table or a req() has found nothing.
///
/// if (const auto table_r = Client::i().lua().require("data")) {
///     data_ = lua::read<GameData>(*table_r).value_or(GameData{});
/// }
template <typename T>
[[nodiscard]] Expected<T> read(const sol::object& table, const std::string& name = {}) {
    auto ret = TableReader{table, name}.read<T>();
    return ret ? Expected<T>{std::move(*ret)} : std::unexpected(Result::LUA_ERROR);
}
}  // namespace mle::lua

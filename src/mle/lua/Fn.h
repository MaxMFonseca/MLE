#pragma once

#include <concepts>
#include <string>
#include <type_traits>
#include <utility>

#include "Convert.h"
#include "Lua.h"

namespace mle::lua {
namespace detail {
class BatchMemory;
}

/// A Lua function that C++ keeps and calls. When it fails, that is logged with file, line and stack, and the game goes on.
///
/// const lua::Fn on_hit{table.raw_get<sol::object>("on_hit")};
/// const auto damage_r = on_hit.call<f32>(enemy, 5);  // Expected<f32>
class Fn final {
  public:
    Fn() = default;
    /// Stays empty when the value is not a function.
    template <std::convertible_to<sol::object> V>
        requires(!std::same_as<std::remove_cvref_t<V>, Fn>)
    explicit Fn(V&& value) {
        set(std::forward<V>(value));
    }

    [[nodiscard]] explicit operator bool() const { return fn_.valid(); }

    /// Without R nobody cares what the function returns. An empty function gives NOT_FOUND and no message.
    template <typename R = void, typename... Args>
    Expected<R> call(Args&&... args) const {  // NOLINT(modernize-use-nodiscard) Its mistakes are in the log already.
        static_assert(!(std::is_enum_v<std::remove_cvref_t<Args>> || ...), "Lua knows enums by their names: toLower(enumName(e))");
        if (!fn_.valid()) {
            return std::unexpected(Result::NOT_FOUND);
        }
        const Fn self = *this;  // The function may end the life of this object, like a button that closes its menu.
        const auto result = self.fn_(std::forward<Args>(args)...);
        if (!result.valid()) {
            self.reportError(result.template get<sol::error>().what());
            return std::unexpected(Result::LUA_ERROR);
        }
        if constexpr (std::is_void_v<R>) {
            return {};
        } else {
            auto value_r = to<R>(result.return_count() > 0 ? result.template get<sol::object>() : sol::object{});
            if (!value_r) {
                self.reportError("this function returns the wrong value: " + value_r.error());
                return std::unexpected(Result::LUA_ERROR);
            }
            return std::move(*value_r);
        }
    }

    /// nil when it is empty.
    [[nodiscard]] sol::object value() const { return fn_; }

    /// Where it starts, like "ui/Menu.lua:12".
    [[nodiscard]] std::string where() const;

  private:
    friend class detail::BatchMemory;

    void set(const sol::object& value);
    void reportError(const std::string& message) const;

  private:
    sol::main_protected_function fn_;
};

// NOLINTBEGIN(readability-identifier-naming) sol2 looks for these names, so a function that scripts call can have a lua::Fn as an argument.
template <typename Handler>
bool sol_lua_check(sol::types<Fn> /*type*/, lua_State* L, int index, Handler&& handler, sol::stack::record& tracking) {
    tracking.use(1);
    const bool ok = lua_type(L, index) == LUA_TFUNCTION;
    if (!ok) {
        std::forward<Handler>(handler)(L, index, sol::type::function, sol::type_of(L, index), "");
    }
    return ok;
}
inline Fn sol_lua_get(sol::types<Fn> /*type*/, lua_State* L, int index, sol::stack::record& tracking) {
    tracking.use(1);
    return Fn{sol::object{L, index}};
}
// NOLINTEND(readability-identifier-naming)
}  // namespace mle::lua

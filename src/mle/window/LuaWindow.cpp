#include "LuaWindow.h"

#include <spdlog/fmt/fmt.h>

#include <sol/sol.hpp>
#include <string>
#include <string_view>
#include <variant>

#include "Window.h"
#include "mle/core/Result.h"
#include "mle/lua/Lua.h"
#include "mle/utils/Types.h"

namespace mle::window {
void addToLua(Lua& lua, sol::table& to) {
    auto table = lua.createTable();
    table["try"] = [](std::string_view name, const std::variant<bool, f64, std::string>& value) {
        const auto text = std::visit([](const auto& v) { return fmt::format("{}", v); }, value);
        return Window::running() && Window::i().tryOut(name, text) == Result::OK;
    };
    table["keep_size"] = [] {
        if (Window::running()) {
            Window::i().keep();
        }
    };
    table["undo_size"] = [] {
        if (Window::running()) {
            Window::i().undo();
        }
    };
    to["window"] = table;
}
}  // namespace mle::window

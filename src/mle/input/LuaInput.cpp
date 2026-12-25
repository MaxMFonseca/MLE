#include "LuaInput.h"

#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

#include "Input.h"
#include "mle/lua/Fn.h"

namespace mle::input {
void addToLua(Lua& lua, sol::table& to) {
    auto table = lua.createTable();
    table["pressed"] = [](std::string_view action) { return Input::i().action(action).pressed(); };
    table["is_down"] = [](std::string_view action) { return Input::i().action(action).down; };
    table["value"] = [](std::string_view name) -> std::variant<f32, vec2f> {
        const Action& action = Input::i().action(name);
        return action.type == ActionType::AXIS2 ? std::variant<f32, vec2f>{action.axis} : action.value;
    };
    table["cursor"] = [] { return Input::i().cursor().pos; };

    table["label"] = [](std::string_view action) { return Input::i().label(action); };
    table["source"] = [](std::string_view action) { return name(Input::i().source(action)); };
    table["pad_kind"] = [] { return Input::i().padKind(); };
    table["labels"] = [&lua](std::string_view action) { return lua.createList(Input::i().labels(action)); };
    table["labels_version"] = [] { return Input::i().labelsVersion(); };
    table["uses_gamepad"] = [] { return Input::i().usesGamepad(); };

    table["actions"] = [&lua](std::string_view context) { return lua.createList(Input::i().actions(context)); };
    table["bindings"] = [&lua](std::string_view action) { return lua.createList(Input::i().bindings(action)); };
    table["conflicts"] = [&lua](std::string_view action) { return lua.createList(Input::i().conflicts(action)); };
    table["rebind"] = sol::overload([](std::string_view action, std::string_view binding) { return Input::i().rebind(action, binding) == Result::OK; },
                                    [](std::string_view action, usize slot, std::string_view binding) {
                                        return Input::i().rebind(action, slot - 1, binding) == Result::OK;  // Lists start with 1 in Lua.
                                    });
    table["reset"] = [](std::string_view action) { return Input::i().reset(action) == Result::OK; };
    table["capture"] = [](const sol::protected_function& callback) {
        const auto call = [fn = lua::Fn{callback}](std::optional<std::string> binding) { std::ignore = fn.call(std::move(binding)); };
        Input::i().capture(callback.valid() ? Input::CaptureFn{call} : nullptr);
    };
    to["input"] = table;
}
}  // namespace mle::input

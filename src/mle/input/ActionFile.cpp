#include "ActionFile.h"

#include <algorithm>
#include <expected>
#include <utility>

#include "mle/lua/TableReader.h"
#include "mle/utils/String.h"

namespace mle::input {
namespace {
/// The text with the keys. As a type of its own, so that a mistake in it has the line of the text.
template <ActionType TYPE>
struct Keys {
    std::vector<Binding> bindings{};

    static std::expected<Keys, std::string> fromLua(const sol::object& v) {
        auto bindings_r = lua::to<std::string>(v).and_then([](const std::string& text) { return parseBindings(text, TYPE); });
        return bindings_r ? std::expected<Keys, std::string>{Keys{std::move(*bindings_r)}} : std::unexpected(bindings_r.error());
    }
};

/// Reads any value as a mistake.
struct WrongName {
    static std::expected<WrongName, std::string> fromLua(const sol::object& /*v*/) { return std::unexpected("a name has only letters, digits and _"); }
};

/// The names in a table become a part of the name of a CVar. Everything else in it is a mistake.
std::vector<std::string> namesIn(lua::TableReader& r) {
    auto names = r.otherKeys();
    std::erase_if(names, [&r](const std::string& name) {
        if (isName(name)) {
            return false;
        }
        if (!name.starts_with('[')) {  // The reader itself has a message for { "space" }: nothing reads [1].
            WrongName wrong;
            r.opt(name, wrong);
        }
        return true;
    });
    return names;
}

// In all of these, a mistake leaves the rest as it is, and an action with a mistake is there without keys.

struct ActionTable {
    Definition action;

    void read(lua::TableReader& r) {
        if (r.has("axis2")) {
            readKeys<ActionType::AXIS2>(r, "axis2");
        } else if (r.has("axis")) {
            readKeys<ActionType::AXIS>(r, "axis");
        } else {
            readKeys<ActionType::BUTTON>(r, "[1]");
        }
        if (action.type == ActionType::BUTTON) {
            r.opt("repeats", action.repeats);
        } else {
            r.opt("deadzone", action.deadzone, {.min = 0, .max = 0.9});
        }
    }

    template <ActionType TYPE>
    void readKeys(lua::TableReader& r, std::string_view key) {
        Keys<TYPE> keys;
        if constexpr (TYPE == ActionType::BUTTON) {
            r.req(key, keys);
        } else {
            r.opt(key, keys);  // It is there. With a mistake in it, the action stays an axis, and what the player has chosen still fits.
        }
        action.type = TYPE;
        action.bindings = std::move(keys.bindings);
    }
};

struct ContextTable {
    std::map<std::string, Definition> actions;

    void read(lua::TableReader& r) {
        for (const auto& name : namesIn(r)) {
            auto& action = actions[name];
            sol::object value;
            r.opt(name, value);
            if (lua::typeOf(value) == sol::type::table) {
                ActionTable table;
                r.opt(name, table);
                action = std::move(table.action);
            } else {
                Keys<ActionType::BUTTON> keys;
                r.opt(name, keys);
                action.bindings = std::move(keys.bindings);
            }
        }
    }
};

struct FileTable {
    std::map<std::string, ContextTable> contexts;

    void read(lua::TableReader& r) {
        for (const auto& name : namesIn(r)) {
            r.opt(name, contexts[name]);
        }
    }
};
}  // namespace

Result readActions(Lua& lua, const std::string& module, Definitions& out) {
    const auto file_r = lua.require(module);
    if (!file_r) {
        return file_r.error();
    }
    if (const auto table_r = lua::to<sol::table>(*file_r); !table_r) {
        const auto changes = lua.history(module, {""})[""];  // Maybe it was a patch.
        lua.reportError(fmt::format("{}: {}", changes.empty() ? module + ".lua" : changes.back().file, table_r.error()));
        lua.markFailed(module);
        return Result::LUA_ERROR;
    }
    auto table_r = lua::read<FileTable>(*file_r);
    if (!table_r) {
        return table_r.error();
    }
    for (auto& [context, table] : table_r->contexts) {
        for (auto& [name, action] : table.actions) {
            action.module = module;
            const auto [it, is_new] = out.try_emplace(fmt::format("{}.{}", context, name), action);
            if (!is_new && !action.bindings.empty()) {
                action.module = it->second.module;
                it->second = std::move(action);
            }
        }
    }
    return Result::OK;
}
}  // namespace mle::input

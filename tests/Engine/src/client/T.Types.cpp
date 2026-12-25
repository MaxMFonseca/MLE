#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>

#include "TestUtils.h"
#include "mle/client/Client.h"
#include "mle/core/Files.h"
#include "mle/lua/Lua.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"

/// mle/types.lua describes for editors what the engine adds to Lua. It has to be the same.

namespace {
/// The names in each table and class, like "Vec2f" or "C.audio"
using Types = std::map<std::string, std::set<std::string>>;

Types readTypes(std::string_view code) {
    Types types;
    std::string name;  // Of the last class
    for (const auto line : split(code, '\n', true)) {
        const auto word_after = [&](std::string_view begin) {
            const auto rest = line.starts_with(begin) ? line.substr(begin.size()) : std::string_view{};
            return std::string{rest.substr(0, rest.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:"))};
        };
        if (const auto type = word_after("---@class "); !type.empty()) {
            name = type;
            types[name];
        } else if (const auto field = word_after("---@field "); !field.empty()) {
            types[name].insert(field);
        } else if (const auto path = word_after(line.starts_with("function ") ? "function " : ""); !path.empty()) {
            // function Vec2f:length() end, C.audio = {} or C.time = 0
            const usize point = path.find_last_of(".:");
            if (point == std::string::npos) {
                types[path];
            } else {
                types[path.substr(0, point)].insert(path.substr(point + 1));
            }
        }
    }
    return types;
}

/// Members of a class. sol2 keeps variables as functions too.
std::set<std::string> membersOf(const sol::table& metatable) {
    std::set<std::string> names;
    for (const auto& [key, value] : metatable) {
        if (key.get_type() == sol::type::string && value.get_type() == sol::type::function && !key.as<std::string>().starts_with("__")) {
            names.insert(key.as<std::string>());
        }
    }
    names.erase("new");
    return names;
}

/// Compares a table of the engine, and the tables in it.
void compare(const std::string& name, const sol::table& table, Types& types) {
    std::set<std::string> members;
    for (const auto& [key, value] : table) {
        const auto member = key.as<std::string>();
        members.insert(member);
        if (value.get_type() == sol::type::table) {
            compare(fmt::format("{}.{}", name, member), value.as<sol::table>(), types);
        }
    }
    EXPECT_EQ(types[name], members) << name;
    types.erase(name);
}

void compareWithEngine(Types types) {
    auto& lua = Client::i().lua();
    // Lua has these itself. We only add to them.
    for (const auto* library : {"string", "table", "math"}) {
        for (const auto& function : types.at(library)) {
            EXPECT_TRUE(lua.run(fmt::format("return {}.{}", library, function))->is<sol::function>()) << library << "." << function;
        }
        types.erase(library);
    }
    types.erase("Colors");  // They have hundreds of names.
    types.erase("Data");    // It is only there while a file is loading.

    // Scripts see an empty table in front of these, so that the UI knows who reads them.
    std::set<std::string> others{"string", "table", "math", "coroutine", "bit", "Colors", "ui", "live"};
    for (const auto& watched : UI::i().core_->watched_) {
        others.insert(watched.name);
        if (std::string_view{watched.name} != "cvars") {
            compare(watched.name, watched.real.as<sol::table>(), types);
        }
    }
    for (const auto& [key, value] : lua.globals_) {
        const auto name = key.as<std::string>();
        if (value.get_type() != sol::type::table || others.contains(name) || name.starts_with("sol.")) {
            continue;
        }
        const auto table = value.as<sol::table>();
        if (!table[sol::metatable_key].valid()) {
            compare(name, table, types);
            continue;
        }
        // The members of a class are in the metatable of its objects.
        std::set<std::string> members;
        for (const auto* arguments : {"()", "(1)", "(1, 1, 1)", "(1, 1, 1, 1)"}) {
            if (const auto object_r = lua.run(name + arguments)) {
                lua_State* const L = object_r->lua_state();
                object_r->push();
                ASSERT_EQ(lua_getmetatable(L, -1), 1) << name;
                members = membersOf(sol::stack::pop<sol::table>(L));
                lua_pop(L, 1);
            }
        }
        lua.clearErrors();
        EXPECT_EQ(types[name], members) << name;
        types.erase(name);
    }
    for (const auto& [name, _] : types) {
        EXPECT_EQ(lua.getGlobal(name).get_type(), sol::type::function) << name << " is only in types.lua";
    }
}

/// While it runs, scripts have everything.
class ComparingLayer final : public client::Layer {
    void init() override {
        const auto code_r = Files::i().readText("mle/types.lua");
        ASSERT_TRUE(code_r.has_value());
        EXPECT_TRUE(Client::i().lua().run(fmt::format("local function never_runs() {}\nend", *code_r)).has_value()) << "It is valid Lua";
        compareWithEngine(readTypes(std::string_view{*code_r}.substr(0, code_r->find("\n--- The UI\n"))));  // It has a test of its own.
        Client::i().requestStop();
    }
};
}  // namespace

TEST(Types, FitTheEngine) {
    Client::i().pushGameLayer(std::make_unique<ComparingLayer>());
    Client::i().run();
}

#include "Lua.h"

#include "mle/core/Assert.h"
#include "mle/core/Consts.h"
#include "mle/core/Logger.h"
#include "mle/core/Paths.h"
#include "mle/math/LuaUTMathTypes.h"
#include "mle/utils/File.h"
#include "mle/utils/LuaUTUtils.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
inline void atLuaPanic(sol::optional<std::string> maybe_msg) {
    MLE_C("Lua panic occurred!");
    if (maybe_msg && !maybe_msg.value().empty()) {
        MLE_C("Lua error: {}", maybe_msg.value());
    } else if (!maybe_msg) {
        MLE_C("Lua provided no error message.");
    }
    MLE_CRASH("Lua panic occurred! aborting application.");
}

Path luaDir() {
    return Paths::i().res() / ResPath::LUA;
}
}  // namespace

void Lua::init() {
    MLE_I("Creating Lua instance");

    sol_.set_panic(sol::c_call<decltype(&atLuaPanic), &atLuaPanic>);

    sol_.open_libraries(sol::lib::base, sol::lib::package, sol::lib::jit, sol::lib::math, sol::lib::string, sol::lib::table);

    if (!sol_["jit"].valid()) {
        MLE_CRASH("Lua JIT is not available!");
    }

    auto package_path = sol_["package"]["path"];
    package_path = package_path.get<std::string>() + ";" + (luaDir() / "?.lua").string();

    MLE_D("{}", sol_["_VERSION"].get<std::string>());
    MLE_D("{}", sol_["jit"]["version"].get<std::string>());
    MLE_D("{}", sol_["package"]["path"].get<std::string>());

    auto utils = require("mle/utils").as<sol::table>();
    utils.set_function("partial_word_match", partialWordMatch);
    setGlobal("Utils", std::move(utils));

    lua::makeUTMathTypes(*this);
    lua::makeUTStopwatch(*this);
    lua::makeUTColor(*this);
}

sol::object Lua::require(const std::string& module_name) {
    MLE_CHECK(!module_name.empty(), "Module name must not be empty");

    MLE_D("Requiring Lua module: {}", module_name);
    auto path = luaDir() / module_name;
    if (!module_name.ends_with(".lua")) {
        path += ".lua";
    }
    return sol_.script_file(path.string());
}

sol::object Lua::requirePath(const std::string& path) {
    MLE_CHECK(!path.empty(), "Path must not be empty");
    MLE_CHECK(path.ends_with(".lua"), "Path must end with .lua");

    MLE_D("Requiring Lua module: {}", path);
    return sol_.script_file(path);
}

Expected<sol::object> Lua::tryRequire(const std::string& module_name) {
    MLE_CHECK(!module_name.empty(), "Module name must not be empty");
    MLE_CHECK(!module_name.ends_with(".lua"), "Module name must not end with .lua");

    MLE_D("Trying to require Lua module: {}", module_name);

    auto path = luaDir() / module_name;
    path += ".lua";
    if (!std::filesystem::exists(path)) {
        MLE_D("Lua module '{}' does not exist at path '{}'", module_name, path);
        return std::unexpected(Result::NOT_FOUND);
    }

    return sol_.script_file(path.string());
};

sol::table Lua::getTable(const std::string& name) {
    return sol_.get<sol::table>(name);
}

sol::table Lua::createTable() {
    return sol_.create_table();
}

sol::table Lua::createTable(const std::string& name) {
    MLE_D("Creating global table: {}", name);
    return sol_.create_named_table(name);
}

sol::table Lua::createTable(const sol::table& table, bool deep) {
    sol::table copy = createTable();

    if (!deep) {
        for (auto& [key, value] : table) {
            copy[key] = value;
        }
        return copy;
    }

    std::vector<std::pair<sol::table, sol::table>> stack;
    stack.emplace_back(table, copy);

    while (!stack.empty()) {
        auto [src, dst] = stack.back();
        stack.pop_back();

        for (auto& [key, value] : src) {
            if (value.get_type() == sol::type::table) {
                sol::table new_table = createTable();
                dst[key] = new_table;
                stack.emplace_back(value.as<sol::table>(), new_table);
            } else {
                dst[key] = value;
            }
        }
    }

    return copy;
}

void Lua::mergeTables(sol::table& dst, const sol::table& src) {  // NOLINT
    for (const auto& [key, val] : src) {
        if (val.get_type() == sol::type::table) {
            auto dst_val = dst[key];
            if (!dst_val.valid() || !dst_val.is<sol::table>()) {
                dst[key] = createTable(val, true);
            } else {
                auto dst_val_table = dst_val.get<sol::table>();
                mergeTables(dst_val_table, val.as<sol::table>());
            }
        } else {
            dst[key] = val;
        }
    }
}

sol::table Lua::mergeTablesNew(const sol::table& a, const sol::table& b) {
    sol::table result = createTable(a, true);
    mergeTables(result, b);
    return result;
}
}  // namespace mle

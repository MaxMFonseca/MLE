#include "LuaCore.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <expected>
#include <initializer_list>
#include <span>
#include <tuple>

#include "Keys.h"
#include "Tree.h"
#include "mle/core/Assert.h"
#include "mle/core/Files.h"
#include "mle/core/Words.h"
#include "mle/lua/Errors.h"
#include "mle/lua/ToString.h"
#include "mle/ui/Core.lua.h"
#include "mle/utils/String.h"

namespace mle::ui {
namespace {
constexpr const char* CHUNK = "=mle/ui/Core.lua";  // Messages skip everything that begins like this.
constexpr usize MAX_TEXT = 200;                    // Of a value in a message
constexpr usize MAX_TOLD = 10'000;                 // Mistakes. When their texts are always others, it is no use to remember all of them.

/// How long the place at the begin of a message is: "ui/hud.lua:12", or 0
usize placeSize(std::string_view message) {
    const usize begin = message.find(':', message.find(Words::LUA));
    const usize end = message.find_first_not_of("0123456789", begin == std::string_view::npos ? begin : begin + 1);
    const bool is_place = end != std::string_view::npos && end > begin + 1 && message.substr(end).starts_with(": ");
    return is_place && message.substr(0, begin).find_first_of("\n\"") == std::string_view::npos ? end : 0;
}

/// The way to an element, without its middle when it is very long
std::string shortened(std::string path) {
    constexpr std::string_view ARROW = " > ";
    if (path.size() > MAX_TEXT) {
        const usize begin = std::min(path.find(ARROW), MAX_TEXT);
        const usize end = path.find(ARROW, path.size() - MAX_TEXT / 2);
        path.replace(begin, std::max(begin, end) - begin, " > ...");
    }
    return path;
}

/// Leaves a function on the stack that makes a table with room for so many values.
void pushNewTable(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "_PRELOAD");
    lua_getfield(L, -1, "table.new");
    lua_call(L, 0, 1);
    lua_remove(L, -2);
}

/// The line of a file, counted from 1
std::string lineOf(std::string_view text, int number) {
    for (; number > 1 && text.contains('\n'); --number) {
        text.remove_prefix(text.find('\n') + 1);
    }
    return std::string{text.substr(0, text.find('\n'))};
}
}  // namespace

LuaCore::LuaCore(CI ci) :
    lua_(ci.lua),
    tree_(ci.tree),
    keys_(ci.keys) {
    lua_State* const L = lua_->state();
    lua_pushcfunction(L, &lua::addTraceback);
    const int handler = lua_gettop(L);
    const bool is_code = luaL_loadbufferx(L, CORE, std::char_traits<char>::length(CORE), CHUNK, "t") == 0;
    MLE_CHECK(is_code, "{}", lua_tostring(L, -1));

    lua_newtable(L);
    for (const auto& [name, function] : std::initializer_list<luaL_Reg>{{"create", &LuaCore::create},
                                                                        {"apply", &LuaCore::apply},
                                                                        {"order", &LuaCore::order},
                                                                        {"remove", &LuaCore::remove},
                                                                        {"raise", &LuaCore::raise},
                                                                        {"report", &LuaCore::report},
                                                                        {"loading", &LuaCore::loading},
                                                                        {"require", &LuaCore::require},
                                                                        {"text", &LuaCore::text},
                                                                        {"add_traceback", &lua::addTraceback}}) {
        lua_pushlightuserdata(L, this);
        lua_pushcclosure(L, function, 1);
        lua_setfield(L, -2, name);
    }
    pushNewTable(L);
    const bool has_run = lua_pcall(L, 2, 4, handler) == 0;
    MLE_CHECK(has_run, "{}", lua_tostring(L, -1));
    lua_->setGlobal("tr", sol::stack::pop<sol::object>(L));
    lua_->setGlobal("live", sol::stack::pop<sol::object>(L));
    lua_->setGlobal("ui", sol::stack::pop<sol::object>(L));
    core_ = sol::stack::pop<sol::table>(L);
    lua_pop(L, 1);
}

LuaCore::~LuaCore() {
    for (const char* name : {"ui", "live", "tr"}) {
        lua_->setGlobal(name, sol::nil);
    }
    for (const auto& watched : watched_) {
        if (watched.real.valid()) {
            lua_->setGlobal(watched.name, watched.real);
        }
    }
}

void LuaCore::set(std::string_view name, lua::Record& record) {
    record.push();
    std::ignore = call("set", name, sol::stack::pop<sol::object>(lua_->state()));
}

void LuaCore::watchGlobals() {
    lua_State* const L = lua_->state();
    for (auto& watched : watched_) {
        lua_pushstring(L, watched.name);
        lua_rawget(L, LUA_GLOBALSINDEX);
        const bool is_new = lua_istable(L, -1) && lua_topointer(L, -1) != watched.seen;
        const auto value = is_new ? sol::object{L, -1} : sol::object{};
        lua_pop(L, 1);
        if (!is_new) {
            continue;
        }
        const auto seen_r = lua::Fn{core_.raw_get<sol::object>("watch")}.call<sol::object>(watched.name, value);
        if (seen_r) {
            watched.real = value;
            watched.seen = seen_r->pointer();
            lua_->setGlobal(watched.name, *seen_r);
        }
    }
}

// What the core calls ---------------------------------------------------------------------------------------------------------------------
// See the beginning of Core.lua.

LuaCore& LuaCore::of(lua_State* L) {
    return *static_cast<LuaCore*>(lua_touserdata(L, lua_upvalueindex(1)));
}

int LuaCore::create(lua_State* L) {
    lua_pushinteger(L, of(L).tree_->create(as<u32>(lua_tointeger(L, 1)), as<u32>(lua_tointeger(L, 2))));
    return 1;
}

int LuaCore::apply(lua_State* L) {
    const LuaCore& self = of(L);
    const auto node = as<u32>(lua_tointeger(L, 1));
    Spec spec = self.keys_->read(2, lua_gettop(L));
    if ((*self.tree_)[node].parent == Tree::ROOT && spec.place.at == At::FLOW) {
        spec.place.at = At::TOP_LEFT;  // Screens lie on each other.
    }
    lua_pushboolean(L, self.tree_->apply(node, std::move(spec)) ? 1 : 0);
    if (self.keys_->problems().empty()) {
        return 1;
    }
    lua_newtable(L);
    int size = 0;
    for (const auto& problem : self.keys_->problems()) {
        lua_pushinteger(L, problem.level);
        lua_rawseti(L, -2, ++size);
        lua::pushText(L, problem.key);
        lua_rawseti(L, -2, ++size);
        lua::pushText(L, problem.text);
        lua_rawseti(L, -2, ++size);
    }
    return 2;
}

int LuaCore::order(lua_State* L) {
    LuaCore& self = of(L);
    self.nodes_.clear();
    for (int i = 1; i <= lua_tointeger(L, 3); ++i) {
        lua_rawgeti(L, 2, i);
        self.nodes_.push_back(as<u32>(lua_tointeger(L, -1)));
        lua_pop(L, 1);
    }
    self.tree_->order(as<u32>(lua_tointeger(L, 1)), self.nodes_);
    return 0;
}

int LuaCore::remove(lua_State* L) {
    of(L).tree_->remove(as<u32>(lua_tointeger(L, 1)));
    return 0;
}

int LuaCore::raise(lua_State* L) {
    of(L).tree_->raise(as<u32>(lua_tointeger(L, 1)));
    return 0;
}

int LuaCore::report(lua_State* L) {
    lua_settop(L, 6);
    LuaCore& self = of(L);
    const auto path = sol::stack::get<std::string>(L, 1);
    const auto text = sol::stack::get<std::string>(L, 2);
    const auto key = lua_isstring(L, 5) != 0 ? sol::stack::get<std::string>(L, 5) : std::string{};
    if (self.told_.size() > MAX_TOLD) {
        self.told_.clear();
    }
    // It can come again in every update, and finding its place takes long.
    if (lua_isnumber(L, 6) != 0 && !self.told_.insert(fmt::format("{} {} {}", lua_tointeger(L, 6), key, text)).second) {
        return 0;
    }
    std::vector<sol::object> functions;
    for (int i = 1; lua_istable(L, 3) && i <= as<int>(lua_objlen(L, 3)); ++i) {
        lua_rawgeti(L, 3, i);
        functions.push_back(sol::stack::pop<sol::object>(L));
    }
    self.tell(path, text, functions, sol::object{L, 4}, key);
    return 0;
}

void LuaCore::tell(const std::string& path, std::string text, const std::vector<sol::object>& functions, const sol::object& table, const std::string& key) {
    std::string place;
    if (const usize size = placeSize(text); size > 0) {  // Lua has said it itself.
        place = text.substr(0, size);
        text.erase(0, size + 2);
    } else if (!functions.empty() && lua::typeOf(table) == sol::type::table && !key.empty()) {
        // "hover.color" is the key color in the table hover.
        auto inner = table.as<sol::table>();
        const auto names = split(key, '.');
        for (const auto name : std::span{names}.first(names.size() - 1)) {
            const auto next = inner.raw_get<sol::object>(name);
            inner = lua::typeOf(next) == sol::type::table ? next.as<sol::table>() : inner;
        }
        place = lua_->whereIs(inner, std::string{names.back()}, functions);
    } else if (!functions.empty()) {
        place = lua::Fn{functions.front()}.where();
    } else if (const auto current = lua::currentPlace(lua_->state()); current.line > 0) {
        place = fmt::format("{}:{}", current.file, current.line);
    }
    if (lua::typeOf(table) != sol::type::table && !key.empty()) {
        text = fmt::format("{}: {}", key, text);  // The function behind this key has failed.
    }
    if (told_.insert(fmt::format("{}: {}", place, text)).second) {  // Ten rows with the same mistake have one.
        lua_->reportError(fmt::format("{}{}{}: {}", place, place.empty() ? "" : ": ", shortened(path), text));
    }
}

int LuaCore::loading(lua_State* L) {
    constexpr int CALLER = 2;  // 0 is this function, and 1 is ui.component() or whatever else the script has called.
    const auto file = of(L).lua_->loading();
    if (!file) {
        return 0;
    }
    lua::pushText(L, file->is_patch ? file->file.substr(0, file->file.size() - Words::LUA.size()) : file->module);
    lua_pushboolean(L, file->is_patch ? 1 : 0);

    lua_Debug info{};
    if (lua_getstack(L, CALLER, &info) == 0 || lua_getinfo(L, "Sl", &info) == 0 || info.currentline <= 0 || lua::fileOf(info.source) != file->file) {
        return 2;  // `return ui.component(` leaves no trace of its line.
    }
    const auto files = Files::i().find(fmt::format("{}{}", file->module, file->is_patch ? Words::PATCH : Words::LUA));
    const auto source = std::ranges::find(files, file->file, &Files::File::label);
    const auto text_r = source != files.end() ? Files::i().read(*source) : std::unexpected{Result::NOT_FOUND};
    lua::pushText(L, text_r ? lineOf({rAs<const char*>(text_r->data()), text_r->size()}, info.currentline) : "");
    lua_pushinteger(L, info.currentline);
    return 4;
}

int LuaCore::require(lua_State* L) {
    const auto module_r = of(L).lua_->require(sol::stack::get<std::string>(L, 1));
    if (!module_r) {
        return 0;
    }
    module_r->push(L);
    return 1;
}

int LuaCore::text(lua_State* L) {
    auto text = lua::toString(sol::object{L, 1});
    if (text.size() > MAX_TEXT) {
        text.resize(MAX_TEXT);
        text += "...";
    }
    lua::pushText(L, text);
    return 1;
}
}  // namespace mle::ui

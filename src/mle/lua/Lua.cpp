#include "Lua.h"

#include <luajit.h>
#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <ranges>
#include <utility>

#include "Bindings.h"
#include "Convert.h"
#include "Internals.h"
#include "mle/core/Logger.h"
#include "mle/core/Mods.h"
#include "mle/core/Profiler.h"
#include "mle/core/Words.h"
#include "mle/math/Types.h"
#include "mle/utils/RNG.h"
#include "mle/utils/String.h"

// Lua reports errors with a long jump that skips C++ destructors. A function that Lua calls and that ends with lua_error()
// must not have a string or anything like that alive at this point.

namespace mle {
namespace {
constexpr usize MAX_ERRORS = 16;

constexpr auto LUA = Words::LUA;
constexpr auto PATCH = Words::PATCH;
constexpr auto DATA = Words::DATA;
const char* const CONSOLE = "=console";

const char SELF_KEY = 0;  // Its address is the key of our Lua object in the registry.

constexpr std::uintptr_t MAX_STACK = usize{512} * 1024;  // The main thread has 1 MB on Windows.
constexpr int FREE_SLOTS = 200;                          // On the stack of Lua, for one C++ function and the message handler
thread_local std::uintptr_t lowest_address_ = 0;         // Of the stack of this thread. Without adopt() there is no limit.

int panic(lua_State* L) {
    const char* message = lua_tostring(L, -1);
    MLE_CRASH("C++ has called Lua without protection: {}", message != nullptr ? message : "no message");
}

/// The functions of LuaJIT that call scripts ask this.
int hasStackForScript(lua_State* L) {
    lua_pushboolean(L, Lua::hasStack(L, FREE_SLOTS) ? 1 : 0);
    return 1;
}

/// Whether Lua destroys an object with this. It may do so at any time, and the object would never be destroyed when that fails.
bool isDestructor(lua_State* L, lua_CFunction function) {
    if (lua_gettop(L) != 1 || lua_getmetatable(L, 1) == 0) {
        return false;
    }
    lua_pushliteral(L, "__gc");
    lua_rawget(L, -2);
    const bool ret = lua_tocfunction(L, -1) == function;
    lua_pop(L, 2);
    return ret;
}

/// LuaJIT calls this in front of every C++ function, because it only looks after its own stack. Nothing with a destructor is alive here, so an
/// error may jump over it.
int callChecked(lua_State* L, lua_CFunction function) {
    if (function != &hasStackForScript && function != &lua::addTraceback && !Lua::hasStack(L, FREE_SLOTS) && !isDestructor(L, function)) {
        return luaL_error(L, "stack overflow");
    }
    return function(L);
}

/// The function of a coroutine that has not started yet. The debug library only sees those that run.
int functionOf(lua_State* L) {
    lua_State* const coroutine = lua_tothread(L, 1);
    if (lua_gettop(coroutine) == 0) {
        return 0;
    }
    lua_pushvalue(coroutine, 1);
    lua_xmove(coroutine, L, 1);
    return 1;
}

/// Leaves the first value on the stack, or the message when it returns false.
bool runCode(lua_State* L, std::string_view code, const std::string& name, const sol::table& globals) {
    lua_pushcfunction(L, &lua::addTraceback);
    const int handler = lua_gettop(L);
    int res = luaL_loadbufferx(L, code.data(), code.size(), name.c_str(), "t");
    if (res == 0) {
        globals.push(L);
        lua_setfenv(L, -2);
        res = lua_pcall(L, 0, 1, handler);
    }
    lua_remove(L, handler);
    if (res == 0) {
        return true;
    }
    const auto file = lua::fileOf(name.c_str());
    auto text = lua::withWholeName(sol::stack::pop<std::string>(L), file);
    if (res != LUA_ERRRUN && !lua::hasPlace(text)) {
        text.insert(0, file + ": ");  // The handler has not seen it, for example "not enough memory".
    }
    if (res == LUA_ERRSYNTAX && text.contains("'}' expected") && !text.ends_with("'<eof>'")) {  // Lua only sees that the table does not go on.
        text += text.ends_with("'='")   ? ", such a key needs brackets: [\"a-b\"] = 1"
                : text.ends_with("':'") ? ", it has to be a = in Lua"
                                        : ", is there a comma missing in front of it?";
    }
    lua::pushText(L, text);
    return false;
}

template <spdlog::level::level_enum LEVEL>
int logFromLua(lua_State* L) {
    if (!spdlog::should_log(LEVEL)) {
        return 0;
    }
    std::string text;
    for (int i = 1; i <= lua_gettop(L); ++i) {
        const sol::object value{L, i};
        text += i > 1 ? " " : "";
        text += value.get_type() == sol::type::string ? value.as<std::string>() : lua::toString(value);
    }
    const auto place = lua::currentPlace(L);
    spdlog::log({place.file.c_str(), place.line, ""}, LEVEL, "{}", text);
    return 0;
}

bool isModuleName(std::string_view name) {
    return std::ranges::all_of(split(name, '/'), [](std::string_view part) {  //
        return !part.empty() && std::ranges::all_of(part, [](char c) { return isNameChar(c) || c == '-'; });
    });
}

bool isTable(const sol::object& value) {
    return lua::typeOf(value) == sol::type::table;
}

bool isPatch(const Files::File& file) {
    return file.name.ends_with(PATCH);
}

bool hasOnlyNames(const sol::object& value) {
    if (!isTable(value)) {
        return false;
    }
    for (const auto& [key, _] : value.as<sol::table>()) {
        if (lua::typeOf(key) != sol::type::string) {
            return false;
        }
    }
    return true;
}

/// Whether this is what files write into Data: tables with names, and things with names in them
bool isData(const sol::object& value) {
    if (!hasOnlyNames(value)) {
        return false;
    }
    for (const auto& [_, things] : value.as<sol::table>()) {
        if (!hasOnlyNames(things)) {
            return false;
        }
    }
    return true;
}

std::string noDataText() {
    return fmt::format("expected a line like {}.weapon.my_weapon = {{ ... }}", DATA);
}

/// What others can use of a module: "draw", or "weapon.cinder_bow" when it has written into Data.
std::set<std::string> namesIn(const sol::object& value, bool is_data) {
    std::set<std::string> ret;
    if (!isTable(value)) {
        return ret;
    }
    for (const auto& [key, inner] : value.as<sol::table>()) {
        const auto name = lua::typeOf(key) == sol::type::string ? key.as<std::string>() : std::string{};
        if (is_data) {
            std::ranges::transform(namesIn(inner, false), std::inserter(ret, ret.end()), [&](const auto& thing) { return fmt::format("{}.{}", name, thing); });
        } else if (!name.empty()) {
            ret.insert(name);
        }
    }
    return ret;
}

/// What others use of `original` and do not find in `value`: ", but it has no draw, title". Nothing when all of it is there.
std::string missingIn(const sol::object& original, const sol::object& value, bool is_data) {
    constexpr usize MAX_NAMES = 8;
    std::vector<std::string> missing;
    if (lua::typeOf(value) != lua::typeOf(original)) {
        missing.emplace_back(sol::type_name(original.lua_state(), lua::typeOf(original)));
    } else {
        std::ranges::set_difference(namesIn(original, is_data), namesIn(value, is_data), std::back_inserter(missing));
    }
    const usize more = missing.size() - std::min(missing.size(), MAX_NAMES);
    missing.resize(missing.size() - more);
    return missing.empty() ? "" : fmt::format(", but it has no {}{}", fmt::join(missing, ", "), more == 0 ? "" : fmt::format(" and {} more", more));
}
}  // namespace

void Lua::init() {
    MLE_CHECK(!module_of_.valid(), "Lua was started already");
    adopt();

    lua_State* const L = sol_.lua_state();
    lua_atpanic(L, panic);
    lua_pushlightuserdata(L, rAs<void*>(&callChecked));
    luaJIT_setmode(L, -1, LUAJIT_MODE_WRAPCFUNC | LUAJIT_MODE_ON);
    lua_pop(L, 1);
    sol::protected_function::set_default_handler(sol::object{L, sol::in_place, &lua::addTraceback});

    lua_pushvalue(L, LUA_GLOBALSINDEX);
    globals_ = sol::stack::pop<sol::table>(L);

    lua_pushlightuserdata(L, const_cast<char*>(&SELF_KEY));  // Nobody writes to it.
    lua_pushlightuserdata(L, this);
    lua_rawset(L, LUA_REGISTRYINDEX);

    // The debug library is only for INTERNALS. There are no io, os, package and ffi.
    for (const lua_CFunction open : {luaopen_base, luaopen_table, luaopen_string, luaopen_math, luaopen_bit, luaopen_jit, luaopen_debug}) {
        lua_pushcfunction(L, open);
        lua_call(L, 0, 0);
    }
    // More room for compiled code. When it is full, LuaJIT throws all of it away, and a game with many scripts fills the usual one.
    sol_["jit"]["opt"]["start"]("maxtrace=8000", "maxmcode=16384");
    const auto make_internals = sol_.load(lua::INTERNALS, "=mle", sol::load_mode::text).get<sol::protected_function>();
    const auto internals = make_internals(DATA, Words::DATA_MODULE, PATCH, &hasStackForScript, &functionOf).get<sol::table>();
    module_of_ = internals["module_of"];
    value_for_ = internals["value_for"];
    use_first_tables_ = internals["use_first_tables"];
    remember_ = internals["remember"];
    new_data_ = internals["new_data"];
    copy_ = internals["copy"];
    take_data_ = internals["take_data"];
    internals["check_calls"].get<sol::protected_function>()(globals_);
    setSeed(ThreadRNG::i().next());

    for (const auto* name : {"_G", "debug", "jit", "dofile", "loadfile", "load", "loadstring", "getfenv", "setfenv", "newproxy", "collectgarbage", "gcinfo"}) {
        setGlobal(name, sol::nil);
    }

    if (!alone_) {
        // Without setGlobal(), where sol2 puts a function of its own around them. currentPlace() has to know them.
        globals_.raw_set("require", &Lua::requireFromLua, "try_require", &Lua::tryRequireFromLua, Words::REQUIRE_ALL, &Lua::requireAllFromLua);
    }
    setGlobal("print", &logFromLua<spdlog::level::info>);
    auto log = createTable();
    log["debug"] = &logFromLua<spdlog::level::debug>;
    log["info"] = &logFromLua<spdlog::level::info>;
    log["warn"] = &logFromLua<spdlog::level::warn>;
    log["error"] = &logFromLua<spdlog::level::err>;
    setGlobal("log", log);

    if (!alone_) {
        lua::addBindings(*this);
    }
    globals_[sol::metatable_key] = sol_.create_table_with("__index", &lua::readUnknownGlobal);

    if (!alone_) {
        // This one fills string, table and math. After that nobody can change them any more, so it only counts at a start.
        file_globals_ = globals_;
        std::ignore = require("mle/utils");
        modules_.clear();
        internals["lock_libraries"].get<sol::protected_function>()(globals_);
    }
    file_globals_ = createTable();
    file_globals_[sol::metatable_key] = sol_.create_table_with("__index", globals_, "__newindex", &lua::writeGlobal);

    if (alone_) {
        return;
    }
    if (const auto colors_r = require("mle/colors")) {
        setGlobal("Colors", *colors_r);
    }
}

void Lua::initAlone() {
    alone_ = true;
    init();
}

Lua& Lua::of(lua_State* L) {
    lua_pushlightuserdata(L, const_cast<char*>(&SELF_KEY));  // Nobody writes to it.
    lua_rawget(L, LUA_REGISTRYINDEX);
    auto* const self = static_cast<Lua*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    MLE_CHECK(self != nullptr, "This Lua state was not made by the class Lua");
    return *self;
}

Expected<sol::object> Lua::require(const std::string& name) {
    auto value_r = load(name);
    if (const auto it = modules_.find(name); it != modules_.end()) {
        it->second.wanted = true;
    }
    return value_r;
}

Expected<sol::object> Lua::load(const std::string& name) {
    lua_State* const L = sol_.lua_state();
    const Result res = pushModule(L, name, false);
    auto value = sol::stack::pop<sol::object>(L);
    if (isError(res)) {
        reportError(value.as<std::string>());
        return std::unexpected(res);
    }
    return value;
}

int Lua::requireFromLua(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const Result res = of(L).pushModule(L, name, true);
    return isError(res) ? lua_error(L) : 1;
}

int Lua::requireAllFromLua(lua_State* L) {
    const int count = lua_gettop(L);
    for (int i = 1; i <= std::max(count, 1); ++i) {
        if (lua_type(L, i) != LUA_TSTRING) {
            return luaL_error(L, "require_all takes the names of folders, like require_all(\"weapons\", \"enemies\")");
        }
    }
    const Result res = of(L).pushAll(L, count);
    return isError(res) ? lua_error(L) : 1;
}

int Lua::tryRequireFromLua(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const Result res = of(L).pushModule(L, name, true);
    return res == Result::NOT_FOUND ? 0 : isError(res) ? lua_error(L) : 1;
}

Result Lua::fail(lua_State* L, Result res, const std::string& message) {
    lua::pushText(L, lua::currentPlace(L).prefix() + message);
    return res;
}

template <typename... Args>
sol::main_object Lua::callInternal(const sol::main_protected_function& function, const Args&... args) {
    const auto result = function(args...);
    if (!result.valid()) {
        reportError(result.template get<sol::error>().what());  // Out of memory
        return {};
    }
    return result.template get<sol::main_object>();
}

Result Lua::pushModule(lua_State* L, const std::string& name, bool is_for_script) {
    checkThread();
    if (!isModuleName(name)) {
        return fail(L, Result::INVALID_ARGUMENT, fmt::format("\"{}\" cannot be a module, their names look like \"ui/Menu\"", name));
    }
    const auto it = std::ranges::find(running_, name, &Running::module);
    if (it != running_.end() && it->is_patch && it + 1 == running_.end()) {
        it->object.push(L);  // A patch asks for what it changes.
        return Result::OK;
    }
    if (!running_.empty()) {
        auto& needs = modules_[running_.back().module].needs;
        needs.emplace(name, needs.size());
    }
    if (it != running_.end()) {
        circle_ = std::min(circle_, as<usize>(it - running_.begin()));
        modules_[running_.back().module].failed = true;
        const auto files = std::ranges::subrange(it, running_.end()) | std::views::transform(&Running::file);
        return fail(L, Result::LUA_ERROR, fmt::format("a module requires itself: {} -> {}", fmt::join(files, " -> "), it->file));
    }

    if (const auto unused = is_for_script ? unused_.find(name) : unused_.end(); unused != unused_.end()) {
        std::erase(errors_, unused->second);
        unused_.erase(unused);
    }
    auto& module = modules_[name];
    if (module.stale || module.in_circle) {
        if (std::exchange(module.in_circle, false)) {
            module.errors.clear();  // Those who have required it have the same message.
        }
        module.stale = false;
        module.last_run = ++last_number_;
        touched_.erase(name);
        module.result = runModule(L, name, module);
        circle_ = module.in_circle ? circle_ : NONE;
        if (running_.empty() && !reloading_) {
            callInternal(use_first_tables_);
        }
    }
    if (running_.empty() && !reloading_) {
        module.used_later = module.used_later || is_for_script;
        module.number = module.number != NONE ? module.number : ++last_number_;
    }
    if (module.result == Result::NOT_FOUND) {
        return fail(L, module.result, module.errors.back());
    }
    if (isError(module.result)) {
        if (!running_.empty()) {
            modules_[running_.back().module].failed = true;
        }
        lua::pushWithStack(L, module.errors.back());  // So nobody puts a place in front of it, and it is the same message for everybody.
        return module.result;
    }
    if (!running_.empty()) {
        noteUse(name, module.value.object);
    }
    // Only a patch changes the content of another file. And nobody may notice when files only run again for a message.
    if (replaying_ || (module.value.is_data && !running_.empty() && !running_.back().is_patch)) {
        callInternal(copy_, module.value.object).push(L);
        return Result::OK;
    }
    module.value.object.push(L);
    return Result::OK;
}

void Lua::noteUse(const std::string& name, const sol::main_object& value) {
    auto& running = running_.back();
    auto& module = modules_[running.module];
    const auto owner = isTable(value) ? moduleOf(value) : name;  // It may have returned the table of another module.
    module.needs.emplace(owner, module.needs.size());
    module.uses.insert({name, owner});
    if (running.is_patch) {
        touched_.insert({name, owner});
    }
    if (running.is_patch || replaying_) {
        running.undo.push_back({.module = owner, .number = last_number_, .function = sol::main_protected_function{callInternal(remember_, value)}});
    }
}

void Lua::undoChanges(Value& value) {
    for (const auto& undo : std::exchange(value.undo, {}) | std::views::reverse) {
        callInternal(undo.function);
        if (!replaying_) {
            markLaterUsers(undo.module, undo.number);  // What they have changed is gone too.
        }
    }
}

void Lua::markLaterUsers(const std::string& name, usize number) {
    for (auto& [user, module] : modules_) {
        if (!module.stale && module.last_run > number && module.needs.contains(name)) {
            module.stale = true;
            markLaterUsers(user, number);
        }
    }
}

Result Lua::runModule(lua_State* L, const std::string& name, Module& module) {
    // What it has said the last time does not count any more, maybe because of a file that is left out now.
    std::erase_if(errors_, [&](const auto& error) { return std::ranges::contains(module.errors, error); });
    module.errors.clear();
    module.needs.clear();
    auto old_uses = std::exchange(module.uses, {});
    auto files = Files::i().find(fmt::format("{}{}", name, LUA));
    if (files.empty()) {
        module.errors.push_back(Files::i().whyMissing(fmt::format("{}{}", name, LUA)));
        return Result::NOT_FOUND;
    }
    std::ranges::reverse(files);
    std::ranges::reverse_copy(Files::i().find(fmt::format("{}{}", name, PATCH)), std::back_inserter(files));
    module.failed = std::erase_if(files, [&](const auto& file) { return dropped_.contains(file.label); }) > 0;
    module.folders.clear();
    Value value;
    while (true) {
        const auto first_patch = std::ranges::find_if(files, isPatch);
        if (first_patch == files.begin()) {
            module.in_circle = circle_ < running_.size();
            if (module.in_circle || !module.value.object.valid()) {
                return Result::LUA_ERROR;
            }
            module.uses = std::move(old_uses);  // It stays as it was.
            return Result::OK;
        }
        const auto works = [&](const auto& file) {
            return isPatch(file) || file == files.front() ? runFile(L, name, file, value) : runReplacement(L, name, files.front(), file, value);
        };
        const auto broken = std::find_if_not(first_patch - 1, files.end(), works);
        if (broken == files.end()) {
            break;
        }
        auto text = sol::stack::pop<std::string>(L);
        const usize line = std::min(text.find('\n'), text.size());
        if (isPatch(*broken) && text.starts_with(broken->label) && (broken - 1)->label.starts_with(Words::MODS)) {
            text.insert(line, fmt::format(" (it ran after {})", (broken - 1)->label));
        } else if (isPatch(*broken) && value.is_data && text.substr(0, line).ends_with("(a nil value)")) {
            text.insert(line, fmt::format(". {} only has what {} writes here", DATA, (broken - 1)->label));
        }
        reportError(text);
        module.errors.push_back(std::move(text));
        module.failed = true;
        undoChanges(value);  // It may have changed something before it failed. So the others start again without it.
        module.uses.clear();
        files.erase(broken);
    }
    module.files = std::move(files);
    module.value = {.object = callInternal(value_for_, name, value.object), .is_data = value.is_data, .undo = {}};
    loaded_.push_back(fmt::format("{}{}", name, LUA));
    return Result::OK;
}

bool Lua::runReplacement(lua_State* L, const std::string& module, const Files::File& lowest, const Files::File& file, Value& value) {
    Value original;
    const bool has_original = runFile(L, module, lowest, original);  // First, so the other one wins when both change something else.
    if (!has_original) {
        lua_pop(L, 1);
    }
    if (!runFile(L, module, file, value)) {
        return false;
    }
    if (!has_original) {
        return true;  // Nobody can use a broken one.
    }
    const auto missing = missingIn(original.object, value.object, original.is_data);
    if (missing.empty()) {
        return true;
    }
    lua::pushText(L, fmt::format("{} needs everything that {} has{}. To change only a part, write {}{}", file.label, lowest.label, missing, module, PATCH));
    return false;
}

bool Lua::runFile(lua_State* L, const std::string& module, const Files::File& file, Value& value) {
    const auto code_r = Files::i().read(file);
    if (!code_r) {
        lua::pushText(L, fmt::format("{} cannot be read", file.label));
        return false;
    }
    if (Mods::running()) {
        Mods::i().setRunning(file.label);
    }
    MLE_D("Running {}", file.label);

    const std::string_view code{rAs<const char*>(code_r->data()), code_r->size()};
    const bool is_patch = isPatch(file);
    running_.push_back({.module = module, .file = file.label, .object = is_patch ? value.object : sol::main_object{}, .undo = {}, .is_patch = is_patch});
    if (const auto owner = is_patch && isTable(value.object) ? moduleOf(value.object) : std::string{}; !owner.empty()) {
        noteUse(owner, value.object);  // The files below have returned the table of another module.
    }
    bool ok = runCode(L, code, "@" + file.label, file_globals_);
    if (ok) {
        const auto problem = takeValue(L, value);
        ok = problem.empty();
        if (!ok) {
            lua::pushText(L, problem);
        }
    }
    if (!replaying_) {
        key_indexes_.erase(file.label);
        for (const auto& key : ok ? lua::KeyIndex::findDoubleKeys(code) : std::vector<lua::KeyIndex::DoubleKey>{}) {
            reportMistake(fmt::format("{}:{}: {} is in line {} too, only the last one counts", file.label, key.line, key.name, key.first_line));
        }
    }
    std::ranges::move(running_.back().undo, std::back_inserter(value.undo));
    running_.pop_back();
    return ok;
}

std::string Lua::takeValue(lua_State* L, Value& value) {
    const auto& running = running_.back();
    auto returned = sol::stack::pop<sol::main_object>(L);
    if (running.is_patch) {
        const auto old = returned.valid() ? std::exchange(value.object, std::move(returned)) : sol::main_object{};
        if (value.is_data && !isData(value.object)) {
            return fmt::format("{}: {}", running.file, noDataText());
        }
        const auto missing = old.valid() ? missingIn(old, value.object, value.is_data) : std::string{};
        return missing.empty() ? missing
                               : fmt::format("{}: what it returns needs everything that was there{}. To change only a part, change {} and return nothing",
                                             running.file, missing, value.is_data ? std::string{DATA} : fmt::format("require(\"{}\")", running.module));
    }
    value.is_data = running.object.valid();
    if (value.is_data == returned.valid()) {
        return value.is_data
                   ? fmt::format("{}: a file either writes into {} or returns something. Put what it returns into a file of its own", running.file, DATA)
                   : fmt::format("{} neither returns something nor writes into {}. Is the return at its end missing?", running.file, DATA);
    }
    if (!value.is_data) {
        value.object = std::move(returned);
        return {};
    }
    if (!isData(running.object)) {
        return fmt::format("{}: {}", running.file, noDataText());
    }
    const auto result = take_data_(running.object);
    if (!result.valid()) {
        return result.get<sol::error>().what();  // Out of memory
    }
    value.object = result.get<sol::main_object>(0);
    auto messages = lua::to<std::vector<std::string>>(result.get<sol::object>(1)).value_or(std::vector<std::string>{});
    std::ranges::sort(messages);
    std::ranges::for_each(messages, [this](const auto& message) { reportMistake(message); });
    return {};
}

bool Lua::pushData(lua_State* L) {
    if (running_.empty()) {
        std::ignore =
            fail(L, Result::LUA_ERROR, fmt::format("{} is only there while a file is loading. Later it is require(\"{}\")", DATA, Words::DATA_MODULE));
        return false;
    }
    auto& data = running_.back().object;
    if (!data.valid()) {
        data = new_data_().get<sol::main_object>();
    }
    data.push(L);
    return true;
}

Result Lua::pushAll(lua_State* L, int count) {
    // The files of the game come first, then those of each mod. So the order of the mods decides, and never the alphabet.
    std::vector<std::pair<usize, std::string>> names;
    for (int i = 1; i <= count; ++i) {
        const std::string folder = lua_tostring(L, i);
        if (!running_.empty()) {
            modules_[running_.back().module].folders.push_back(folder);  // Also an empty one, because it may get files later.
        }
        const auto files = Files::i().list(folder, LUA);
        for (const auto& file : files) {
            // Others, like bow.patch.lua and bow.glb.lua, belong to another file.
            if (const auto name = file.substr(0, file.size() - LUA.size()); isModuleName(name)) {
                names.emplace_back(Files::i().find(file).back().layer, name);
            }
        }
        if (files.empty()) {
            return fail(L, Result::NOT_FOUND, fmt::format("there are no Lua files in the folder \"{}\"", folder));
        }
    }
    std::ranges::stable_sort(names, {}, &std::pair<usize, std::string>::first);

    // The others go on without one that does not work.
    std::erase_if(names, [this](const auto& entry) { return !load(entry.second); });

    auto all = createTable();
    const isize own = running_.empty() ? 0 : 1;  // This call is not somebody who requires them.
    std::map<std::string, std::string> makers;   // The module that has written a thing
    const auto file_of = [](const Module& module) { return std::ranges::find_last_if_not(module.files, isPatch).begin()->label; };
    for (const auto& name : names | std::views::values) {
        const auto& module = modules_[name];
        const auto file = file_of(module);
        if (!module.value.is_data) {
            const auto users = std::ranges::count_if(modules_ | std::views::values, [&](const Module& other) { return other.needs.contains(name); });
            if (!module.wanted && !module.used_later && users <= own) {
                unused_[name] =
                    fmt::format("{} writes nothing into {}, and nobody requires it. Expected a line like {}.weapon.bow = {{ ... }}", file, DATA, DATA);
                reportMistake(unused_[name]);
            }
            continue;
        }
        if (!isData(module.value.object)) {  // A script may do this with it at any time.
            reportMistake(fmt::format("{}: {}", file, noDataText()));
            continue;
        }
        for (const auto& [kind, things] : module.value.object.as<sol::table>()) {
            if (!all.raw_get<sol::object>(kind).valid()) {
                all.raw_set(kind, createTable());
            }
            for (const auto& [thing, value] : things.as<sol::table>()) {
                const auto path = fmt::format("{}.{}", kind.as<std::string>(), thing.as<std::string>());
                const auto [maker, is_new] = makers.emplace(path, name);
                if (is_new) {
                    all.raw_get<sol::table>(kind).raw_set(thing, callInternal(copy_, value));
                } else if (maker->second != name) {  // It is the same one when a folder is in another one.
                    reportMistake(fmt::format("{}: {}.{} is there already, from {}. To change it, write {}{}", whereIs(path, file), DATA, path,
                                              file_of(modules_[maker->second]), maker->second, PATCH));
                }
            }
        }
    }
    all.push(L);
    return Result::OK;
}

Expected<sol::object> Lua::run(const std::string& code) {
    checkThread();
    lua_State* const L = sol_.lua_state();
    // Without the brackets, LuaJIT would forget this line as soon as it calls a function. A mistake has the line of the last one, so that is only
    // a new line when the code may end in a comment.
    const auto expression = fmt::format("return ({}{})", code, code.contains("--") ? "\n" : "");
    const bool is_expression = luaL_loadbufferx(L, expression.data(), expression.size(), CONSOLE, "t") == 0;
    lua_pop(L, 1);

    const bool ok = runCode(L, is_expression ? expression : code, CONSOLE, globals_);
    auto value = sol::stack::pop<sol::object>(L);
    if (!ok) {
        reportError(value.as<std::string>());
        return std::unexpected(Result::LUA_ERROR);
    }
    return value;
}

Expected<sol::object> Lua::runFile(const std::string& file, std::string_view code) {
    MLE_CHECK(alone_, "Files of the game are modules, see require()");
    checkThread();
    const bool ok = runCode(sol_.lua_state(), code, "@" + file, file_globals_);
    auto value = sol::stack::pop<sol::object>(sol_.lua_state());
    if (!ok) {
        reportError(value.as<std::string>());
        return std::unexpected(Result::LUA_ERROR);
    }
    const auto name = file.substr(0, file.rfind(LUA));
    if (isTable(value)) {
        module_of_.raw_set(value, name);
    }
    auto& module = modules_[name];
    module.files = {{.name = file, .label = file, .packed = {}}};
    module.value.object = sol::main_object{value};
    key_indexes_.insert_or_assign(file, lua::KeyIndex{code, name});
    return value;
}

std::vector<std::string> Lua::reload(const std::vector<std::string>& files) {
    checkThread();
    std::vector<std::string> names;
    for (const auto& [name, module] : modules_) {
        bool has_changed = std::ranges::contains(files, fmt::format("{}{}", name, LUA)) || std::ranges::contains(files, fmt::format("{}{}", name, PATCH));
        for (const auto& folder : module.folders) {
            has_changed = has_changed || std::ranges::any_of(files, [&](const auto& file) { return file.starts_with(folder + '/') && file.ends_with(LUA); });
        }
        // One that has failed may work now, for example because a picture is there that was missing. And what C++ wants is still missing.
        if (has_changed || module.failed || (module.wanted && isError(module.result))) {
            names.push_back(name);
        }
    }
    if (names.empty()) {
        return {};
    }
    clearErrors();
    dropped_.clear();
    loaded_.clear();
    std::ranges::for_each(names, [this](const auto& name) { markStale(name); });
    runStale();
    std::set<std::string> known;
    std::erase_if(loaded_, [&](const auto& file) { return !known.insert(file).second; });  // One may have run twice.
    if (!loaded_.empty()) {
        MLE_I("Loaded again: {}", fmt::join(loaded_, ", "));
    }
    return std::move(loaded_);
}

void Lua::markStale(const std::string& name) {
    const auto it = modules_.find(name);
    if (it == modules_.end() || it->second.stale) {
        return;  // Its file may be gone, and only the modules that it has required still know its name.
    }
    it->second.stale = true;
    for (const auto& [other, module] : modules_) {
        // At a start it finds other modules as they are before a later patch changes them. So these run again too.
        const bool is_touched = touched_.contains(other) && needs(name, other);
        if (is_touched || module.needs.contains(name)) {
            markStale(other);
        }
    }
}

bool Lua::needs(const std::string& name, const std::string& other) const {
    std::set<std::string> known{name};
    std::vector<std::string> todo{name};
    while (!todo.empty()) {
        const auto it = modules_.find(todo.back());
        todo.pop_back();
        if (it == modules_.end()) {
            continue;
        }
        if (it->second.needs.contains(other)) {
            return true;
        }
        std::ranges::copy_if(it->second.needs | std::views::keys, std::back_inserter(todo), [&](const auto& need) { return known.insert(need).second; });
    }
    return false;
}

bool Lua::isUsed(const std::string& name) const {
    return std::ranges::any_of(modules_ | std::views::values, [&](const Module& other) { return !other.stale && other.uses.contains(name); });
}

std::map<std::string, usize> Lua::startOrder() const {
    std::vector<std::pair<usize, std::string>> next;  // The first one is at the end.
    for (const auto& [name, module] : modules_) {
        if (module.number != NONE) {
            next.emplace_back(module.number, name);
        }
    }
    std::ranges::sort(next, std::ranges::greater{});
    std::map<std::string, usize> ret;
    while (!next.empty()) {
        const auto name = std::move(next.back().second);
        next.pop_back();
        const auto it = modules_.find(name);
        if (it == modules_.end() || it->second.stale || !ret.emplace(name, ret.size()).second) {
            continue;
        }
        const usize count = next.size();
        std::ranges::transform(it->second.needs, std::back_inserter(next), [](const auto& need) { return std::pair{need.second, need.first}; });
        std::ranges::sort(next | std::views::drop(count), std::ranges::greater{});
    }
    return ret;
}

bool Lua::hasStartOrder(const std::string& name, const std::map<std::string, usize>& order) const {
    std::map<usize, usize> places;  // Of all modules that use it, by the order in which they have run
    for (const auto& [user, module] : modules_) {
        if (!module.stale && needs(user, name)) {
            const auto place = order.find(user);
            if (place == order.end()) {
                return false;  // Nobody requires this one any more.
            }
            places.emplace(module.last_run, place->second);
        }
    }
    return std::ranges::is_sorted(places | std::views::values);
}

void Lua::runStale() {
    reloading_ = true;
    std::set<std::string> again;
    while (true) {
        std::multimap<usize, std::string> names;
        for (const auto& [name, module] : modules_) {
            if (module.stale || (module.in_circle && (module.wanted || module.used_later))) {
                names.emplace(module.number, name);
            }
        }
        // Most of them run because one of the others requires them. One that does not work any more stays as it was, and so do those that it needs.
        const auto next = std::ranges::find_if(names, [this](const auto& entry) {
            const auto& [number, name] = entry;
            const auto& module = modules_.at(name);
            return module.wanted || (Files::i().has(fmt::format("{}{}", name, LUA)) && (module.used_later || isUsed(name)));
        });
        if (next != names.end()) {
            std::ignore = load(next->second);
            continue;
        }
        // Whether somebody sees what a patch changes in another module depends on who runs first. After a change of a file that may be different at
        // a start, and then everybody who uses this module runs again. With every round there are more of them, so this ends.
        const auto order = startOrder();
        const usize count = again.size();
        std::ranges::copy_if(touched_, std::inserter(again, again.end()), [&](const auto& name) { return !hasStartOrder(name, order); });
        if (again.size() == count) {
            break;
        }
        std::ranges::for_each(again, [this](const auto& name) { markStale(name); });
    }
    std::erase_if(modules_, [this](const auto& entry) { return entry.second.stale && !entry.second.used_later && !isUsed(entry.first); });
    callInternal(use_first_tables_);
    reloading_ = false;
}

void Lua::collectGarbage(std::chrono::microseconds budget) {
    checkThread();
    MLE_PERF_SCOPE("Lua GC");
    constexpr int STEP_KB = 8;
    constexpr usize MIN_GROWTH = 1U << 20U;

    lua_State* const L = sol_.lua_state();
    const usize heap = heapSize();
    if (!collecting_) {
        if (heap < next_collection_) {
            return;
        }
        next_collection_ = std::max<usize>(heap, 1);
        collecting_ = true;
    }

    // The more the heap has grown since the start of the collection, the more time it gets.
    const auto end = std::chrono::steady_clock::now() + (budget * heap / next_collection_);
    do {
        if (lua_gc(L, LUA_GCSTEP, STEP_KB) != 0) {
            collecting_ = false;
            next_collection_ = heapSize() + std::max(heapSize() / 2, MIN_GROWTH);
            break;
        }
    } while (std::chrono::steady_clock::now() < end);
}

void Lua::setSeed(u64 seed) {
    rng_.reseed(seed);
    sol_["math"]["randomseed"](as<f64>(as<u32>(seed ^ (seed >> 32U))));
}

void Lua::adopt() {
    owner_ = std::this_thread::get_id();
    lowest_address_ = rAs<std::uintptr_t>(__builtin_frame_address(0)) - MAX_STACK;
}

bool Lua::hasStack(lua_State* L, int slots) {
    return rAs<std::uintptr_t>(__builtin_frame_address(0)) > lowest_address_ && lua_checkstack(L, slots) != 0;
}

usize Lua::heapSize() const {
    return sol_.memory_used();
}

void Lua::reportError(const std::string& message) {
    if (replaying_) {
        return;  // It is known already.
    }
    // A file that fails because of another one has the message of that one. Only the calls behind it are different.
    const auto first_line = [](std::string_view text) { return text.substr(0, text.find('\n')); };
    if (std::ranges::contains(errors_, first_line(message), first_line)) {
        return;
    }
    // Every mod has its own share, so a broken one does not hide what is wrong with the others.
    const auto origin = [](std::string_view text) { return text.starts_with(Words::MODS) ? text.substr(0, text.find('/', Words::MODS.size())) : ""; };
    if (as<usize>(std::ranges::count(errors_, origin(message), origin)) < MAX_ERRORS) {
        errors_.push_back(message);
        if (!alone_ && logged_.insert(message).second) {  // Its file may run again without another one that has a mistake.
            MLE_E("{}", message);
        }
    } else if (!alone_ && more_errors_.pass(1s)) {
        MLE_E("One of more than {} mistakes: {}", MAX_ERRORS, message);
    }
}

void Lua::reportMistake(const std::string& message) {
    if (replaying_) {
        return;  // It is known already.
    }
    if (!running_.empty()) {
        auto& module = modules_[running_.back().module];
        module.errors.push_back(message);
        module.failed = true;
    }
    reportError(message);
}

std::string Lua::moduleOf(const sol::object& value) const {
    if (isTable(value)) {
        const auto name = module_of_.raw_get<sol::object>(value);
        return name.valid() ? name.as<std::string>() : std::string{};
    }
    // Several modules may have the same number. C++ has asked for this one.
    const auto it = std::ranges::find_if(modules_, [&](const auto& entry) { return entry.second.wanted && entry.second.value.object == value; });
    return it != modules_.end() ? it->first : std::string{};
}

const lua::KeyIndex* Lua::keyIndexOf(const std::string& file) {
    auto index = key_indexes_.find(file);
    for (auto it = modules_.begin(); it != modules_.end() && index == key_indexes_.end(); ++it) {
        const auto& [name, module] = *it;
        if (const auto source = std::ranges::find(module.files, file, &Files::File::label); source != module.files.end()) {
            const auto code_r = Files::i().read(*source);
            const auto code = code_r ? std::string_view{rAs<const char*>(code_r->data()), code_r->size()} : std::string_view{};
            index = key_indexes_.emplace(file, lua::KeyIndex{code, name}).first;
        }
    }
    return index != key_indexes_.end() ? &index->second : nullptr;
}

std::string Lua::whereIs(std::string_view path, const std::string& file) {
    const auto* const index = keyIndexOf(file);
    const auto line = index != nullptr ? index->find(path) : std::nullopt;
    return line ? fmt::format("{}:{}", file, *line) : file;
}

std::optional<usize> Lua::placeOf(std::string_view path, const std::string& module) {
    const auto it = modules_.find(module);
    if (it == modules_.end()) {
        return std::nullopt;
    }
    usize before = 0;
    for (const auto& file : std::ranges::find_last_if_not(it->second.files, isPatch)) {  // The file that counts, and its patches
        const auto* const index = keyIndexOf(file.label);
        if (index == nullptr) {
            continue;
        }
        if (const auto place = index->placeOf(path)) {
            return before + *place;
        }
        before += index->size();
    }
    return std::nullopt;
}

std::string Lua::whereIs(const sol::table& table, const std::string& key, const std::vector<sol::object>& functions) {
    struct Source {
        std::string file;
        usize first_line = 0;
        usize last_line = 0;
    };
    std::vector<Source> sources;
    for (const auto& function : functions) {
        lua_Debug info{};
        function.push(sol_.lua_state());
        lua_getinfo(sol_.lua_state(), ">S", &info);
        sources.push_back({.file = lua::fileOf(info.source), .first_line = as<usize>(info.linedefined), .last_line = as<usize>(info.lastlinedefined)});
    }
    std::set<std::string> names;
    for (const auto& [name, _] : table) {
        names.insert(name.is<std::string>() ? name.as<std::string>() : fmt::format("[{}]", lua::toString(name)));
    }

    std::string file;
    std::optional<lua::KeyIndex::InTable> best;
    const auto look = [&](const std::string& label, usize first_line, usize last_line) {
        const auto* const index = keyIndexOf(label);
        const auto found = index != nullptr ? index->findInTables(key, names, first_line, last_line) : std::nullopt;
        if (found && (!best || found->fits > best->fits)) {
            best = found;
            file = label;
        }
    };
    const auto is_found = [&] { return best && best->fits > 0; };
    for (const auto& source : sources) {
        look(source.file, source.first_line, source.last_line);
    }
    for (usize i = 0; i < sources.size() && !is_found(); ++i) {
        look(sources[i].file, 0, max<usize>());
    }
    for (usize i = 0; i < sources.size() && !is_found(); ++i) {
        const auto module =
            std::ranges::find_if(modules_, [&](const auto& m) { return std::ranges::contains(m.second.files, sources[i].file, &Files::File::label); });
        for (const auto& [name, other] : modules_) {
            const bool is_required = module != modules_.end() && module->second.needs.contains(name);
            std::ranges::for_each(is_required ? other.files : std::vector<Files::File>{}, [&](const auto& f) { look(f.label, 0, max<usize>()); });
        }
    }
    if (!best) {
        return sources.empty() ? std::string{} : fmt::format("{}:{}", sources.front().file, sources.front().first_line);
    }
    return fmt::format("{}:{}{}", file, best->line, best->other_line > 0 ? fmt::format(" (or line {})", best->other_line) : "");
}

std::optional<Lua::Loading> Lua::loading() const {
    if (running_.empty()) {
        return std::nullopt;
    }
    const auto& last = running_.back();
    return Loading{.module = last.module, .file = last.file, .is_patch = last.is_patch};
}

std::map<std::string, std::vector<Lua::Change>> Lua::history(const std::string& module, const std::set<std::string>& paths) {
    std::map<std::string, std::vector<Change>> ret;
    for (const auto& path : paths) {
        ret[path] = {};
    }
    // `texts` are the values before the first file.
    const auto replay = [&](const std::string& name, std::map<std::string, std::string> texts) {
        const auto look_at = [&](const std::string& file, const sol::object& value) {
            for (auto& [path, old] : texts) {
                if (auto text = path.empty() ? lua::describe(value) : lua::toString(lua::valueAt(value, path)); text != old) {
                    ret[path].push_back({.file = file, .text = text});
                    old = std::move(text);
                }
            }
        };
        const auto files = modules_[name].files;
        bool works = false;
        Value value;
        for (const auto& file : files) {
            if (alone_) {
                break;  // It is not in Files, so it cannot run again.
            }
            if (!runFile(sol_.lua_state(), name, file, value)) {
                lua_pop(sol_.lua_state(), 1);  // A lower file that nobody needs may have mistakes.
                continue;
            }
            works = true;
            look_at(file.label, value.object);
        }
        const auto& real = modules_[name].value.object;
        if (!works && !files.empty()) {
            look_at(files.front().label, real);  // They do not work any more, so the module has stayed as it was.
        }
        // A later patch may have changed what they calculate with. So whoever comes next has to be compared with what is really there.
        for (const auto& [path, text] : texts) {
            if (!path.empty() && text != "nil") {
                ret[path].back().text = lua::toString(lua::valueAt(real, path));
            }
        }
        undoChanges(value);
    };
    const auto last_texts = [&] {
        std::map<std::string, std::string> texts;
        for (const auto& [path, changes] : ret) {
            texts[path] = changes.empty() ? "nil" : changes.back().text;
        }
        return texts;
    };
    // The files note what they use, and may load others for the first time. All of that is only done to a copy. References to the real modules
    // stay valid, because a file that runs may have called a C++ function that reads a table.
    auto modules = modules_;
    modules_.swap(modules);
    const auto touched = touched_;
    const auto circle = circle_;
    const bool was_replaying = std::exchange(replaying_, true);
    auto nothing = last_texts();
    nothing.erase("");                          // The table with everything is not from one of the others.
    const auto needs = modules_[module].needs;  // A copy, because the files that run again note them too.
    for (const auto& name : needs | std::views::keys) {
        if (const auto other = modules_.find(name); other != modules_.end() && other->second.value.is_data) {
            replay(name, nothing);
        }
    }
    replay(module, last_texts());
    replaying_ = was_replaying;
    touched_ = touched;
    circle_ = circle;
    modules_.swap(modules);
    return ret;
}

std::set<std::string> Lua::dropFiles(const std::set<std::string>& files) {
    if (!running_.empty()) {
        return {};  // In the middle of a file nothing can run again.
    }
    std::map<usize, std::set<std::string>, std::greater<>> layers;
    for (const auto& module : modules_ | std::views::values) {
        for (const auto& file : module.files | std::views::drop(1)) {  // The first one stays, because nothing is below it.
            if (files.contains(file.label)) {
                layers[file.layer].insert(file.label);
            }
        }
    }
    // Only those of one mod at a time, because the others may be right without them.
    for (auto& [_, labels] : layers) {
        for (auto& module : modules_ | std::views::values) {
            module.failed = module.failed || std::ranges::any_of(module.files, [&](const auto& file) { return labels.contains(file.label); });
        }
        dropped_.insert(labels.begin(), labels.end());
        runFailed();
        for (const auto& file : modules_ | std::views::values | std::views::transform(&Module::files) | std::views::join) {
            if (labels.erase(file.label) > 0) {
                dropped_.erase(file.label);  // The files below it do not work, so its module has stayed as it was.
            }
        }
        if (!labels.empty()) {
            return labels;
        }
    }
    return {};
}

void Lua::markFailed(const std::string& module) {
    if (const auto it = modules_.find(module); it != modules_.end()) {
        it->second.failed = true;
    }
}

void Lua::useAgain(const std::set<std::string>& files) {
    std::erase_if(dropped_, [&](const auto& file) { return files.contains(file); });
    runFailed();
}

void Lua::runFailed() {
    std::vector<std::string> names;
    for (const auto& [name, module] : modules_) {
        if (module.failed) {
            names.push_back(name);
        }
    }
    std::ranges::for_each(names, [this](const auto& name) { markStale(name); });
    runStale();
}
}  // namespace mle

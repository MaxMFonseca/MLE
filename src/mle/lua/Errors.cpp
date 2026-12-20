#include "Errors.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <optional>
#include <ranges>
#include <string_view>
#include <vector>

#include "Fn.h"
#include "Lua.h"
#include "ToString.h"
#include "mle/core/Words.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

// Lua reports errors with a long jump that skips C++ destructors. Here every message is made and pushed by a function of its own,
// so nothing is alive when lua_error() is called.

namespace mle::lua {
namespace {
constexpr std::string_view TRACE = "\nstack traceback:";
constexpr std::string_view SHORTENED = "...";
constexpr std::string_view READ = "__index";
constexpr std::string_view WRITE = "__newindex";
// How messages of sol2 begin
constexpr std::string_view SOL = "sol: ";
constexpr std::string_view WRONG_TYPE = "stack index ";

/// Names of a table that a script could write after a point.
std::vector<std::string> namesIn(lua_State* L, int table) {
    std::vector<std::string> names;
    lua_pushnil(L);
    while (lua_next(L, table) != 0) {
        lua_pop(L, 1);
        if (lua_type(L, -1) != LUA_TSTRING) {
            continue;
        }
        const std::string_view name = lua_tostring(L, -1);
        if (!name.empty() && !name.starts_with("__") && std::isdigit(as<u8>(name[0])) == 0 && std::ranges::all_of(name, isNameChar)) {
            names.emplace_back(name);
        }
    }
    return names;
}

/// Lua code that is a part of the engine's C++ code
bool isInternal(const lua_Debug& info) {
    return std::string_view{info.source}.starts_with("=mle");
}

/// Replaces the name of a type, but not a part of a longer name.
void replaceType(std::string& text, std::string_view from, std::string_view to) {
    usize at = 0;
    while ((at = text.find(from, at)) != std::string::npos) {
        const usize end = at + from.size();
        const bool is_whole = (at == 0 || !isNameChar(text[at - 1])) && (end == text.size() || !isNameChar(text[end]));
        if (is_whole) {
            text.replace(at, from.size(), to);
        }
        at += is_whole ? to.size() : 1;
    }
}

/// "Vec2f, number" from the end of a message of sol2: (bad argument into 'float(const glm::vec<2, float> &, float)')
std::string argumentTypes(std::string_view message, const TypeNames& names) {
    constexpr std::string_view BEGIN = "(bad argument into '";
    constexpr std::string_view END = ")')";
    const usize begin = message.find(BEGIN);
    const usize open = begin == std::string_view::npos ? begin : message.find('(', begin + BEGIN.size());
    if (open == std::string_view::npos || !message.ends_with(END)) {
        return {};
    }
    std::string types{message.substr(open + 1, message.size() - END.size() - open - 1)};
    for (const std::string_view decoration : {" &", " *", "const "}) {
        for (usize at = types.find(decoration); at != std::string::npos; at = types.find(decoration, at)) {
            types.erase(at, decoration.size());
        }
    }
    // Longer names first, because they may contain shorter ones.
    std::vector<TypeNames::const_pointer> by_length;
    std::ranges::transform(names, std::back_inserter(by_length), [](const auto& name) { return &name; });
    std::ranges::sort(by_length, std::ranges::greater{}, [](const auto* name) { return name->first.size(); });
    for (const auto* name : by_length) {
        replaceType(types, name->first, name->second);
    }
    // The innermost ones first: std::optional<std::vector<number>> becomes "list of number?".
    for (usize open = types.rfind('<'); open != std::string::npos; open = types.rfind('<')) {
        const usize end = std::min(types.find('>', open), types.size());
        const usize begin = types.substr(0, open).find_last_of("(<, ") + 1;  // 0 when there is nothing
        const auto name = types.substr(begin, open - begin);
        const auto inner = types.substr(open + 1, end - open - 1);
        const auto text = name.ends_with("optional") ? inner + "?"
                          : name.ends_with("vector") ? "list of " + inner
                          : name.ends_with("map")    ? "table of " + inner.substr(inner.find(", ") + 2)
                          : name.ends_with("_ptr")   ? "shared " + inner
                                                     : name;
        types.replace(begin, end + 1 - begin, text);
    }
    return types;
}

/// The names in C++ and in scripts of the class of an object, or of the class itself. Null for everything else.
const TypeNames::value_type* classOf(lua_State* L, int index) {
    if (luaL_getmetafield(L, index, "__type") == 0) {
        return nullptr;
    }
    const auto type = sol::stack::pop<sol::object>(L);
    const auto name = typeOf(type) == sol::type::table ? type.as<sol::table>().raw_get<sol::object>("name") : sol::object{};
    const auto& names = Lua::of(L).typeNames();
    const auto it = typeOf(name) == sol::type::string ? names.find(name.as<std::string>()) : names.end();
    return it != names.end() ? &*it : nullptr;
}

/// The C++ function that has raised an error
struct Raiser {
    lua_State* thread = nullptr;  // Maybe a coroutine. That one is dead, so nothing may be called there.
    lua_Debug info{};
};

/// Nothing when it is none of ours. Ours have upvalues. error() and assert() have none, and they pass on what a script has written.
std::optional<Raiser> findRaiser(lua_State* L) {
    Raiser ret{.thread = L};
    int level = 1;  // The message handler is in front of it.
    while (lua_checkstack(ret.thread, 2) != 0 && lua_getstack(ret.thread, level, &ret.info) != 0 && lua_getinfo(ret.thread, "Snuf", &ret.info) != 0) {
        lua_State* coroutine = nullptr;
        const bool is_ours = ret.info.nups > 0 && std::strcmp(ret.info.what, "C") == 0;
        if (is_ours && lua_getupvalue(ret.thread, -1, 1) != nullptr) {
            coroutine = lua_tothread(ret.thread, -1);
            lua_pop(ret.thread, 1);
        }
        lua_pop(ret.thread, 1);
        if (coroutine == nullptr) {
            return is_ours ? std::optional{ret} : std::nullopt;
        }
        ret.thread = coroutine;  // coroutine.wrap() has made this function. It only passes on the error of its coroutine.
        level = 0;
    }
    return std::nullopt;
}

/// Pushes an argument that the function has got. Returns false when there were not so many.
bool pushArgument(lua_State* L, const Raiser& function, int index) {
    if (lua_getlocal(function.thread, &function.info, index) == nullptr) {
        return false;
    }
    lua_xmove(function.thread, L, 1);
    return true;
}

/// Nothing when there were not so many
sol::object argument(lua_State* L, const Raiser& function, int index) {
    return pushArgument(L, function, index) ? sol::stack::pop<sol::object>(L) : sol::object{};
}

/// The class of the first argument, see classOf().
const TypeNames::value_type* classOfFirst(lua_State* L, const Raiser& function) {
    if (!pushArgument(L, function, 1)) {
        return nullptr;
    }
    const auto* const type = classOf(L, lua_gettop(L));
    lua_pop(L, 1);
    return type;
}

/// All arguments, like (1, "a")
std::string givenArguments(lua_State* L, const Raiser& function) {
    std::vector<std::string> given;
    for (int i = 1; pushArgument(L, function, i); ++i) {
        given.push_back(describe(sol::stack::get<sol::object>(L)));
        if (lua_istable(L, -1) && luaL_getmetafield(L, -1, "__call") != 0) {
            given.clear();  // Vec2f(1, 2) calls the table Vec2f. What is in front of it comes from sol2.
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    given.resize(given.empty() ? 0 : given.size() - 1);  // The last one is the message.
    return fmt::format("({})", fmt::join(given, ", "));
}

/// What a script calls this function: dot, + or x. Nothing when Lua does not know it.
std::string nameOf(lua_State* L, const Raiser& function, bool needs_object) {
    std::string name = function.info.name != nullptr ? function.info.name : "";
    for (const auto& [metamethod, sign] : {std::pair{"__add", "+"}, {"__sub", "-"}, {"__mul", "*"}, {"__div", "/"}, {"__unm", "-"}}) {
        if (name == metamethod) {
            return sign;
        }
    }
    if (name != READ && name != WRITE) {
        return name;
    }
    // v.x or Vec2f.x. A function that __index of a script has called with "return f()" has this name too.
    const auto key = argument(L, function, 2);
    const bool is_member = typeOf(argument(L, function, 1)) == sol::type::userdata || (needs_object && classOfFirst(L, function) != nullptr);
    return is_member && typeOf(key) == sol::type::string ? key.as<std::string>() : "";
}

/// stack index 2, expected number, received string: ... (bad argument into 'float(const glm::vec<2, float> &, float)')
std::string explainWrongType(lua_State* L, const Raiser& function, const std::string& name, std::string_view text) {
    int index = 0;
    std::from_chars(text.data() + WRONG_TYPE.size(), text.data() + text.size(), index);
    const auto given = text.contains("received no value") ? std::string{"nothing"} : describe(argument(L, function, index));
    auto types = argumentTypes(text, Lua::of(L).typeNames());
    if (function.info.name != nullptr && function.info.name == WRITE) {
        return fmt::format("{} cannot be {}, it is a {}", name, given, types);
    }
    if (std::string_view{function.info.namewhat} == "method") {
        // a:f(b) is a.f(a, b), but nobody counts like this. Only a lambda names the object too.
        --index;
        const auto* const type = classOfFirst(L, function);
        const auto object = (type != nullptr ? type->second : sol::type_name(L, typeOf(argument(L, function, 1)))) + ", ";
        types.erase(0, types.starts_with(object) ? object.size() : 0);
    }
    if (index == 0) {
        return fmt::format("{} takes no object, write .{}() and not :{}()", name, name, name);
    }
    return fmt::format("argument {} of {} cannot be {}, it takes ({})", index, name, given, types);
}

/// sol2 talks about C++ types and positions on the stack. This says the same in the words of the script.
std::string explain(lua_State* L, std::string_view message) {
    const usize at = std::min(message.find(SOL), message.find(WRONG_TYPE));
    const auto function = at != std::string_view::npos ? findRaiser(L) : std::nullopt;
    if (!function) {
        return std::string{message};
    }
    const auto place = message.substr(0, at);
    const auto text = message.substr(at);
    const bool needs_object = text.contains("'self'");
    const auto known_name = nameOf(L, *function, needs_object);
    const auto name = known_name.empty() ? "this function" : known_name;
    if (text.starts_with(WRONG_TYPE)) {
        return fmt::format("{}{}", place, explainWrongType(L, *function, name, text));
    }
    if (text.contains("no matching function")) {
        return fmt::format("{}wrong arguments for {}: {}", place, name, givenArguments(L, *function));
    }
    const std::string_view lua_name = function->info.name != nullptr ? function->info.name : "";
    if (needs_object) {
        const bool is_member = lua_name == READ || lua_name == WRITE;
        const auto example = known_name.empty() ? "" : fmt::format(", like object{}{}{}", is_member ? "." : ":", name, is_member ? "" : "()");
        return fmt::format("{}{} needs an object{}", place, name, example);
    }
    if (lua_name == WRITE) {
        return fmt::format("{}{} of {} cannot be changed, make a new one", place, name, describe(argument(L, *function, 1)));
    }
    return fmt::format("{}{}", place, text.substr(SOL.size()));
}

void pushErrorWithoutText(lua_State* L) {
    pushText(L, fmt::format("error with {} instead of a text", describe(sol::object{L, 1})));
}

void pushTraceback(lua_State* L, std::string_view message) {
    auto text = explain(L, message);
    lua_Debug info{};
    for (int level = 0; text.starts_with(SHORTENED) && lua_getstack(L, level, &info) != 0; ++level) {
        lua_getinfo(L, "S", &info);
        text = withWholeName(text, fileOf(info.source));
    }
    // Every coroutine.wrap() on the way adds its place, and an endless recursion has many of them.
    const auto first = text.substr(0, hasPlace(text) ? text.find(": ") + 2 : 0);
    while (!first.empty() && text.starts_with(first + first)) {
        text.erase(0, first.size());
    }
    // "return f()" leaves no trace of the line, so it is the one before, or only the file.
    if (const auto place = currentPlace(L).prefix(); !hasPlace(text) && !text.starts_with(place)) {
        text.insert(0, place);
    }
    pushWithStack(L, text);
}

void pushUnknownMember(lua_State* L) {
    const auto* const type = classOf(L, 1);
    std::vector<std::string> names;
    if (type != nullptr) {
        luaL_getmetatable(L, ("sol." + type->first).c_str());  // The class itself does not know its names, but its objects do.
        names = namesIn(L, lua_gettop(L));
        std::erase_if(names, [](const auto& name) { return name.starts_with("class_"); });  // sol2 adds class_check and class_cast.
    }
    const auto key = sol::stack::get<sol::object>(L, 2);
    const auto match = typeOf(key) == sol::type::string ? detail::suggest(key.as<std::string>(), names) : std::string{};
    pushText(L, fmt::format("{}{} has no {}{}", currentPlace(L).prefix(), type != nullptr ? "A " + type->second : "This object", describe(key), match));
}

void pushWrittenMember(lua_State* L) {
    const auto* const type = classOf(L, 1);
    if (type == nullptr || !lua_istable(L, 1)) {
        pushUnknownMember(L);
        return;
    }
    const auto name = describe(sol::stack::get<sol::object>(L, 2));
    pushText(L, fmt::format("{}{} of {} cannot be changed, because everybody uses it", currentPlace(L).prefix(), name, type->second));
}

/// Whether a script has called this, and not C++.
bool isFromScript(lua_State* L) {
    lua_Debug info{};
    return lua_getstack(L, 1, &info) != 0 && lua_getinfo(L, "S", &info) != 0 && std::strcmp(info.what, "C") != 0;
}

void pushUnknownGlobal(lua_State* L) {
    const auto name = sol::stack::get<std::string>(L, 2);
    auto names = namesIn(L, 1);
    names.emplace_back(Words::DATA);
    pushText(L, fmt::format("{}there is no global \"{}\"{}", currentPlace(L).prefix(), name, detail::suggest(name, names)));
}

void pushWrittenGlobal(lua_State* L) {
    pushText(L, fmt::format("{}{} is not a local variable, and files cannot change global ones", currentPlace(L).prefix(), toString(sol::object{L, 2})));
}
}  // namespace

TypeNames builtinTypeNames() {
    TypeNames names;
    const auto add = [&]<typename... Ts>(const char* name, sol::types<Ts...>) { (names.emplace(sol::detail::demangle<Ts>(), name), ...); };
    add("number", sol::types<f32, f64>{});
    add("whole number", sol::types<i8, u8, i16, u16, i32, u32, i64, u64>{});
    add("boolean", sol::types<bool>{});
    add("string", sol::types<std::string, std::string_view>{});
    add("table", sol::types<sol::table>{});
    add("function", sol::types<Fn>{});
    add("any", sol::types<sol::object, sol::stack_object>{});
    return names;
}

std::string Place::prefix() const {
    return line > 0 ? fmt::format("{}:{}: ", file, line) : file.empty() ? file : file + ": ";
}

Place currentPlace(lua_State* L) {
    lua_Debug info{};
    bool is_called = false;  // By the function that follows
    for (int level = 0; lua_getstack(L, level, &info) != 0 && lua_getinfo(L, "Slf", &info) != 0; ++level) {
        const lua_CFunction function = lua_tocfunction(L, -1);
        lua_pop(L, 1);
        if (info.currentline > 0 && !isInternal(info)) {
            return {.file = fileOf(info.source), .line = info.currentline};
        }
        if (is_called && (function == &Lua::requireFromLua || function == &Lua::tryRequireFromLua || function == &Lua::requireAllFromLua)) {
            break;  // The file behind this one only waits.
        }
        is_called = is_called || function != &addTraceback;
    }
    // A file that ends with "return f()" leaves no trace of this line.
    const auto& running = Lua::of(L).running_;
    return {.file = running.empty() ? std::string{} : running.back().file};
}

bool hasPlace(std::string_view message) {
    const usize colon = message.find(':');
    const usize end = colon == std::string_view::npos ? colon : message.find_first_not_of("0123456789", colon + 1);
    return end != std::string_view::npos && end > colon + 1 && message[end] == ':';
}

std::string fileOf(const char* source) {
    return source + (*source == '@' || *source == '=' ? 1 : 0);
}

std::string withWholeName(std::string_view message, std::string_view file) {
    const usize end = message.find(':');
    const bool is_part =
        message.starts_with(SHORTENED) && end != std::string_view::npos && file.ends_with(message.substr(SHORTENED.size(), end - SHORTENED.size()));
    return fmt::format("{}{}", is_part ? file : "", is_part ? message.substr(end) : message);
}

void pushText(lua_State* L, std::string_view text) {
    const usize size = text.size();  // The function below is a macro of sol2, which uses this twice.
    lua_pushlstring(L, text.data(), size);
}

void pushWithStack(lua_State* L, const std::string& message) {
    if (message.contains(TRACE)) {
        pushText(L, message);
    } else {
        luaL_traceback(L, L, message.c_str(), 1);
    }
}

int addTraceback(lua_State* L) {
    if (lua_isstring(L, 1) == 0) {
        if (luaL_getmetafield(L, 1, "__tostring") != 0) {
            lua_pushvalue(L, 1);
            std::ignore = lua_pcall(L, 1, 1, 0);  // Its own mistake is a message too.
        } else {
            pushErrorWithoutText(L);
        }
    }
    usize size = 0;
    const char* const text = lua_tolstring(L, lua_gettop(L), &size);
    const std::string_view message = text != nullptr ? std::string_view{text, size} : "error without a text";
    // One that comes through several calls is complete already.
    if (message.contains(TRACE)) {
        pushText(L, message);
    } else {
        pushTraceback(L, message);
    }
    return 1;
}

int readUnknownMember(lua_State* L) {
    pushUnknownMember(L);
    return lua_error(L);
}

int writeUnknownMember(lua_State* L) {
    pushWrittenMember(L);
    return lua_error(L);
}

int readUnknownGlobal(lua_State* L) {
    if (!isFromScript(L) || lua_type(L, 2) != LUA_TSTRING) {
        return 0;
    }
    if (lua_tostring(L, 2) == Words::DATA) {
        return Lua::of(L).pushData(L) ? 1 : lua_error(L);
    }
    pushUnknownGlobal(L);
    return lua_error(L);
}

int writeGlobal(lua_State* L) {
    pushWrittenGlobal(L);
    return lua_error(L);
}
}  // namespace mle::lua

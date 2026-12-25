#include "TableReader.h"

#include <algorithm>
#include <iterator>
#include <tuple>
#include <utility>

#include "KeyIndex.h"
#include "Lua.h"
#include "mle/core/Logger.h"
#include "mle/utils/String.h"

namespace mle::lua {
namespace {
constexpr usize MAX_PARENTS = 32;
constexpr usize MAX_DEPTH = 50;
constexpr int SLOTS = 50;            // That one struct needs on the stack of Lua, with the maps in it
constexpr usize MAX_MISTAKES = 200;  // Each one takes time, and nobody reads more. When their files are left out, the next ones turn up.

/// Puts the value of a key on top of the table that has it: the one on top of the stack, or one that this one inherits from. Returns false
/// when none has it.
bool findKey(lua_State* L, std::string_view key) {
    const auto position_r = strTo<int>(key.starts_with('[') ? key.substr(1, key.size() - 2) : "");
    for (usize i = 0; i < MAX_PARENTS && lua_istable(L, -1); ++i) {
        if (position_r) {
            lua_pushinteger(L, *position_r);
        } else {
            pushText(L, key);
        }
        lua_rawget(L, -2);
        if (!lua_isnil(L, -1)) {
            return true;
        }
        lua_pop(L, 1);
        if (luaL_getmetafield(L, -1, "__index") == 0) {
            break;
        }
        lua_replace(L, -2);
    }
    return false;
}
}  // namespace

TableReader::TableReader(const sol::object& table, std::string name) :
    root_(this),
    value_(table),
    name_(std::move(name)) {
    if (table.valid()) {
        module_ = Lua::of(table.lua_state()).moduleOf(table);
    }
    if (typeOf(table) == sol::type::table) {
        table_ = table.as<sol::table>();
    }
}

TableReader::TableReader(TableReader& parent, const Place& place, sol::table table) :
    root_(parent.root_),
    parent_(&parent),
    depth_(parent.depth_ + 1),
    place_(place),
    table_(std::move(table)) {
}

sol::object TableReader::get(std::string_view key) {
    if (!table_.valid()) {
        return {};
    }
    known_keys_.emplace_back(key);

    lua_State* const L = table_.lua_state();
    const int top = lua_gettop(L);
    table_.push(L);
    sol::object ret = findKey(L, key) ? sol::object{L, -1} : sol::object{};
    lua_settop(L, top);
    return ret;
}

std::vector<std::string> TableReader::otherKeys() const {
    std::vector<std::string> ret;
    if (!table_.valid()) {
        return ret;
    }
    for (const auto& [key, _] : table_) {
        auto name = typeOf(key) == sol::type::string ? key.as<std::string>() : fmt::format("[{}]", describe(key));
        if (!std::ranges::contains(known_keys_, name)) {
            ret.push_back(std::move(name));
        }
    }
    // Lua has them in another order each time. Here the names come first, and then "[2]" in front of "[10]".
    std::ranges::sort(ret, {}, [](const std::string& name) { return std::tuple{name.starts_with('[') ? name.size() : 0, std::string_view{name}}; });
    return ret;
}

void TableReader::checkOtherKeys() {
    if (other_keys_allowed_) {
        return;
    }
    for (const auto& name : otherKeys()) {
        if (root_->mistakes_.size() >= MAX_MISTAKES / 2) {
            return;  // The other half is for real mistakes.
        }
        const auto suggestion = name.starts_with('[') ? "" : detail::suggest(name, known_keys_);
        report({.parent = &place_, .key = name}, "nothing reads this key" + suggestion).is_harmless = true;
    }
}

bool TableReader::isEndless(const sol::table& table) const {
    for (const auto* reader = this; reader->parent_ != nullptr; reader = reader->parent_) {
        if (reader->table_.pointer() == table.pointer()) {
            return true;
        }
    }
    return depth_ == MAX_DEPTH || !Lua::hasStack(table.lua_state(), SLOTS);
}

std::string TableReader::pathOf(const Place& place) {
    if (place.parent == nullptr) {
        return {};
    }
    const auto parent = pathOf(*place.parent);
    return place.index != 0 ? fmt::format("{}[{}]", parent, place.index) : joinPath(parent, place.key);
}

TableReader::Mistake& TableReader::report(const Place& place, std::string_view text) {
    if (root_->mistakes_.size() == MAX_MISTAKES) {
        root_->mistakes_.pop_back();
    }
    return root_->mistakes_.emplace_back(Mistake{.path = pathOf(place), .text = std::string{text}});
}

bool TableReader::checkKind(const Place& place, const std::string& name, const char* kind) {
    const auto things = root_->table_.raw_get<sol::object>(kind);
    std::vector<std::string> names;
    if (typeOf(things) == sol::type::table) {
        if (things.as<sol::table>().raw_get<sol::object>(name).valid()) {
            return true;
        }
        for (const auto& [key, _] : things.as<sol::table>()) {
            names.push_back(typeOf(key) == sol::type::string ? key.as<std::string>() : std::string{});
        }
    }
    report(place, fmt::format("there is no {} \"{}\"{}", kind, name, detail::suggest(name, names))).thing = joinPath(kind, name);
    return false;
}

bool TableReader::finish() {
    if (value_.lua_state() == nullptr) {
        MLE_E("{}: expected a table, got nil", name_);
        return false;
    }
    auto mistakes = std::exchange(mistakes_, {});
    if (mistakes.empty() && found_.empty()) {
        return false;
    }
    if (!mistakes.empty()) {
        findFiles(mistakes);
    }
    std::set<std::string> guilty;
    for (const auto& mistake : mistakes) {
        // Whoever uses a thing has done nothing wrong when somebody else has removed it.
        if (!mistake.is_harmless && mistake.thing.empty()) {
            guilty.insert(mistake.file);
        }
    }
    auto& lua = Lua::of(value_.lua_state());
    const auto is_in = [](const auto& files) { return [&files](const Mistake& mistake) { return files.contains(mistake.file); }; };
    if (const auto dropped = lua.dropFiles(guilty); !dropped.empty()) {
        std::ranges::copy_if(mistakes, std::back_inserter(found_), is_in(dropped));
        if (!wrong_.empty()) {
            maybe_.push_back(std::move(wrong_));
        }
        wrong_ = dropped;
        return true;
    }
    if (!maybe_.empty()) {
        // Without the files of the last round everything is right, so they are the wrong ones. Those from the round before get another try.
        lua.useAgain(maybe_.back());
        std::erase_if(found_, is_in(maybe_.back()));
        maybe_.pop_back();
        wrong_.clear();
        return true;
    }
    std::set<std::string> left_out;
    std::ranges::transform(found_, std::inserter(left_out, left_out.end()), &Mistake::file);
    std::ranges::move(mistakes, std::back_inserter(found_));
    std::ranges::stable_sort(found_, {}, &Mistake::path);  // Lua has its keys in another order each time.
    // First what matters most, because a mod with many mistakes does not get a place for all of them.
    std::ranges::for_each(left_out, [&](const auto& file) { lua.reportError(fmt::format("{} is not used because of these mistakes", file)); });
    std::ranges::for_each(found_, [&](const auto& mistake) { lua.reportError(mistake.text); });
    lua.markFailed(module_);
    return false;
}

void TableReader::findFiles(std::vector<Mistake>& mistakes) const {
    lua_State* const L = value_.lua_state();
    auto& lua = Lua::of(L);
    std::vector<Origin> origins;
    std::map<std::string, std::set<std::string>> paths;  // Of each module
    for (const auto& mistake : mistakes) {
        const auto& origin = origins.emplace_back(originOf(mistake.path));
        paths[origin.module].insert({origin.path, origin.table});
        if (!mistake.thing.empty()) {
            paths[module_].insert(mistake.thing);
        }
    }
    std::map<std::string, std::map<std::string, std::vector<Lua::Change>>> histories;
    for (const auto& [module, its_paths] : paths) {
        if (!module.empty()) {
            histories[module] = lua.history(module, its_paths);
        }
    }
    for (usize i = 0; i < mistakes.size(); ++i) {
        auto& mistake = mistakes[i];
        const auto& origin = origins[i];
        const auto& changes = histories[origin.module][mistake.is_rule ? origin.table : origin.path];
        const auto& table = histories[origin.module][origin.table];
        // The last one who has changed the value is to blame, or the one who has made the table when the value was never there.
        mistake.file = !changes.empty() ? changes.back().file : !table.empty() ? table.front().file : "";
        const auto place = mistake.file.empty() ? currentPlace(L).prefix() : lua.whereIs(origin.path, mistake.file) + ": ";
        const auto path = fmt::format("{}{}{}", name_, name_.empty() || mistake.path.empty() || mistake.path.starts_with('[') ? "" : ".", mistake.path);
        if (!mistake.thing.empty()) {
            if (const auto& thing = histories[module_][mistake.thing]; !thing.empty()) {
                mistake.text = fmt::format("there is no {} any more, because of {}", mistake.thing, thing.back().file);
            } else {
                mistake.thing.clear();  // Nobody has removed it, it was never there.
            }
        }
        mistake.text = fmt::format("{}{}{}{}", place, path, path.empty() ? "" : ": ", mistake.text);
    }
}

TableReader::Origin TableReader::originOf(std::string_view path) const {
    lua_State* const L = value_.lua_state();
    const auto& lua = Lua::of(L);
    const auto names = splitPath(path);
    Origin ret{.module = module_};
    usize first = 0;
    const auto look_at = [&](int table, usize name) {
        auto module = lua_istable(L, table) ? lua.moduleOf(sol::table{L, table}) : std::string{};
        if (!module.empty()) {
            ret.module = std::move(module);
            first = name;
        }
    };
    const int top = lua_gettop(L);
    value_.push(L);
    look_at(-1, 0);
    for (usize i = 0; i < names.size() && findKey(L, names[i]); ++i) {
        look_at(-2, i);  // It may inherit the value from the table of another module.
        if (i + 1 < names.size()) {
            look_at(-1, i + 1);
        }
    }
    lua_settop(L, top);
    for (usize i = first; i < names.size(); ++i) {
        ret.table = ret.path;
        ret.path = joinPath(ret.path, names[i]);
    }
    return ret;
}

void TableReader::reportLimits(const Place& place, std::string_view got, const Limits& limits) {
    constexpr Limits NONE;
    const auto expected = limits.max == NONE.max   ? fmt::format("at least {}", limits.min)
                          : limits.min == NONE.min ? fmt::format("at most {}", limits.max)
                                                   : fmt::format("a number from {} to {}", limits.min, limits.max);
    report(place, fmt::format("expected {}, got {}", expected, got));
}
}  // namespace mle::lua

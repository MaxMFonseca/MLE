#include <algorithm>
#include <array>
#include <map>
#include <random>
#include <ranges>
#include <set>

#include "World.h"

/// Twenty modules that use each other in every way, in a game with three mods. After random changes of their files, everything that Lua can
/// reach is the same as after a new start.

namespace {
constexpr usize COUNT = 20;
constexpr usize FIRST_OPTIONAL = 16;  // Their files may be gone for good.
const std::vector<std::string> LAYERS{"game", "user/mods/alice", "user/mods/bob", "user/mods/carl"};

bool writesData(usize i) {
    return i % 5 == 3;
}
std::string nameOf(usize i) {
    return fmt::format("{}/m{:02}", writesData(i) ? "data" : "lib", i);
}

/// What is in the files. A module only needs those with higher numbers.
class RandomCode {
  public:
    explicit RandomCode(u32 seed) :
        random_(seed) {}

    usize below(usize n) { return random_() % n; }
    bool oneIn(usize n) { return below(n) == 0; }

    /// Works when everything works that it needs.
    std::string module(usize i) {
        std::string code;
        std::string needs;
        std::string values;  // What the others have while this file runs
        for (usize other = i + 1; other < COUNT; ++other) {
            if (oneIn(4)) {
                code += fmt::format("local r{0:02} = {1}(\"{2}\")\n", other, other < FIRST_OPTIONAL ? "require" : "try_require", nameOf(other));
                needs += fmt::format("r{0:02} = r{0:02}, ", other);
                values += fmt::format("r{0:02} = type(r{0:02}) == \"table\" and r{0:02}.v or r{0:02}, ", other);
            }
        }
        const usize v = ++number_;
        if (writesData(i)) {
            return fmt::format("{}Data.thing.m{:02} = {{ v = {}, list = {{ {{ deep = {} }} }}, values = {{ {} }} }}\n", code, i, v, v, values);
        }
        const usize kind = i < 2 ? COUNT : below(12);
        if (kind == 0) {
            return fmt::format("{}return {}\n", code, v);
        }
        if (kind == 1) {
            return fmt::format("{}return function() return {}, {{ {} }} end\n", code, v, needs);
        }
        if (kind == 2 && i + 1 < FIRST_OPTIONAL) {
            return fmt::format("{}return require(\"{}\")\n", code, nameOf(i + 1));  // The table of another one
        }
        code += fmt::format("local M = {{ v = {}, list = {{ {{ deep = {} }} }}, needs = {{ {} }}, values = {{ {} }}, x = {{}} }}\n", v, v, needs, values);
        code += fmt::format("M.__index = M\nfunction M.get() return M, {{ {} }} end\n", needs);
        for (const auto* line : {
                 "M.x.child = { parent = M, up = { M, [M] = 5 } }\n",
                 "M.x.object = setmetatable({ own = 1 }, M)\n",
                 "local function helper() return M end\nM.x.helper = helper\n",
                 "M.x.bound = (function(o) return function() return o end end)(M)\n",
                 "M.x.new_task = coroutine.create(function() return M end)\n",
                 "M.x.task = coroutine.wrap(function(o) local mine = { o } coroutine.yield(mine) end)\nM.x.task(M)\n",
                 "setmetatable(M, { __call = function() return M end, __eq = function() return true end })\n",
             }) {
            code += oneIn(3) ? line : "";
        }
        code += i < 2 ? "M.x.all = require_all(\"data\")\n" : "";
        return code + "return M\n";
    }

    /// Changes this module or another one.
    std::string patch(usize i) {
        const auto self = writesData(i) ? fmt::format("Data.thing.m{:02}", i) : fmt::format("require(\"{}\")", nameOf(i));
        const auto any = [&] { return fmt::format("require(\"{}\")", nameOf(i + 1 < FIRST_OPTIONAL ? i + 1 + below(FIRST_OPTIONAL - i - 1) : i)); };
        const auto other = any();
        switch (below(6)) {
            case 0:
                return fmt::format("{}.v = {}\n", self, ++number_);
            case 1:
                return fmt::format("local M = {}\nM.list[2] = {{ up = M.list, v = {} }}\n", self, ++number_);
            case 2:
                return fmt::format("local o = {}\no.v = (o.v or 0) + 1\n", other);
            case 3:
                return fmt::format(
                    "local o = {}\nreturn {{ v = o.v, list = {{ o }}, needs = 1, values = 2, x = 3, __index = 4, get = function() return o end }}\n", self);
            case 4:
                return fmt::format("{}.v = -1\n{}.v = -1\n{}.v = -1\nerror(\"no\")\n", self, other, any());
            default:
                return "oops";
        }
    }

    std::string broken(usize i) {
        const std::vector<std::string> codes{"return { v = ", "local M = {}\nM.x.y = 5\nreturn M\n", "local M = {}\n",
                                             fmt::format("require(\"{}\")\n", nameOf(below(i + 1)))};  // Maybe a circle
        return module(i).insert(0, codes[below(codes.size())]);
    }

  private:
    std::mt19937 random_;
    usize number_ = 0;
};

/// Everything that can be reached from a value, as a text. The same table always gets the same number.
std::string dump(Lua& lua, const std::string& module) {
    constexpr const char* CODE = R"lua(
local debug, function_of, value = ...
local lines, numbers, count = {}, {}, 0
local show

local function add(name, inner)
	lines[#lines + 1] = type(name) == "table" and "a table" or tostring(name)
	show(inner)
end

function show(v)
	local kind = type(v)
	if kind ~= "table" and kind ~= "function" and kind ~= "thread" then
		lines[#lines] = lines[#lines] .. " " .. tostring(v)
		return
	end
	if numbers[v] then
		lines[#lines] = lines[#lines] .. " #" .. numbers[v]
		return
	end
	count = count + 1
	numbers[v] = count
	lines[#lines] = lines[#lines] .. (" %s #%d {"):format(kind, count)
	if kind == "table" then
		local keys = {}
		for key in next, v do
			keys[#keys + 1] = key
		end
		table.sort(keys, function(a, b)
			return (type(a) == "table" and "" or tostring(a)) < (type(b) == "table" and "" or tostring(b))
		end)
		for _, key in ipairs(keys) do
			if type(key) == "table" then
				add("key", key)
			end
			add(key, rawget(v, key))
		end
	elseif kind == "function" then
		for i = 1, math.huge do
			local name, inner = debug.getupvalue(v, i)
			if not name then
				break
			end
			add(name, inner)
		end
	else
		add("function", function_of(v))
		for i = 1, debug.getinfo(v, 1, "f") and math.huge or 0 do
			local name, inner = debug.getlocal(v, 1, i)
			if not name then
				break
			end
			add(name, inner)
		end
	end
	add("metatable", debug.getmetatable(v))
	lines[#lines + 1] = "}"
end

add("value", value)
return table.concat(lines, "\n")
)lua";
    const lua_CFunction function_of = [](lua_State* L) {
        lua_State* const coroutine = lua_tothread(L, 1);
        if (lua_status(coroutine) != 0 || lua_gettop(coroutine) == 0) {
            return 0;
        }
        lua_pushvalue(coroutine, 1);
        lua_xmove(coroutine, L, 1);
        return 1;
    };
    const auto value_r = lua.require(module);
    if (!value_r) {
        return "error";
    }
    const auto debug = lua.sol_.require("debug", luaopen_debug, false);
    lua.setGlobal("debug", sol::nil);
    const sol::protected_function code = lua.sol_.load(CODE);
    const auto text = code(debug, function_of, *value_r);
    EXPECT_TRUE(text.valid()) << text.get<sol::error>().what();
    return text.valid() ? text.get<std::string>() : "";
}

std::string errorsOf(const Lua& lua) {
    std::set<std::string> lines;
    for (const auto& error : lua.errors()) {
        // The names of a circle begin with the file that was the first, and that one may be another one in a reload.
        lines.insert(error.contains("a module requires itself") ? "a circle" : error.substr(0, error.find('\n')));
    }
    return fmt::format("{}", fmt::join(lines, "\n"));
}

class RandomModules {
  public:
    explicit RandomModules(u32 seed) :
        code_(seed) {
        for (usize i = 0; i < COUNT; ++i) {
            change(LAYERS[0], i, ".lua", code_.module(i));
        }
        for (const auto& mod : LAYERS | std::views::drop(1)) {
            world_.write(mod + "/mod.txt", fmt::format("id = {}\nversion = 1.0\n", mod.substr(mod.rfind('/') + 1)));
        }
        world_.start();
        requireRoots(*world_.lua);
        holdFirstTables();
    }

    void changeSomeFiles() {
        for (usize n = 1 + code_.below(4); n > 0; --n) {
            const usize i = code_.below(COUNT);
            const auto& layer = LAYERS[code_.below(LAYERS.size())];
            const bool is_gone = code_.oneIn(layer == LAYERS[0] ? 4 : 2);
            if (code_.oneIn(2)) {
                change(layer, i, ".patch.lua", is_gone ? "" : code_.patch(i));
                continue;
            }
            const bool is_broken = is_gone || code_.oneIn(4);
            change(layer, i, ".lua", is_gone ? "" : is_broken ? code_.broken(i) : code_.module(i));
            if (layer == LAYERS[0] && is_broken) {
                broken_.insert(i);
            } else if (layer == LAYERS[0]) {
                broken_.erase(i);
            }
        }
        update();
    }
    /// Mods may stay broken. When a file of the game is broken, everything stays as it was, and a new start could not know that.
    void repairGame() {
        for (const usize i : std::exchange(broken_, {})) {
            if (i >= FIRST_OPTIONAL && code_.oneIn(2)) {
                broken_.insert(i);  // It stays away, for everybody.
                std::ranges::for_each(LAYERS, [&](const auto& layer) { change(layer, i, ".lua", ""); });
            } else {
                change(LAYERS[0], i, ".lua", code_.module(i));
            }
        }
        update();
    }
    void compareWithNewStart() {
        Lua fresh;
        fresh.init();
        requireRoots(fresh);
        for (const usize i : ROOTS) {
            ASSERT_EQ(dump(*world_.lua, nameOf(i)), dump(fresh, nameOf(i))) << history_;
        }
        if (fresh.errors().size() < 16) {  // Only the first ones of each mod are kept.
            ASSERT_EQ(errorsOf(*world_.lua), errorsOf(fresh)) << history_;
        }
        for (const auto& [name, first] : first_tables_) {
            const auto module = world_.lua->modules_.find(name);
            if (module != world_.lua->modules_.end() && hasOwnTable(module->first, module->second)) {
                ASSERT_EQ(module->second.value.object.pointer(), first.pointer()) << name << " is another table for whoever holds it\n" << history_;
            }
        }
        history_.clear();
    }

  private:
    static constexpr std::array<usize, 2> ROOTS{0, 1};

    static void requireRoots(Lua& lua) {
        std::ranges::for_each(ROOTS, [&](usize i) { std::ignore = lua.require(nameOf(i)); });
    }

    /// Without code, the file is gone.
    void change(const std::string& layer, usize i, const std::string& end, const std::string& code) {
        const auto file = fmt::format("{}/{}{}", layer, nameOf(i), end);
        history_ += fmt::format("--- {}\n{}\n", file, code.empty() ? "is gone" : code);
        if (code.empty()) {
            world_.remove(file);
        } else {
            world_.write(file, code);
        }
    }
    void update() {
        history_ += "--- reload\n";
        world_.update();
        holdFirstTables();
    }
    [[nodiscard]] bool hasOwnTable(const std::string& name, const Lua::Module& module) const {
        const auto& value = module.value.object;
        return !module.stale && value.valid() && value.get_type() == sol::type::table && world_.lua->moduleOf(value.as<sol::table>()) == name;
    }
    /// Like a part of the game that has required it once
    void holdFirstTables() {
        for (const auto& [name, module] : world_.lua->modules_) {
            if (hasOwnTable(name, module)) {
                first_tables_.emplace(name, module.value.object);
            }
        }
    }

    RandomCode code_;
    World world_;
    std::set<usize> broken_;                           // Files of the game that are broken or gone
    std::map<std::string, sol::object> first_tables_;  // The state has to live longer.
    std::string history_;
};
}  // namespace

/// Every round of --gtest_repeat has other files.
TEST(RandomModules, LiveReloadIsLikeANewStart) {
    static u32 seed = 0;
    RandomModules modules{++seed};
    for (int i = 0; i < 100 && !HasFatalFailure(); ++i) {
        modules.changeSomeFiles();
        if (i % 3 == 0) {
            modules.repairGame();
            modules.compareWithNewStart();
        }
    }
}

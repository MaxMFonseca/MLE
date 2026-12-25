#include "Batch.h"

#include <algorithm>
#include <utility>

namespace mle::lua::detail {
namespace {
/// Gets the ffi library, which no script ever sees, and a function that makes a loop.
constexpr const char* SHARED = R"lua(
local ffi, new_loop = ...
local shared = {}
local types = {}

-- What all batches with these rows share. A name is for messages.
function shared.type_of(name, members)
	local declaration, names = {}, {}
	for i, member in ipairs(members) do
		declaration[i] = member.type .. " " .. member.name .. ";"
		names[i] = member.name
	end
	local key = name .. " " .. table.concat(declaration, " ")
	if not types[key] then
		local function unknown(_, wrong)
			error(("a %s has no \"%s\", only %s"):format(name, tostring(wrong), table.concat(names, ", ")), 2)
		end
		local function to_string(row)
			local texts = {}
			for i, member in ipairs(names) do
				texts[i] = member .. " = " .. tostring(row[member])
			end
			return name .. " { " .. table.concat(texts, ", ") .. " }"
		end
		local row = ffi.metatype("struct { " .. table.concat(declaration, " ") .. " }", {
			__index = unknown,
			__newindex = unknown,
			__tostring = to_string,
		})
		types[key] = { array = ffi.typeof("$[?]", row), sizes = {}, free = {} }
	end
	return types[key]
end

-- Rows are never freed, only used again: a script may have kept one, and reading it must not end the program.
function shared.take(type_of_rows, count)
	for i, rows in ipairs(type_of_rows.free) do
		if type_of_rows.sizes[rows] >= count then
			return table.remove(type_of_rows.free, i)
		end
	end
	local rows = type_of_rows.array(count)
	type_of_rows.sizes[rows] = count
	return rows
end

function shared.give_back(type_of_rows, rows)
	table.insert(type_of_rows.free, rows)
end

local loops = setmetatable({}, {
	__mode = "k",
	__index = function(loops, fn)
		loops[fn] = new_loop()
		return loops[fn]
	end,
})
function shared.run(fn, ...)
	return loops[fn](fn, ...)
end

return shared
)lua";

/// Each function gets a loop of its own. In one for all, the compiled code would go through those of all functions before, which takes
/// up to eight times as long.
constexpr std::string_view LOOP = R"lua(
return function(fn, place, rows, first, last, a, b, c, d, e, f, g, h)
	for i = first, last do
		place.row = i
		fn(rows[i], a, b, c, d, e, f, g, h)
	end
end
)lua";

int newLoop(lua_State* L) {
    if (luaL_loadbufferx(L, LOOP.data(), LOOP.size(), "=mle", "t") != 0) {
        return lua_error(L);
    }
    lua_call(L, 0, 1);
    return 1;
}

/// The functions above. A state makes them for its first batch.
sol::main_table sharedOf(Lua& lua) {
    constexpr const char* KEY = "mle.batch";
    lua_State* const L = lua.createTable().lua_state();
    sol::table registry = sol::state_view{L}.registry();
    if (const auto shared = registry.raw_get<sol::object>(KEY); shared.valid()) {
        return shared.as<sol::main_table>();
    }
    // A number like 1LL in a script has opened it already.
    auto loaded = registry.raw_get<sol::table>("_LOADED");
    if (!loaded.raw_get<sol::object>("ffi").valid()) {
        lua_pushcfunction(L, luaopen_ffi);
        lua_call(L, 0, 0);
    }
    const auto make_shared = sol::state_view{L}.load(SHARED, "=mle", sol::load_mode::text).get<sol::protected_function>();
    const sol::main_table shared = make_shared(loaded.raw_get<sol::object>("ffi"), &newLoop);
    registry.raw_set(KEY, shared);
    return shared;
}
}  // namespace

BatchMemory::BatchMemory(Lua& lua, const std::string& type, std::span<const BatchMember> members, usize row_size) {
    auto list = lua.createTable();
    // LuaJIT places the members like C++. So they only have to be the same ones.
    usize end = 0;
    usize largest = 0;
    for (const BatchMember& member : members) {
        end += (member.size - (end % member.size)) % member.size;
        MLE_CHECK(member.offset == end, "lua::Batch: {} has another member before \"{}\" than the list", type, member.name);
        end += member.size;
        largest = std::max(largest, member.size);
        auto entry = lua.createTable();
        entry["name"] = member.name;
        entry["type"] = member.type;
        list.add(entry);
    }
    MLE_CHECK(row_size - end < largest, "lua::Batch: the last members of {} are not in the list", type);

    shared_ = sharedOf(lua);
    type_ = shared_["type_of"].get<sol::protected_function>()(type, list);
    run_ = shared_["run"].get<sol::main_protected_function>();
    place_ = lua.createTable();
}

BatchMemory::~BatchMemory() {
    giveBack();
}

void* BatchMemory::reserve(usize count) {
    if (count > capacity_) {
        giveBack();
        capacity_ = std::max(count, 2 * capacity_);
        rows_ = shared_["take"].get<sol::protected_function>()(type_, capacity_);
        lua_State* const L = rows_.lua_state();
        rows_.push(L);
        memory_ = const_cast<void*>(lua_topointer(L, -1));  // They are ours.
        lua_pop(L, 1);
    }
    return memory_;
}

void BatchMemory::reportError(const Fn& fn, std::string_view message) {
    // After "return f()" in the function, Lua only knows the line of our loop.
    if (message.starts_with("mle:")) {
        constexpr std::string_view END = ": ";
        message.remove_prefix(message.find(END) + END.size());
    }
    fn.reportError(std::string{message});
}

void BatchMemory::giveBack() {
    if (capacity_ > 0) {
        shared_["give_back"].get<sol::protected_function>()(type_, rows_);
    }
}
}  // namespace mle::lua::detail

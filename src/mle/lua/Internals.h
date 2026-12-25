#pragma once

namespace mle::lua {
/// The parts of the class Lua that are written in Lua. Gets three of the Words and two C++ functions, and returns a table with functions.
constexpr const char* INTERNALS = R"lua(
local DATA, DATA_MODULE, PATCH, has_stack, function_of = ...

-- Scripts lose some of these, and a line in the console can change all of them.
local debug, coroutine, math, string, table = debug, coroutine, math, string, table
local error, ipairs, next, pcall, rawequal, rawset, select, setmetatable, tostring, type, xpcall =
	error, ipairs, next, pcall, rawequal, rawset, select, setmetatable, tostring, type, xpcall
local getinfo, getupvalue, setupvalue = debug.getinfo, debug.getupvalue, debug.setupvalue
local internals = {}

-- LuaJIT only looks after its own stack. These functions call scripts from C, where an endless recursion would use up the one of the program.
function internals.check_calls(globals)
	local function checked(f)
		return function(...)
			if not has_stack() then
				error("stack overflow", 2)
			end
			return f(...) -- Like this, the messages of f have the name and the line of the script.
		end
	end
	string.format, string.gsub, table.sort = checked(string.format), checked(string.gsub), checked(table.sort)
	coroutine.resume = checked(coroutine.resume)
	local wrap = coroutine.wrap
	function coroutine.wrap(f)
		if type(f) ~= "function" then
			return wrap(f)
		end
		return checked(wrap(f))
	end
	-- The functions in the metatable of an object of C++ trust their arguments.
	local getmetatable = getmetatable
	function globals.getmetatable(value)
		return type(value) ~= "userdata" and getmetatable(value)
	end
	-- An error in the handler would call the handler again, until the stack is full.
	function globals.xpcall(f, handler, ...)
		if type(handler) ~= "function" then
			return xpcall(f, handler, ...)
		end
		return xpcall(f, function(message)
			return select(2, pcall(handler, message))
		end, ...)
	end
end

-- What a file writes into: Data.weapon.bow = { ... }
function internals.new_data()
	local function expected(kind)
		kind = type(kind) == "string" and kind or "weapon"
		error(("expected a line like %s.%s.my_%s = { ... }"):format(DATA, kind, kind), 3)
	end
	return setmetatable({}, {
		__index = function(data, kind)
			local things = setmetatable({}, {
				__index = function(_, name)
					error(("%s only has what this file writes, and that is no %s.%s. To change one, write a %s"):format(DATA, kind, tostring(name), PATCH), 2)
				end,
				__newindex = function(things, name, thing)
					if thing == nil then
						error(("%s.%s.%s is nil, so there is nothing to write"):format(DATA, kind, tostring(name)), 2)
					end
					rawset(things, type(name) == "string" and name or expected(kind), thing)
				end,
			})
			rawset(data, type(kind) == "string" and kind or expected(kind), things)
			return things
		end,
		__newindex = function(_, kind)
			expected(kind)
		end,
	})
end

-- The functions below have a list of what is still to do and do not call themselves, because a table can be nested deeper than calls can.

-- Tables are copied, functions and objects stay the same. The second value has all tables and functions that were in `value`.
function internals.copy(value)
	local copies, todo = {}, {}
	local function copy_of(old)
		if type(old) == "function" then
			copies[old] = old
		elseif type(old) == "table" and not copies[old] then
			copies[old] = {}
			todo[#todo + 1] = old
		end
		return copies[old] or old
	end
	local ret = copy_of(value)
	while #todo > 0 do
		local old = table.remove(todo)
		local new = copies[old]
		for key, inner in next, old do
			new[key] = copy_of(inner)
		end
		debug.setmetatable(new, debug.getmetatable(old)) -- setmetatable() does not work for all of them.
	end
	return ret, copies
end

-- Two things in Data may have been made from the same local table, or from one of another module. A change of one of them must not change
-- the other one, so each gets its own copy. The second value has a message for each function that still uses what was there before, because it
-- would never see a change.
function internals.take_data(data)
	local ret, messages = {}, {}
	local thing_of = {} -- Tables and functions, and the name of the thing that they are in
	for kind, things in next, data do
		ret[kind] = {}
		for name, thing in next, things do
			local path = kind .. "." .. name
			local copy, old_ones = internals.copy(thing)
			ret[kind][name] = copy
			for old in next, old_ones do
				if not thing_of[old] or path < thing_of[old] then
					thing_of[old] = path
				end
			end
		end
	end
	local todo, seen = {}, {}
	local function visit(f)
		if type(f) == "function" and not seen[f] then
			seen[f] = true
			todo[#todo + 1] = f
		end
	end
	for old in next, thing_of do
		visit(old)
	end
	while #todo > 0 do
		local f = table.remove(todo)
		for i = 1, math.huge do
			local name, value = getupvalue(f, i)
			if not name then
				break
			elseif thing_of[value] then
				local info, thing = getinfo(f, "S"), thing_of[value]
				messages[#messages + 1] =
					("%s:%d: this function does not see what others change in %s.%s, because it uses the local \"%s\". Take it from require(\"%s\").%s"):format(
						info.source:sub(2), info.linedefined, DATA, thing, name, DATA_MODULE, thing)
			else
				visit(value)
			end
		end
	end
	return ret, messages
end

local module_of = setmetatable({}, { __mode = "k" }) -- The name of the module for every table that one has returned
local table_of = setmetatable({}, { __mode = "v" }) -- The first table of every module. It gets the content of all later ones.
local first_of = {} -- Every later table, and the first one of its module. Empty most of the time, see use_first_tables().
internals.module_of = module_of

local function fill(t, content, metatable)
	debug.setmetatable(t, nil)
	for key in next, t do
		t[key] = nil
	end
	for key, value in next, content do
		t[key] = value
	end
	debug.setmetatable(t, metatable)
end

-- Everything that can be reached from `start` gets the first table of a module in the place of a later one, but not through what is_end()
-- says yes to.
local function replace_later_ones(start, is_end)
	local todo, seen = { start }, { [start] = true, [first_of] = true }
	-- Returns what has to be there instead of `value`, or nil.
	local function visit(value)
		local first = first_of[value]
		value = first or value
		local kind = type(value)
		if (kind == "table" or kind == "function" or kind == "userdata" or kind == "thread") and not seen[value] and not is_end(value) then
			seen[value] = true
			todo[#todo + 1] = value
		end
		return first
	end
	while #todo > 0 do
		local value = table.remove(todo)
		if type(value) == "table" then
			local later_keys = {}
			for key, inner in next, value do
				local first = visit(inner)
				if first then
					value[key] = first
				end
				if visit(key) then
					later_keys[#later_keys + 1] = key
				end
			end
			for _, key in ipairs(later_keys) do
				local inner = value[key]
				value[key] = nil
				rawset(value, first_of[key], inner)
			end
		elseif type(value) == "function" then
			for i = 1, math.huge do
				local name, inner = getupvalue(value, i)
				if not name then
					break
				end
				local first = visit(inner)
				if first then
					setupvalue(value, i, first)
				end
			end
		elseif type(value) == "thread" and coroutine.status(value) ~= "running" then
			visit(function_of(value))
			for level = 0, math.huge do
				local info = getinfo(value, level, "f")
				if not info then
					break
				end
				visit(info.func)
				for i = 1, math.huge do
					local name, inner = debug.getlocal(value, level, i)
					if not name then
						break
					end
					local first = visit(inner)
					if first then
						debug.setlocal(value, level, i, first)
					end
				end
			end
		end
		local first = visit(debug.getmetatable(value))
		if first then
			debug.setmetatable(value, first)
		end
	end
end

-- Returns the value for a module whose files have returned `value`. When it is a table, that is always the same one, so whoever holds it sees
-- what the files return now.
function internals.value_for(name, value)
	if type(value) ~= "table" or module_of[value] then
		return value -- The table of another module does not belong to this one.
	end
	module_of[value] = name
	local first = table_of[name]
	if not first then
		table_of[name] = value
		return value
	end
	fill(first, value, debug.getmetatable(value))
	first_of[value] = first
	-- The next files may use this module already.
	replace_later_ones(first, function(inner)
		return module_of[inner]
	end)
	return first
end

-- Now everybody else who has a later table of a module gets the first one too. This looks at everything that there is, so it is done once
-- after all files have run.
function internals.use_first_tables()
	if next(first_of) then
		replace_later_ones(debug.getregistry(), function()
			return false
		end)
		first_of = {}
	end
end

-- Returns a function that undoes all later changes of the tables and functions in `value`. It does not look into the tables of other modules,
-- because from there it would get to everything that there is.
function internals.remember(value)
	local todo, contents, metatables = {}, {}, {}
	local function visit(inner)
		local is_ours = not module_of[inner] or rawequal(inner, value)
		if (type(inner) == "table" or type(inner) == "function") and is_ours and not contents[inner] then
			contents[inner] = {}
			todo[#todo + 1] = inner
		end
	end
	visit(value)
	while #todo > 0 do
		local object = table.remove(todo)
		local content = contents[object]
		if type(object) == "table" then
			for key, inner in next, object do
				content[key] = inner
				visit(key)
				visit(inner)
			end
			metatables[object] = debug.getmetatable(object)
			visit(metatables[object])
		else
			for i = 1, math.huge do
				local name, inner = getupvalue(object, i)
				if not name then
					break
				end
				content[i] = inner
				visit(inner)
			end
		end
	end
	return function()
		for object, content in next, contents do
			if type(object) == "table" then
				fill(object, content, metatables[object])
			else
				for i = 1, math.huge do
					if not getupvalue(object, i) then
						break
					end
					setupvalue(object, i, content[i])
				end
			end
		end
	end
end

-- Everybody shares these, so a mod could break all others with its own string.split().
function internals.lock_libraries(globals)
	for _, name in ipairs({ "string", "table", "math", "bit", "coroutine" }) do
		globals[name] = setmetatable({}, {
			__index = globals[name],
			__newindex = function(_, key)
				error(("%s.%s cannot be changed, because everybody uses it. Make a local function"):format(name, tostring(key)), 2)
			end,
			__metatable = false,
		})
	end
	debug.getmetatable("").__metatable = false
end

return internals
)lua";
}  // namespace mle::lua

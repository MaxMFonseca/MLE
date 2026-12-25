-- The heart of the UI. It runs the components, compares the tables that they return with the last ones, and tells C++ what is different.
-- C++ knows an element by its number and does everything else. It gives this file these functions:
--
--   create(parent, birth)                     a new element, returns its number
--   apply(node, element, options...)          what an element looks like now. options: those of the components around it, from the inside to the
--                                             outside. Returns whether something is different, and maybe a list with what is wrong:
--                                             { level, key, text, level, key, text, ... }
--   order(parent, nodes, count)               the children of an element
--   remove(node)
--   raise(node)                               the screen of this element was opened again
--   report(path, text, functions, table, key, birth)
--                                             a mistake. It is in the line that runs right now, or where one of these functions has written the
--                                             key into the table. birth: of its element, which tells the same mistake only once
--   loading()                                 the file that runs right now: its name, whether it is a patch, and the line with ui.component
--   require(module)                           nil when it does not work, then C++ has said why
--   text(value)                               a value for a message
--   add_traceback                             the message handler of protected calls
--
-- It returns the functions for C++, and what scripts see: ui, live and tr.
local cpp, new_table = ...

local type, next, rawget, getmetatable, setmetatable = type, next, rawget, getmetatable, setmetatable
local running = coroutine.running
local maxn, sort, concat, insert, remove = table.maxn, table.sort, table.concat, table.insert, table.remove

local MAX_DEPTH = 200 -- of elements and components in each other
local MAX_TABLES = 1000 -- in one value that is compared. One with more counts as different, so it has no end when it is in itself.
local NOTHING = {}
local WEAK = { __mode = "k" } -- what is gone must not stay in the memory because it has read something

local core, ui = {}, {}
local Each = {} -- the metatable of what ui.each returns

-- A spot is a place on the screen, and stays as long as something is there. That is either
--   a component: kind, options, state, and what it has returned as another spot in `inner`, or
--   an element: node, element, and its children in [1], [2], ...
local current -- the spot whose component runs right now
local handling -- the spot whose handler runs right now
local everything = false -- all components run, also when their options are the same
local too_deep = false -- see is_too_deep()
local checking = false -- in core.check()
local marked = {} -- spots whose component has to run again
local spot_of = {} -- by the number of the element
local births = 0
local runs = 0 -- of all components

local describe, report, path

local HIDDEN = {}
-- The metatable or nil, and for one that somebody hides with __metatable an empty table
local function meta_of(value)
	local meta = getmetatable(value)
	if meta ~= nil and type(meta) ~= "table" then
		return HIDDEN
	end
	return meta
end

-- What all scripts use. Nobody gets its metatable, so nobody can take it away from the others.
local function new_shared(index, newindex)
	return setmetatable({}, { __index = index, __newindex = newindex, __metatable = false })
end

-- The name of an element, or nil. C++ tells about names that are neither a text nor a number.
local function name_in(element)
	local meta, name = meta_of(element), rawget(element, "name")
	local kind = meta and meta.kind
	if (type(name) == "string" or type(name) == "number" and name == name) and not (kind and kind.declared.name ~= nil) then
		return name
	end
end

-- For everything that changes a screen
local function not_while_describing(what, name)
	if current then
		error(what:format(name) .. " while the screen is described. Do that in a handler", 0)
	end
end

-- With the names that every spot has, so that its table does not have to grow.
local function new_spot(parent, key, name)
	births = births + 1
	return {
		parent = parent, key = key, name = name, birth = births, depth = parent and parent.depth + 1 or 0, unnamed = false,
		kind = false, options = false, inner = false, node = false, element = false, size = 0, count = 0, rest = false, reorder = false,
	}
end

-- Whether it is another value. NaN is the same as NaN, so nothing runs for ever because of a broken number.
local function is_other(a, b)
	return a ~= b and (a == a or b == b)
end

-- Who has read what ------------------------------------------------------------------------------------------------------------------------

local function mark(spot)
	if not spot.dirty then
		spot.dirty = true
		marked[#marked + 1] = spot
	end
end

-- The component that runs right now has read this name. That counts for this run: the next one may read something else.
local function note(list, name)
	local readers = list[name]
	if not readers then
		readers = setmetatable({}, WEAK)
		list[name] = readers
	end
	readers[current] = current.runs
end

local function mark_readers(readers)
	if not readers then
		return
	end
	for spot, run in next, readers do
		if spot.runs == run then
			mark(spot)
		end
	end
end

-- Components -------------------------------------------------------------------------------------------------------------------------------

-- The default of an option that has to be given
ui.needed = setmetatable({}, { __tostring = function() return "needed" end })

local function sorted_names(list) -- its keys. Lua has no order for them, but a message should always be the same one
	local names = {}
	for name in next, list do
		names[#names + 1] = tostring(name)
	end
	sort(names)
	return names
end

local function names_in(list)
	local names = sorted_names(list)
	return #names > 0 and concat(names, ", ") or "none"
end

-- spot: of a row, when no script but a list calls the component
local function add_defaults(component, given, spot)
	local kind, missing = meta_of(component), nil
	for name, default in next, component do
		local value = rawget(given, name)
		if value == nil or value == false and type(default) ~= "boolean" and default ~= ui.needed then
			if default == ui.needed then
				missing = missing or {}
				missing[name] = true
				default = false
			end
			given[name] = default
		end
	end
	for _, name in ipairs(missing and sorted_names(missing) or NOTHING) do
		local text = ("%s needs the option %q"):format(kind.id, name)
		if spot then
			report(spot, nil, text)
		else
			cpp.report(current and path(current) or "ui", text)
		end
	end
	return setmetatable(given, kind.options)
end

-- A component is the table of its options with their defaults. So a patch can change a default, a file that replaces it needs all of them, and
-- whoever holds it has the new one after a reload. Everything else is in its metatable, the kind: { id, fn, declared, options, patches }
local function call(component, given)
	if given == nil then
		given = {}
	elseif type(given) ~= "table" then
		error(("%s needs its options in braces, like { text = \"Play\" }"):format(meta_of(component).id), 2)
	elseif meta_of(given) then -- it was given to a component before, maybe to another one, and has the defaults of that one
		local kind, copy = meta_of(given).kind, {}
		for key, value in next, given do
			if not kind or kind.declared[key] ~= value then
				copy[key] = value
			end
		end
		given = copy
	end
	return add_defaults(component, given)
end

local function kind_of(value) -- nil when it is no component
	local kind = type(value) == "table" and meta_of(value)
	return kind and kind.__call == call and kind or nil
end

local function new_component(id, options, fn)
	local function unknown(_, key)
		if type(key) ~= "number" then -- [1], [2], ... are its children
			error(("%q is no option of %s, only: %s"):format(tostring(key), id, names_in(options)), 2)
		end
	end
	local kind = { id = id, fn = fn, declared = options, patches = false, __call = call, __newindex = unknown }
	kind.options = { kind = kind, __index = unknown } -- the metatable of given options says whose they are
	kind.options.__metatable = kind.options -- so nobody gives them another one
	return setmetatable(options, kind)
end

function ui.component(options, fn)
	if fn == nil then
		options, fn = {}, options
	end
	if type(fn) ~= "function" or type(options) ~= "table" then
		error("ui.component needs a function that returns an element, and in front of it the options that it has", 2)
	end
	local file, _, line, number = cpp.loading()
	if not file then
		error("ui.component belongs to the top of a file, not into a component", 2)
	end
	-- `return ui.component(` leaves no trace of its line, so what a file returns has only the name of the file.
	local name = line and (line:match("([%w_]+)%s*=%s*ui%.component") or number)
	return new_component(name and file .. "#" .. name or file, options, fn)
end

-- State ------------------------------------------------------------------------------------------------------------------------------------

-- What a component holds is an empty table, so everything comes by here.
local function new_state(spot, values)
	local readers = {}
	local function check(name)
		if rawget(values, name) == nil then
			error(("there is no %q in ui.state{ ... } of this component, only: %s"):format(tostring(name), names_in(values)), 3)
		end
	end
	return setmetatable({}, {
		__index = function(_, name)
			check(name)
			if current and current ~= spot then -- it got this state as an option
				note(readers, name)
			end
			return values[name]
		end,
		__newindex = function(_, name, value)
			check(name)
			if value == nil then
				error(("%q cannot become nil, use false"):format(name), 2)
			end
			not_while_describing("%q is changed", name)
			if is_other(values[name], value) or type(value) == "table" then
				values[name] = value
				mark(spot)
				mark_readers(readers[name])
			end
		end,
	})
end

function ui.state(first)
	local spot = current
	if not spot then
		error("ui.state only works while a component is described", 2)
	end
	if type(first) ~= "table" then
		error("ui.state needs the first values, like ui.state{ open = false }", 2)
	end
	if spot.state_run == spot.runs then
		error("this component has a ui.state already, put all values into that one", 2)
	end
	if not spot.state then
		spot.values = {} -- a copy: the same table can be the first one of many
		for name, value in next, first do
			spot.values[name] = value
		end
		spot.state = new_state(spot, spot.values)
	elseif spot.state_of ~= spot.kind.fn then -- the file was loaded again, and may have new names
		for name, value in next, first do
			if rawget(spot.values, name) == nil then
				spot.values[name] = value
			end
		end
	end
	if spot.state_of ~= spot.kind.fn then
		local up = spot
		while up and not up.unnamed do
			up = up.parent
		end
		if up then
			cpp.report(path(spot), "a row of a list has a ui.state, so every item of the list needs an id")
		end
	end
	spot.state_run, spot.state_of = spot.runs, spot.kind.fn
	return spot.state
end

-- Lists ------------------------------------------------------------------------------------------------------------------------------------

-- The name of a row, or nil. Texts and numbers are their own one.
local function id_of(item)
	local id = item
	if type(item) == "table" then
		id = rawget(item, "id")
	end
	return (type(id) == "string" or type(id) == "number" and id == id) and id or nil
end

-- fn: a function that returns an element, or a component that gets { item = item }. Without it the list has the elements themselves.
function ui.each(list, fn)
	local row = kind_of(fn) and fn or nil
	if fn ~= nil and not row and type(fn) ~= "function" then
		error("ui.each needs a function or a component", 2)
	end
	if list and type(list) ~= "table" then
		error(("ui.each needs a list, not %s"):format(cpp.text(list)), 2)
	end
	local count = list and (fn and #list or maxn(list)) or 0
	local out = new_table(count, 2)
	for i = 1, count do
		local item = list[i]
		if fn and not row then
			local element = fn(item, i) or false
			if type(element) == "table" and not name_in(element) then
				element.name = id_of(item)
			end
			item = element
		end
		out[i] = item
	end
	out.row, out.has_items = row, fn ~= nil
	return setmetatable(out, Each)
end

-- Patches ----------------------------------------------------------------------------------------------------------------------------------

-- In the patch of a mod: fn(element, around, index) changes what the component returns.
function ui.patch(component, name, fn)
	if fn == nil then
		name, fn = nil, name
	end
	local kind, _, is_patch = kind_of(component), cpp.loading()
	if not kind or type(fn) ~= "function" or name ~= nil and type(name) ~= "string" then
		error("ui.patch needs a component, the name of an element in it, and a function", 2)
	end
	if not is_patch then -- a patch runs again together with what it changes, so it counts once
		error("ui.patch only works in a file like ui/main_menu.patch.lua, while it is loaded", 2)
	end
	kind.patches = kind.patches or {}
	insert(kind.patches, { name = name, fn = fn, used = false })
end

-- What is behind these keys belongs to the game, so nobody looks into it.
local VALUES = { drag = true, drop = true, view_data = true }

-- An element with everything in it, but without what belongs to the game. A component may return the same table in every run, and a patch
-- must not change it twice.
local function copy_of(element, depth)
	local meta = meta_of(element)
	local declared = meta and meta.kind and meta.kind.declared
	if meta and not declared and (meta ~= Each or element.row) then
		return element
	elseif depth > MAX_DEPTH then
		error("it is in itself", 0)
	end
	local copy = {}
	for key, value in next, element do
		if type(value) == "table" and not VALUES[key] and not (declared and declared[key] ~= nil) then
			value = copy_of(value, depth + 1)
		end
		copy[key] = value
	end
	return setmetatable(copy, meta)
end

-- The first element with this name in what copy_of() has returned, the table around it and its place in there
local function search(element, name)
	local meta = meta_of(element)
	if meta and not meta.kind and (meta ~= Each or element.row) then
		return
	end
	for i = 1, maxn(element) do
		local value = element[i]
		if type(value) == "table" then
			if name_in(value) == name then
				return value, element, i
			end
			local found, around, index = search(value, name)
			if found then
				return found, around, index
			end
		end
	end
end

local function patched(spot, result)
	for _, patch in ipairs(spot.kind.patches) do
		local can_copy, copy = pcall(copy_of, result, 0)
		if not can_copy then
			return result -- That it is in itself is told when it is described.
		end
		local element, around, index = copy, nil, nil
		if patch.name and name_in(copy) ~= patch.name then
			element, around, index = search(copy, patch.name)
		end
		if element then
			patch.used = true
			local ok, problem = xpcall(patch.fn, cpp.add_traceback, element, around, index)
			if ok then
				result = copy
			else
				cpp.report(path(spot), problem, { patch.fn })
			end
		end
	end
	return result
end

-- Comparing --------------------------------------------------------------------------------------------------------------------------------

local compared = 0 -- tables of one key so far

-- Values in an element. Two functions are the same, because a handler is always taken from the newest table.
local function same(a, b, depth)
	if a == b or a ~= a and b ~= b then
		return true
	end
	local kind = type(a)
	if kind ~= type(b) or kind ~= "table" then
		return kind == "function" and type(b) == "function"
	end
	compared = depth == 0 and 1 or compared + 1
	if compared > MAX_TABLES then
		return false
	end
	for key, value in next, a do
		if not same(value, rawget(b, key), depth + 1) then
			return false
		end
	end
	for key in next, b do
		if rawget(a, key) == nil then
			return false
		end
	end
	return true
end

-- Options have to be the very same values: a new function can hold others.
local function same_options(a, b)
	for key, value in next, a do
		if is_other(value, rawget(b, key)) then
			return false
		end
	end
	for key in next, b do
		if rawget(a, key) == nil then
			return false
		end
	end
	return true
end

-- What is no option of the component belongs to the element that comes out.
local function same_for_element(a, b, declared)
	for key, value in next, a do
		if type(key) ~= "number" and declared[key] == nil and not same(value, rawget(b, key), 0) then
			return false
		end
	end
	for key in next, b do
		if type(key) ~= "number" and declared[key] == nil and rawget(a, key) == nil then
			return false
		end
	end
	return true
end

-- Messages ---------------------------------------------------------------------------------------------------------------------------------

local function name_of(spot)
	return spot.element and name_in(spot.element) or spot.name
end

-- "ui/hud > character > health"
function path(spot)
	local text = ""
	while spot.parent do
		local name = name_of(spot)
		if name and not (spot.parent.kind and name == name_of(spot.parent)) then
			text = text == "" and tostring(name) or tostring(name) .. " > " .. text
		end
		spot = spot.parent
	end
	return text
end

-- level: 0 when the key is in the table of the element, 1 when it was given to the component that has returned it, and so on.
function report(spot, key, text, level)
	local where, up = spot.element, spot.parent
	for _ = 1, level or 0 do
		where, up = up.options, up.parent
	end
	local functions = {} -- maybe one further out has written it, and has given it to a component as a child
	while up do
		if up.kind then
			functions[#functions + 1] = up.kind.fn
		end
		up = up.parent
	end
	cpp.report(path(spot), text, functions, key and where or nil, key, spot.birth)
end

-- Only a table is an element. Anything else is told and left out, and everything around it stays.
local function is_wrong(spot, value)
	local meta = meta_of(value)
	if type(value) == "table" and (not meta or meta.kind) then
		return false
	end
	local kind, text = kind_of(value), nil
	if kind then
		local short = kind.id:match("([^/#]+)$")
		text = ("%s is a component, write %s{ ... }"):format(short, short)
	elseif meta == Each then
		text = "a list is no element, put it into the braces of one: { ui.each(...) }"
	elseif type(value) == "string" then
		text = ("an element is a table, not %q. A text is { text = %q }"):format(value, value)
	elseif type(value) == "table" then
		text = "an element is a plain table, not one with a metatable"
	else
		text = ("an element is a table, not %s"):format(cpp.text(value))
	end
	report(spot, nil, text)
	return true
end

-- Elements ---------------------------------------------------------------------------------------------------------------------------------

local function node_of(spot) -- the number of the element that is seen here, or false
	while spot.inner do
		spot = spot.inner
	end
	return spot.node
end

local function forget(spot)
	if spot.node then
		spot_of[spot.node] = nil
	end
	if spot.inner then
		forget(spot.inner)
	end
	for i = #spot, 1, -1 do
		forget(spot[i])
		spot[i] = nil
	end
	if spot.kind then
		spot.runs = spot.runs + 1 -- what the last run has read does not count any more
	end
	spot.kind, spot.options, spot.inner, spot.node, spot.element, spot.size = false, false, false, false, false, 0
	spot.state, spot.values = nil, nil
end

-- Takes away what is at a spot, and what it knows.
local function clear(spot)
	local node = node_of(spot)
	forget(spot)
	if node then
		cpp.remove(node)
	end
end

local nodes = {} -- used again and again
local tip -- the spot of the tooltip, see core.tooltip()

local function order(spot) -- tells C++ which children there are now
	local count, seen = 0, {}
	for i = 1, #spot do
		local child = spot[i]
		if seen[child.key] then
			report(spot, nil, ("two children are called %q, names have to be different"):format(tostring(child.name or i)))
		end
		seen[child.key] = true
		local node = node_of(child)
		if node then
			count = count + 1
			nodes[count] = node
		end
	end
	local tooltip = spot == tip.parent and node_of(tip)
	if tooltip then
		count = count + 1
		nodes[count] = tooltip
	end
	cpp.order(spot.node, nodes, count)
	spot.reorder = false
end

-- The spot of the next child, when it is not the one that was there last time. From then on `rest` has all old ones by their keys.
local function find_child(spot, n, key)
	if not spot.rest then
		local rest = {}
		for i = #spot, n, -1 do
			if rest[spot[i].key] then
				clear(spot[i])
			else
				rest[spot[i].key] = spot[i]
			end
			spot[i] = nil
		end
		spot.rest = rest
	end
	local child = spot.rest[key]
	spot.rest[key] = nil
	spot.reorder = true
	return child or new_spot(spot, key)
end

-- Something is in itself. From then on nothing more is described, because that could be without an end.
local function is_too_deep(spot, depth)
	if depth > MAX_DEPTH and not too_deep then
		too_deep = true
		report(spot, nil, ("more than %d elements are in each other. Is one of them in itself?"):format(MAX_DEPTH))
	end
	return too_deep
end

-- The same key as last time means the same element. row: the component for an item of a list
local function add_child(spot, key, name, value, row, unnamed)
	local n = spot.count + 1
	local child = spot[n]
	if spot.rest or not child or child.key ~= key then
		child = find_child(spot, n, key)
		spot[n] = child
	end
	spot.count = n
	child.name, child.unnamed = name, unnamed
	if not is_too_deep(spot, child.depth) then
		describe(child, value, row)
	end
end

-- A name is a key. A number is one of its list only, so it comes together with the place of the list among the children. Both together are a
-- number too, below 2 ^ 53, so that rows need no texts.
local function key_in(place, id)
	if type(id) == "string" then
		return id
	elseif type(place) == "number" and id >= 0 and id < 2 ^ 32 and id % 1 == 0 then
		return place * 2 ^ 32 + id
	end
	return ("\0%s/%.17g"):format(place, id)
end

local function place_in(place, i) -- of a list that is in another one
	if type(place) == "number" and place < 2 ^ 10 and i < 2 ^ 10 then
		return 2 ^ 20 + place * 2 ^ 10 + i -- behind the places among the children
	end
	return ("\0%s/%d"):format(place, i)
end

local function add_list(spot, list, place, depth)
	if is_too_deep(spot, depth) then
		return
	end
	local row = list.row
	for i = 1, #list do
		local value = list[i]
		if row then
			local id = id_of(value)
			add_child(spot, key_in(place, id or i), id, value, row, not id)
		elseif value and meta_of(value) == Each then -- a component puts the children in its braces where they belong: ui.each(o)
			add_list(spot, value, place_in(place, i), depth + 1)
		elseif value and not is_wrong(spot, value) then
			local name = name_in(value)
			add_child(spot, key_in(place, name or i), name, value, nil, list.has_items and not name)
		end
	end
end

local function set_children(spot, element, count)
	spot.count = 0
	for i = 1, count do
		local value = element[i]
		if not value then -- `condition and { ... }`: the place stays empty
		elseif meta_of(value) == Each then
			add_list(spot, value, i, spot.depth)
		elseif not is_wrong(spot, value) then
			local name = name_in(value)
			add_child(spot, name and tostring(name) or i, name, value, nil, false)
		end
	end
	for i = #spot, spot.count + 1, -1 do
		clear(spot[i])
		spot[i] = nil
	end
	if spot.rest then
		for _, old in next, spot.rest do
			clear(old)
		end
		spot.rest = false
	end
	if spot.reorder or everything then
		order(spot)
	end
end

local NOBODY = "%s, but nobody told the UI. What a screen shows belongs into live"

local function tell_differences(spot, old, element)
	local keys = {}
	for _, list in ipairs({ old, element }) do
		for key in next, list do
			if type(key) == "string" then
				keys[key] = true
			end
		end
	end
	for _, key in ipairs(sorted_names(keys)) do
		local before, now = old[key], element[key]
		if now == nil then
			report(spot, nil, NOBODY:format(("%q was %s and is gone"):format(key, cpp.text(before))))
		elseif not VALUES[key] and not same(before, now, 0) then
			report(spot, key, NOBODY:format(("was %s and is %s"):format(cpp.text(before), cpp.text(now))))
		end
	end
end

-- The options of the components that have returned this element, from the inside to the outside
local function options_around(up)
	if up and up.kind then
		return up.options, options_around(up.parent)
	end
end

local function apply(spot, element, seen)
	local different, problems = cpp.apply(spot.node, element, options_around(spot.parent))
	if checking and different and not seen then
		report(spot, nil, "a table in it was changed, but it is still the same table. Make a new one whenever something in it is different")
	end
	for i = 1, problems and #problems or 0, 3 do
		report(spot, problems[i + 1], problems[i + 2], problems[i])
	end
end

local function set_element(spot, element)
	if not element then
		if spot.node then
			clear(spot)
		end
		return
	end
	local old, count, size, wrong_place = spot.element, 0, 0, nil
	local changed = not old
	for key, value in next, element do
		if type(key) == "number" then
			if key > count then
				count = key
			end
			if (key < 1 or key % 1 ~= 0) and not (wrong_place and wrong_place < key) then
				wrong_place = key
			end
		else
			size = size + 1
			if not changed and old[key] ~= value and not (VALUES[key] and old[key] and value) and not same(old[key], value, 0) then
				changed = true
			end
		end
	end
	changed = changed or size ~= spot.size
	if checking and old and changed then
		tell_differences(spot, old, element)
	end
	spot.element, spot.size = element, size

	local up = spot.parent
	while up and up.kind do
		changed = changed or up.given_again
		up = up.parent
	end
	if not spot.node then
		births = births + 1
		spot.birth = births
		spot.node = cpp.create(up.node, births)
		spot_of[spot.node] = spot
		up.reorder = true
	end
	if changed or everything or old == element then -- nobody sees what is different in a table that is used again
		apply(spot, element, changed)
	end
	if wrong_place or count > 1e5 then
		report(spot, nil, ("[%s] is no place for a child, they are [1], [2], ..."):format(cpp.text(wrong_place or count)))
		count = #element
	end
	if count > 0 or spot[1] then
		set_children(spot, element, count)
	end
end

-- Running ----------------------------------------------------------------------------------------------------------------------------------

local function results(ok, ...)
	return ok, select("#", ...), ...
end

-- Whether a component directly around this one was given other keys for the element, which nobody has put into it so far.
local function given_around(spot)
	local up = spot.parent
	while up and up.kind do
		if up.given_again then
			return true
		end
		up = up.parent
	end
	return false
end

local function run(spot)
	local kind, before = spot.kind, current
	spot.dirty, spot.runs = false, (spot.runs or 0) + 1
	runs = runs + 1
	current = spot
	local ok, count, result = results(xpcall(kind.fn, cpp.add_traceback, spot.options))
	if ok and count == 0 then
		ok, result = false, 'the component returns nothing. Is a "return" missing? For no element write "return false"'
	elseif ok and meta_of(result) == Each then
		ok, result = false, "a component returns one element, not a list"
	elseif ok and type(result) == "table" and kind.patches then
		result = patched(spot, result)
	end
	current = before
	spot.inner = spot.inner or new_spot(spot)
	if not ok then -- the last good table stays on the screen
		cpp.report(path(spot), result, { kind.fn })
	elseif not is_too_deep(spot.inner, spot.inner.depth) and (not result or not is_wrong(spot.inner, result)) then
		spot.inner.name = result and name_in(result)
		describe(spot.inner, result)
		spot.given_again = false
		return
	end
	spot.given_again = spot.given_again or given_around(spot) -- for the next run that works
end

-- A value says what is at a spot now: the options of a component, an element, or false and nil for nothing.
function describe(spot, value, row)
	if row then
		if spot.kind == meta_of(row) and spot.options.item == value and not everything and not spot.dirty then
			return
		end
		value = add_defaults(row, { item = value }, spot)
	end
	local meta = value and meta_of(value)
	local kind = meta and meta.kind or false
	-- After files were loaded again it is still the same one. Otherwise two can have one id, when the same line has made both.
	if spot.kind ~= kind and not (everything and spot.kind and kind and spot.kind.id == kind.id) then
		clear(spot)
	end
	if not kind then
		return set_element(spot, value)
	end
	local old = spot.options
	local is_unknown = not old or old == value -- nobody sees what is different in a table that is used again
	if not is_unknown and not everything and not spot.dirty and same_options(old, value) and not given_around(spot) then
		return
	end
	spot.given_again = spot.given_again or is_unknown or not same_for_element(old, value, kind.declared)
	spot.kind, spot.options = kind, value
	run(spot)
end

-- Runs one component again without the one around it.
local function refresh(spot)
	too_deep = false
	run(spot)
	local up = spot.parent
	while up.kind do
		up = up.parent
	end
	if up.reorder then -- its element is new, or gone
		order(up)
	end
end

-- Calls fn(spot), or fn(value) for what is at this spot. When a script breaks something in here, like with __eq, everything else goes on.
local function protected(fn, spot, value)
	local before = current
	local ok, problem = xpcall(fn, cpp.add_traceback, value == nil and spot or value)
	if not ok then
		current = before
		cpp.report(path(spot), problem)
	end
end

local function by_depth(a, b)
	return a.depth < b.depth or a.depth == b.depth and a.birth < b.birth
end

-- After the game has set its data, and before every handler. Returns another number whenever a component has run since the last time.
function core.update()
	if not marked[1] then
		return runs
	end
	local list = marked
	marked = {}
	sort(list, by_depth) -- one that runs may run others that are in it, or take them away
	for i = 1, #list do
		local spot = list[i]
		if spot.dirty and spot.kind then
			protected(refresh, spot)
		end
	end
	return runs
end

-- Data of the game -------------------------------------------------------------------------------------------------------------------------

local values, value_readers = {}, {}
local owners = {} -- who has set this name: "C++" or "a script"

local function change(name, value, owner)
	owners[name] = owner
	if is_other(values[name], value) or type(value) == "table" then
		values[name] = value
		mark_readers(value_readers[name])
	end
end

function core.set(name, value)
	change(name, value, "C++")
end

local function no_name(name)
	error(("%s is no name for live, it has to be a text without a point"):format(cpp.text(name)), 3)
end

local live = new_shared(function(_, name)
	if type(name) ~= "string" then
		no_name(name)
	elseif current then
		note(value_readers, name)
		if not owners[name] then
			cpp.report(path(current), ("live.%s is read, but nobody has set it"):format(tostring(name)))
		end
	elseif cpp.loading() then
		error(("live.%s is read while the file is loaded, there it never changes. Read it inside of the component"):format(tostring(name)), 2)
	end
	return values[name]
end, function(_, name, value)
	if type(name) ~= "string" or name:find(".", 1, true) then
		no_name(name)
	end
	not_while_describing("live.%s is changed", name)
	if owners[name] == "C++" then
		error(("live.%s belongs to C++, a script cannot change it"):format(name), 2)
	end
	change(name, value, "a script")
end)

-- All names, who has set them, and their values: { name, owner, value, name, owner, value, ... }
function core.live()
	local names, list = {}, {}
	for name in next, owners do
		names[#names + 1] = name
	end
	sort(names)
	for i, name in ipairs(names) do
		list[i * 3 - 2], list[i * 3 - 1], list[i * 3] = name, owners[name], cpp.text(values[name])
	end
	return list
end

-- Settings are watched like live. What the functions of the game and of the engine answer cannot be watched: who has asked them runs again
-- after every handler and every change of a setting that is shown, because then the answer can be another one. That goes for G.gold() and
-- G.shop.price(), but not for functions further inside and not for methods of objects. What those say belongs into live.
local asked = setmetatable({}, WEAK)
local cvars -- the real table
local cvar_readers, cvar_values = {}, {}

local function read_cvar(from, name)
	local value = from[name]
	if current then
		if is_other(cvar_values[name], value) then -- C++ tells about it only later, and then this looks like nothing new
			mark_readers(cvar_readers[name])
			cvar_values[name] = value
		end
		note(cvar_readers, name)
	end
	return value
end

function core.cvar_changed(name)
	if cvar_readers[name] and cvars[name] ~= cvar_values[name] then
		mark_readers(cvar_readers[name])
		mark_readers(asked)
	end
end

local function watch_cvars(real)
	cvars = real
	local function reset(...)
		not_while_describing("cvars.reset is called")
		return real.reset(...)
	end
	local functions = { info = real.info, reset = reset }
	return new_shared(function(_, name)
		return functions[name] or read_cvar(real, name)
	end, function(_, name, value)
		not_while_describing("the CVar %s is changed", tostring(name))
		real[name] = value
		core.cvar_changed(name)
	end)
end

local function has_functions(list)
	for _, value in next, list do
		if type(value) == "function" then
			return true
		end
	end
	return false
end

-- A function stays the same one, so that `on_click = G.play` is no difference. It always calls the newest one, also when the game has another G
-- by now and a file has kept the function. get: returns the real table
local function watch_functions(get)
	local functions, tables, seen, seen_functions = {}, {}, {}, {}
	return new_shared(function(_, name)
		local value = get()[name]
		if type(value) == "function" then
			functions[name] = functions[name] or function(...)
				local fn = get()[name]
				if not fn then
					error(("there is no function %q in this game any more"):format(tostring(name)), 2)
				end
				if current then
					asked[current] = current.runs
				end
				return fn(...)
			end
			return functions[name]
		elseif type(value) == "table" then
			if seen[name] ~= value then -- C.window is watched too, and a list of data stays what it is
				seen[name], seen_functions[name] = value, has_functions(value)
			end
			if seen_functions[name] then
				tables[name] = tables[name] or watch_functions(function() return get()[name] or {} end)
				return tables[name]
			end
		end
		return value
	end, function(_, name, value)
		get()[name] = value
	end)
end

local watched = {} -- by name: { real, seen }

-- What scripts see instead of the real table G, C or cvars
function core.watch(name, real)
	if name == "cvars" then
		return watch_cvars(real)
	end
	local found = watched[name]
	if not found or meta_of(real) then -- a table with a metatable may ask the one that scripts have seen so far, which then has to stay
		found = {}
		found.seen = watch_functions(function() return found.real end)
		watched[name] = found
	end
	found.real = real
	return found.seen
end

-- Translations -----------------------------------------------------------------------------------------------------------------------------

local languages = {} -- of the game, then of the engine: languages[1].en["menu.play"]

function core.set_languages(game, engine)
	languages = { game or {}, engine or {} }
end

local function text_in(language, name)
	for _, texts in ipairs(languages) do
		local text = texts[language] and texts[language][name]
		if text ~= nil then
			return text
		end
	end
end

-- tr("relics.tier", { n = 3 }): the text in the language of the player, or in English, or its name
local function tr(name, given)
	if not current and cpp.loading() then
		error(("tr(%q) is called while the file is loaded, there it never changes. Call it inside of the component"):format(tostring(name)), 2)
	end
	local text = text_in(read_cvar(cvars, "ui.language"), name)
	if text == nil then
		text = text_in("en", name)
	end
	local function tell(problem)
		cpp.report(current and path(current) or "tr", problem)
	end
	if text == nil then
		tell(("there is no text %q in languages/en.lua"):format(tostring(name)))
		return tostring(name)
	elseif type(text) == "function" then
		return text(given or {})
	elseif not given and not tostring(text):find("{", 1, true) then
		return text
	end
	given = given or NOTHING
	return (tostring(text):gsub("{([%w_]+)}", function(key)
		if given[key] == nil then
			tell(("the text %q needs a value for %q"):format(name, key))
			return nil
		end
		return tostring(given[key])
	end))
end

-- For names that a player has typed: no mark in it counts.
function ui.plain(text)
	return (tostring(text):gsub("<", "<<"))
end

-- Screens ----------------------------------------------------------------------------------------------------------------------------------

local root = new_spot(nil, "screen")
root.node, root.element = 0, {}
spot_of[0] = root
tip = new_spot(root, "tooltip", "tooltip")

local function describe_tip(value)
	too_deep = false
	describe(tip, value)
end

local function show(spot)
	local screen = cpp.require(spot.key)
	if screen == nil then
		return -- it comes as soon as its file works
	end
	if not kind_of(screen) then
		cpp.report(spot.key, ("%s is no screen, its file has to return ui.component(function() ... end)"):format(spot.key))
		return
	end
	local given = {} -- a copy, because it gets the defaults, which can be others after a reload
	for key, value in next, spot.given or NOTHING do
		given[key] = value
	end
	too_deep = false
	describe(spot, screen(given))
	if root.reorder then
		order(root)
	end
end

local function find_screen(name)
	for i = 1, #root do
		if root[i].key == name then
			return root[i], i
		end
	end
end

-- Over the screens that are open already. Returns the number of this opening, whose owner closes it with that.
function core.open(name, options)
	not_while_describing("ui.open is called")
	local spot, place = find_screen(name)
	local is_open = spot ~= nil
	if is_open then
		remove(root, place)
	else
		spot = new_spot(root, name, name)
	end
	births = births + 1
	spot.given, spot.opened = options, births
	root[#root + 1], root.reorder = spot, true
	protected(show, spot)
	if is_open and node_of(spot) then
		cpp.raise(node_of(spot))
	end
	return spot.opened
end

local function tell_unused_patches(spot)
	for _, patch in ipairs(spot.kind and spot.kind.patches or {}) do
		if patch.name and not patch.used then
			cpp.report(path(spot), ("a patch wants to change %q, but nothing was ever called that"):format(patch.name), { patch.fn })
		end
	end
	if spot.inner then
		tell_unused_patches(spot.inner)
	end
	for i = 1, #spot do
		tell_unused_patches(spot[i])
	end
end

-- opened: closes it only when nobody has opened it again since then
function core.close(name, opened)
	not_while_describing("ui.close is called")
	local spot, place = find_screen(name)
	if spot and (not opened or spot.opened == opened) then
		tell_unused_patches(spot)
		remove(root, place)
		clear(spot)
		order(root)
	end
end

function ui.open(name, options)
	if type(name) ~= "string" or options and type(options) ~= "table" then
		error('ui.open needs the name of a file, like ui.open("ui/pause"), and behind it maybe options in braces', 2)
	end
	local thread, is_main = running()
	if thread and not is_main then -- C++ reads the elements from the stack of the main one, and a component could even stop in the middle
		error("ui.open does not work in a coroutine, because the screen runs at once. Call it outside of it", 2)
	end
	core.open(name, options or nil)
end

function ui.close(name)
	if name == nil then
		if not handling then
			error("ui.close() without a name closes the screen of the handler that calls it. Here is no handler, so say which", 2)
		end
		local spot = handling
		while spot.parent ~= root do
			spot = spot.parent
		end
		name = spot.key
	end
	core.close(name)
end

-- After a file was loaded again
function core.run_all()
	not_while_describing("the screens are described again")
	everything = true
	for _, spot in ipairs({ unpack(root) }) do -- the others get their component from the one around them, which can be a new one now
		protected(show, spot)
	end
	if checking and tip.kind then
		protected(describe_tip, tip, tip.options)
	else
		clear(tip) -- C++ asks for it again, and then it is a new one with everything that is new.
	end
	everything = false
end

-- In development builds once per second: does the screen show what the components say now?
function core.check()
	for name in next, cvar_readers do -- C++ tells about them only once in each turn. One can be gone together with its part of the engine.
		pcall(core.cvar_changed, name)
	end
	core.update()
	checking = true
	core.run_all()
	checking = false
end

-- Handlers ---------------------------------------------------------------------------------------------------------------------------------

-- A key of an element, also when it was given to a component around it
local function value_of(spot, key)
	local value, up = spot.element[key], spot.parent
	while up and up.kind do
		local given = rawget(up.options, key)
		if given and up.kind.declared[key] == nil then
			value = given
		end
		up = up.parent
	end
	return value
end

-- Runs fn as the handler of a spot. Everything can be gone after that, the spot too.
local function handle(spot, key, fn, ...)
	local before, way = handling, path(spot)
	handling = spot
	local ok, result = xpcall(fn, cpp.add_traceback, ...)
	handling = before
	if not ok then
		cpp.report(way, result, { fn }, nil, key)
	end
	mark_readers(asked)
	return ok and result
end

local function spot_at(node, birth) -- nil when it is gone
	local spot = spot_of[node]
	return spot and spot.birth == birth and spot or nil
end

-- Calls a handler of an element that was born then. Returns whether it is still there and has one.
function core.send(node, birth, key, ...)
	core.update()
	local spot = spot_at(node, birth)
	local fn = spot and value_of(spot, key)
	if type(fn) ~= "function" then
		return false
	end
	handle(spot, key, fn, ...)
	return true
end

local hovered = false -- { spot =, birth =, fn = }: who has got on_hover(true)

function core.hover(node, birth)
	core.update()
	local spot = spot_at(node, birth)
	local fn = spot and value_of(spot, "on_hover")
	if type(fn) == "function" then
		hovered = { spot = spot, birth = birth, fn = fn }
		handle(spot, "on_hover", fn, true)
	end
end

-- False always follows, also when the element is gone or has no on_hover any more.
function core.unhover()
	core.update()
	local spot, birth, fn = hovered and hovered.spot, hovered and hovered.birth, hovered and hovered.fn
	hovered = false
	if spot then
		local newest = spot.birth == birth and spot.element and value_of(spot, "on_hover")
		handle(spot, "on_hover", type(newest) == "function" and newest or fn, false)
	end
end

-- Actions ----------------------------------------------------------------------------------------------------------------------------------

-- Calls fn(on_action) for an element and for every component around it that was given one, from the inside to the outside.
local function each_on_action(spot, fn)
	local own, up = spot.element.on_action, spot.parent
	if type(own) == "table" then
		fn(own)
	end
	while up and up.kind do
		local given = up.kind.declared.on_action == nil and rawget(up.options, "on_action")
		if type(given) == "table" then
			fn(given)
		end
		up = up.parent
	end
end

-- on_action is asked entry by entry, the outermost one counts. Returns whether somebody wants this action.
function core.action(node, birth, name)
	core.update()
	local spot, found = spot_at(node, birth), nil
	if spot then
		each_on_action(spot, function(on_action)
			found = on_action[name] or found
		end)
	end
	if type(found) ~= "function" then
		return false
	end
	handle(spot, name, found)
	return true
end

-- The names of the actions that an element wants and that do not belong to the UI
function core.actions_of_game(node, birth)
	local spot, names, seen = spot_at(node, birth), {}, {}
	if spot then
		each_on_action(spot, function(on_action)
			for name, fn in next, on_action do
				if fn and type(name) == "string" and not seen[name] and name:sub(1, 3) ~= "ui." then
					seen[name] = true
					names[#names + 1] = name
				end
			end
		end)
	end
	sort(names)
	return names
end

-- Tooltips ---------------------------------------------------------------------------------------------------------------------------------

local tip_owner, tip_birth = nil, nil -- whose function describes the tooltip

-- Shows the tooltip of an element, or its own text when that was cut. Without an element it goes away. Returns its number, or -1.
function core.tooltip(node, birth, is_cut)
	local spot = node and spot_at(node, birth)
	local value = spot and value_of(spot, is_cut and "text" or "tooltip")
	if type(value) ~= "function" then
		tip_owner = nil
		local box = value and cpp.require("mle/ui/tooltip")
		protected(describe_tip, tip, kind_of(box) and box({ text = value }) or false)
	elseif tip.kind and tip_owner == spot and tip_birth == birth then -- its component has made it anew, but it is the same tooltip
		if tip.kind.fn ~= value then
			tip.kind.fn = value
			protected(run, tip)
		end
	else
		tip_owner, tip_birth = spot, birth
		protected(describe_tip, tip, new_component("tooltip", {}, value)({}))
	end
	if root.reorder then
		order(root)
	end
	return node_of(tip) or -1
end

function core.tooltip_node()
	return node_of(tip) or -1
end

-- Drag and drop ----------------------------------------------------------------------------------------------------------------------------

local last_drop = nil
local over_spot, over_birth = nil, nil -- the place in live.drag
change("drag", false, "C++")

-- live.drag: what hangs at the cursor, over which place, and whether it can lie there. Without an element it is false.
function core.drag(node, birth, place, place_birth, ok)
	local spot, over = node and spot_at(node, birth), place and spot_at(place, place_birth)
	local item, drop, old = spot and value_of(spot, "drag"), over and value_of(over, "drop") or false, values.drag
	local is_there = over_spot == over and over_birth == place_birth
	over_spot, over_birth = over, place_birth
	if spot and old and is_there and old.ok == ok and same(old.item, item, 0) and same(old.over, drop, 0) then
		return -- it comes often, and an element that makes its `drag` anew in every run would run for ever
	end
	change("drag", spot and { item = item, over = drop, ok = ok } or false, "C++")
end

-- holder: the element whose `accepts` is asked
function core.accepts(node, birth, place, place_birth, holder, holder_birth)
	local spot, over, asks = spot_at(node, birth), spot_at(place, place_birth), spot_at(holder, holder_birth)
	local fn = asks and value_of(asks, "accepts")
	if not spot or not over or type(fn) ~= "function" then
		return false
	end
	local ok, result = xpcall(fn, cpp.add_traceback, value_of(spot, "drag"), value_of(over, "drop"))
	if not ok then
		cpp.report(path(asks), result, { fn }, nil, "accepts")
	end
	return ok and result and true or false
end

-- holder: the element whose `on_drop` is called
function core.drop(node, birth, place, place_birth, holder, holder_birth)
	local spot, over = spot_at(node, birth), spot_at(place, place_birth)
	if spot and over then
		last_drop = value_of(spot, "drag")
		core.send(holder, holder_birth, "on_drop", last_drop, value_of(over, "drop"))
	end
end

-- Whether this element is what was put down last. It can be a new one, then its item has the same id.
function core.dropped(node, birth)
	local spot = spot_at(node, birth)
	local item = spot and value_of(spot, "drag")
	return item ~= nil and item ~= false and (item == last_drop or id_of(item) ~= nil and id_of(item) == id_of(last_drop))
end

-- For C++ ----------------------------------------------------------------------------------------------------------------------------------

function core.view_data(node, birth)
	local spot = spot_at(node, birth)
	return spot and value_of(spot, "view_data") or nil
end

-- The number of an element, or -1. "option 2/name" is the name inside of option 2, and "options/2" the second child when it has no name.
function core.find(name)
	local function search_in(spot, wanted)
		if tostring(name_of(spot)) == wanted then
			return spot
		end
		local found = spot.inner and search_in(spot.inner, wanted)
		for i = 1, #spot do
			found = found or search_in(spot[i], wanted)
		end
		return found
	end
	local found = root
	for wanted in name:gmatch("[^/]+") do
		local inside = found == root and tip.kind and search_in(tip, wanted) or nil
		for i = 1, #found do
			inside = inside or search_in(found[i], wanted)
		end
		inside = inside or found ~= root and found[tonumber(wanted)]
		while inside and inside.inner do
			inside = inside.inner
		end
		if not inside or not inside.node then
			return -1
		end
		found = inside
	end
	return found.node
end

-- What somebody has called an element: when a component has made it, that is the name that the component was given. Without one its number
function core.name(node)
	local spot = spot_of[node]
	local found = spot and name_of(spot)
	while spot and spot.parent and spot.parent.kind do
		spot = spot.parent
		if spot.parent ~= root or not found then -- a screen only has the name of its file
			found = name_of(spot) or found
		end
	end
	for i = 1, not found and spot and spot.parent and #spot.parent or 0 do
		found = spot.parent[i] == spot and i or found
	end
	return tostring(found or "")
end

function core.path(node)
	return spot_of[node] and path(spot_of[node]) or ""
end

-- C++ has found a mistake in an element later, not while it has read the keys.
function core.report(node, key, text)
	if spot_of[node] then
		report(spot_of[node], key, text)
	end
end

setmetatable(ui, {
	__index = function(_, name)
		error(("there is no ui.%s, only: %s"):format(tostring(name), names_in(ui)), 2)
	end,
})
local for_scripts = new_shared(ui, function(_, name)
	error(("ui.%s cannot be changed, because everybody uses it"):format(tostring(name)), 2)
end)
return core, for_scripts, live, tr

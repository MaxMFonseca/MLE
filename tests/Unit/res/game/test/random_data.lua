-- Random changes of what test/components.lua shows
local random = math.random
local data = { runs = 0, unneeded = {}, everything = false }

-- A component tells what it has got and read in this run. When it is the same as in the last one, it has run for nothing.
function data.ran(name, memo, ...)
	local count = select("#", ...)
	local same = memo.count == count
	for i = 1, count do
		local value = select(i, ...)
		same = same and (rawequal(memo[i], value) or value ~= value and memo[i] ~= memo[i])
		memo[i] = value
	end
	memo.count = count
	data.runs = data.runs + 1
	if same and not data.everything then
		data.unneeded[#data.unneeded + 1] = name
	end
end

local function pick(list) return list[random(#list)] end
local function value() return pick({ false, true, 1, 2, 3, 3, 0.5, "a", "some text", 0 / 0 }) end

local count = 0
local function new_row(depth)
	count = count + 1
	local row = { id = count, n = random(9), kind = pick({ "text", "text", "leaf", "nothing", "box" }), key = pick({ "a", "b", "c" }), rows = {} }
	for i = 1, depth > 0 and random(0, 3) or 0 do row.rows[i] = new_row(depth - 1) end
	return row
end

-- Whoever changes a list or an item makes a new one. The other items stay the same tables.
local function changed(rows, depth)
	local new = {}
	for i, row in ipairs(rows) do new[i] = row end
	local action, i, k = random(8), random(math.max(1, #new)), random(math.max(1, #new))
	if action <= 2 or #new == 0 then
		table.insert(new, random(#new + 1), new_row(depth))
	elseif action == 3 then
		table.remove(new, i)
	elseif action == 4 then
		new[i], new[k] = new[k], new[i]
	elseif action == 5 then
		new[i] = table.merged(new[i], { n = random(9) })
	elseif action == 6 then
		new[i] = table.merged(new[i], { kind = pick({ "text", "leaf", "nothing", "box" }), key = pick({ "a", "b", "c" }) })
	elseif action == 7 then
		table.sort(new, function(a, b) return a.n < b.n or a.n == b.n and a.id < b.id end)
	else
		new[i] = table.merged(new[i], { rows = changed(new[i].rows, 0) })
	end
	return #new > 12 and {} or new
end

function data.start(seed)
	math.randomseed(seed)
	live.a, live.b, live.c, live.d = 1, "a", false, "d"
	live.title, live.look, live.order, live.rows = "title", false, 1, {}
end

local CHANGES = {
	function() live.a = value() end,
	function() live.b = value() end,
	function() live.c = value() end,
	function() live.d = pick({ "d", "e", false }) end,
	function() live.rows = changed(live.rows, 2) end,
	function() live.rows = changed(live.rows, 2) end,
	function() live.rows = changed(live.rows, 2) end,
	function() live.title = pick({ "title", "another title", 5 }) end,
	function() live.look = pick({ false, { padding = 5, background = "red500" }, { padding = 5, hover = { color = "blue500" } } }) end,
	function() live.order = random(4) end,
	function() cvars["ui.language"] = pick({ "en", "de" }) end,
}
function data.change()
	for _, change in ipairs(CHANGES) do -- One value twice could be the old one again.
		if random(6) == 1 then change() end
	end
end

return data

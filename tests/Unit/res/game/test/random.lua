-- Random trees of elements, and random changes of them. They are numbers of math.random(), so a seed always gives the same ones.
local random = math.random

local function pick(list) return list[random(#list)] end

local TEXTS = {
	"a", "Hello", "Standardeinstellungen", "two words", "some more words that wrap when there is little room", "x-ray yes-no", "", " ", "two\nlines\n",
	"Ge\194\173schwin\194\173dig\194\173keits\194\173er\194\173h\195\182\194\173hung", "<red400>12</> gold <icons/gold.png> or <b>nothing</>", 1234.5,
}
local function size() return pick({ false, false, false, "rest", "rest", "50%", "33.3%", "100%", 0, 40, 120.5, 333, 5000 }) end
local function look() return pick({ false, { background = "red500", x = 5 }, { opacity = 0.5 } }) end

local VALUES = {
	width = size, height = size,
	min_width = function() return pick({ false, false, 60 }) end, max_width = function() return pick({ false, false, 200 }) end,
	min_height = function() return pick({ false, false, 30 }) end, max_height = function() return pick({ false, false, 90 }) end,
	aspect = function() return pick({ false, false, false, 1, 2.5 }) end,
	gap = function() return pick({ false, 0, 7, 20 }) end,
	padding = function() return pick({ false, 5, { x = 10, y = 3 }, { left = 20 } }) end,
	align = function() return pick({ false, "center", "right", "bottom", "bottom_right", "top" }) end,
	font = function() return pick({ false, false, "test" }) end,
	font_size = function() return pick({ false, false, 14, 40 }) end,
	bold = function() return random() < 0.2 end,
	max_lines = function() return pick({ false, false, 1, 2 }) end,
	scroll = function() return pick({ false, false, false, false, "x", "y", "free" }) end,
	at = function()
		return pick({ false, false, false, false, false, "center", "fill", "bottom_right", "above", "below", "left_of", "right_of", { "30%", 20 }, { 1, 2, 3 } })
	end,
	scale = function() return pick({ false, false, 0.5 }) end,
	background = function() return pick({ false, "slate700", { top = "red500", bottom = "black" } }) end,
	hover = look, flash = function() return pick({ false, { on = random(3), color = "red500" } }) end,
	x = function() return pick({ false, false, 10 }) end,
	style = function() return pick({ false, false, false, { width = 90, gap = 4, bold = true }, { height = "rest", padding = 8, align = "bottom" } }) end,
}
local KEYS = {}
for key in pairs(VALUES) do KEYS[#KEYS + 1] = key end
table.sort(KEYS)

local count = 0
local tree = nil

-- A node: { id =, name =, keys = {}, kind =, list =, up =, [1], [2], ... }. Whoever changes one makes a new one, and new ones around it.
local function new_node(depth, up)
	count = count + 1
	local node = { id = count, name = random() < 0.6 and "n" .. count, keys = {}, up = up, list = pick({ false, false, "rows", "elements", "component" }) }
	for _, key in ipairs(KEYS) do
		if random() < 0.35 then node.keys[key] = VALUES[key]() end
	end
	if depth == 0 or random() < 0.2 then
		node.kind = pick({ "text", "text", "text", "image", "line", "field", "empty" })
		node.text = pick(TEXTS)
	else
		node.kind = pick({ "column", "column", "row", "row", "wrap", "grid", "component" })
		for i = 1, random(4) do node[i] = new_node(depth - 1, node) end
	end
	return node
end

local function renewed(node)
	local new = {}
	for key, value in pairs(node) do new[key] = value end
	new.keys = {}
	for key, value in pairs(node.keys) do new.keys[key] = value end
	for _, child in ipairs(new) do child.up = new end
	if node.up then
		new.up = renewed(node.up)
		new.up[table.find(new.up, node)] = new
	else
		tree = new
	end
	return new
end

local function collect(node, list)
	list[#list + 1] = node
	for _, child in ipairs(node) do collect(child, list) end
	return list
end

local function change_one()
	local all = collect(tree, {})
	if #all < 5 or #all > 60 or random() < 0.02 then
		tree = new_node(4)
		return
	end
	local node, what = renewed(pick(all)), random()
	if what < 0.65 then
		local key = pick(KEYS)
		node.keys[key] = VALUES[key]()
	elseif what < 0.75 then
		node.text = pick(TEXTS)
	elseif what < 0.83 then
		if #node > 0 then table.remove(node, random(#node)) end
	elseif what < 0.92 then
		table.insert(node, random(#node + 1), new_node(2, node))
	elseif what < 0.96 then
		if #node > 1 then table.insert(node, random(#node), table.remove(node, random(#node))) end
	else
		node.kind = pick({ "column", "row", "wrap", "grid", "component", "text", "image" })
		for i = 1, #node do node = renewed(node[i]).up end -- whether they have a cell depends on this kind
	end
end

local box = ui.component({ around = 3 }, function(o) return { gap = o.around, padding = o.around, dir = "row", style = { align = "top" }, ui.each(o) } end)

-- The keys of a table in another order. Lua goes through them in the order of their places, and that depends on what was there before.
local function shuffled(keys)
	local names, new = {}, {}
	for name in pairs(keys) do names[#names + 1] = name end
	for i = 1, random(0, 20) do new["unused" .. i] = true end
	for i = #names, 1, -1 do
		local name = table.remove(names, random(i))
		new[name] = keys[name]
	end
	for i = 1, 20 do new["unused" .. i] = nil end
	return new
end

local describe
local row = ui.component({ item = ui.needed }, function(o) return describe(o.item) end)
local is_shuffled = false

local function children_of(node, element)
	if node.list == "rows" then
		element[1] = ui.each(node, describe)
	elseif node.list == "component" then
		element[1] = ui.each(node, row)
	elseif node.list == "elements" then
		element[1] = ui.each(table.map(node, describe))
	else
		for i, child in ipairs(node) do element[i] = describe(child) end
	end
end

function describe(node)
	local element = { name = node.name }
	for key, value in pairs(node.keys) do element[key] = value end
	local is_leaf = #node == 0
	if node.kind == "text" and is_leaf then
		element.text = node.text
	elseif node.kind == "image" and is_leaf then
		element.image = node.id % 2 == 0 and "icons/gold.png" or "icons/wide.png"
	elseif node.kind == "line" and is_leaf then
		element.line, element.thickness = { 0, 0, 50, 20 }, 3
	elseif node.kind == "field" and is_leaf then
		element.field = "typed"
	elseif node.kind == "row" then
		element.dir = "row"
	elseif node.kind == "wrap" then
		element.dir, element.wrap = "row", true
	elseif node.kind == "grid" then
		element.columns = 1 + node.id % 4
	end
	if node.up and node.up.kind == "grid" and not element.at and node.id % 3 == 0 then
		element.cell = { 1 + node.id % (1 + node.up.id % 4), 1 + node.id % 5 }
	end
	children_of(node, element)
	element = is_shuffled and shuffled(element) or element
	return node.kind == "component" and box(element) or element
end

return {
	start = function(seed)
		math.randomseed(seed)
		tree = new_node(4)
	end,
	change = function() for _ = 1, random(3) do change_one() end end,
	describe = function() return describe(tree) end,
	shuffle = function(on) is_shuffled = on end,
	-- For somebody who looks for a mistake
	print = function()
		local function show(node, depth)
			local parts = { ("  "):rep(depth) .. node.kind .. " " .. node.id }
			for _, key in ipairs(KEYS) do
				if node.keys[key] then parts[#parts + 1] = key .. "=" .. (type(node.keys[key]) == "table" and "{}" or tostring(node.keys[key])) end
			end
			print(table.concat(parts, " "))
			for _, child in ipairs(node) do show(child, depth + 1) end
		end
		show(tree, 0)
	end,
}

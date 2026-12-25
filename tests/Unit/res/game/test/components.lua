-- Small components that keep, read and pass on everything that they can. What they show is random, see test/random_data.lua
local data = require("test/random_data")

local leaf
leaf = ui.component({ key = "a", value = false, tint = "" }, function(o)
	local self = ui.state{ memo = {} }
	local value = live[o.key]
	data.ran("leaf", self.memo, o.key, o.value, o.tint, value)
	if value == 2 then
		return false
	elseif value == 3 then
		return leaf{ key = "d", value = o.value }
	end
	return { name = "leaf", text = tostring(value) .. o.tint, x = o.value }
end)

local box = ui.component({ title = "" }, function(o)
	local self = ui.state{ open = false }
	return {
		name = "box", border = self.open and 1 or 0, on_click = function() self.open = not self.open end,
		{ name = "title", text = o.title },
		self.open and { name = "inside", ui.each(o) },
		self.open and live.b == "a" and leaf{ key = "b", tint = " in a box" },
	}
end)

local row
row = ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ count = 0, memo = {} }
	local item = o.item
	data.ran("row", self.memo, item, self.count, item.kind == "text" and cvars["ui.language"])
	if item.kind == "nothing" then
		return false
	elseif item.kind == "leaf" then
		return leaf{ key = item.key, value = item.n }
	elseif item.kind == "box" then
		return box{ title = item.n, ui.each(item.rows, row) }
	end
	return {
		name = "text", border = self.count, on_click = function() self.count = (self.count + 1) % 3 end,
		{ text = tr("test.row", { n = item.n }) },
		ui.each(item.rows, row),
	}
end)

return ui.component({ heading = "heading" }, function(o)
	local self = ui.state{ memo = {} }
	local rows, order = live.rows, live.order
	data.ran("page", self.memo, rows, order, live.title, live.look)
	local parts = {
		{ name = "top", text = o.heading },
		leaf{ key = "a" },
		leaf{ key = "b", tint = " b" },
		box{ name = "first", title = live.title, style = live.look, ui.each(rows, row) },
		{ name = "plain", ui.each(rows, function(item) return { name = "row " .. item.id, text = item.n } end) },
		order > 2 and ui.each(rows, row),
	}
	if order == 2 then
		parts[1], parts[2], parts[4], parts[5] = parts[5], parts[4], parts[2], parts[1]
	elseif order == 4 then
		parts[2], parts[3] = false, nil
	end
	parts.name = "page"
	return parts
end)

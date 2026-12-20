local tooltip = require("mle/ui/tooltip")
local SPACING = 100

local function link(l) -- from one node to the other, in a curve
	local x1, y1, x2, y2 = l.x1 * SPACING, l.y1 * SPACING, l.x2 * SPACING, l.y2 * SPACING
	local bend = (x2 - x1) / 2
	return { line = { x1, y1, x1 + bend, y1, x2 - bend, y2, x2, y2 }, thickness = 4, color = l.open and "cyan400" or "slate600" }
end

local skill_node = ui.component({ item = ui.needed }, function(o)
	local node = o.item
	local open = node.level > 0
	return {
		at = { node.x * SPACING, node.y * SPACING }, width = 64, height = 64, radius = 10, image = node.icon,
		tint = open and "white" or node.available and "slate400" or "slate600",
		border = 3, border_color = node.level == node.max and "amber400" or open and "cyan400" or "slate600", first = node.start,
		hover = { border_color = "white", scale = 1.12 }, transition = 0.1,
		tooltip = function() return tooltip{ title = node.name, text = node.description } end,
		on_click = function() G.buy_skill_node(node.id) end, on_right_click = function() G.refund_skill_node(node.id) end,
		{ at = "bottom_right", x = 6, y = 6, padding = { x = 5 }, radius = 4, background = "slate900", text = node.level .. "/" .. node.max, font_size = 14 },
	}
end)

return ui.component(function()
	local tree = live.skill_tree
	return {
		width = "rest", height = "rest", image = tree.background, image_fit = "cover",
		{ name = "tree", width = "rest", height = "rest", scroll = "free", zoom = { 0.5, 2 }, ui.each(tree.links, link), ui.each(tree.nodes, skill_node) },
		{ name = "points", at = "top_right", x = -20, y = 20, text = tr("tree.points", { n = tree.points }), font_size = 26 },
	}
end)

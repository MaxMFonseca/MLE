-- 500 cells with 4 elements each. A cell is a component, so it only runs when its item is another one.
local cell = ui.component({ item = ui.needed }, function(o)
	local item = o.item
	return {
		width = "rest", height = 44, radius = 4, border = 1, border_color = "slate600", background = "slate800",
		hover = { border_color = "white" }, on_click = function() live.selected = item.id end, tooltip = function() return { text = item.name } end,
		{ at = "left", x = 4, width = 34, height = 34, image = item.icon },
		{ at = "bottom_right", x = -4, y = -2, text = item.count, font_size = 14 },
		{ at = "top_right", x = -3, y = 3, width = 6, height = 6, radius = 3, background = item.count > 50 and "amber500" or "slate500" },
	}
end)

return ui.component(function()
	return {
		modal = true, width = 1700, padding = 20, columns = 25, gap = 4, background = "slate900/92", border = 2, border_color = "slate500", radius = 8,
		ui.each(live.items, cell),
	}
end)

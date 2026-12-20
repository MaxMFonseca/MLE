local tooltip = require("mle/ui/tooltip")

return ui.component({ item = ui.needed }, function(o)
	local s = o.item
	local pips = { at = "bottom", y = -5, dir = "row", gap = 3 }
	for i = 1, s.max_charges > 1 and s.max_charges or 0 do
		pips[i] = { width = 7, height = 7, radius = 1, border = 1, border_color = "slate400", background = i <= s.charges and "amber500" or "slate400/30" }
	end
	return {
		width = 76, height = 76, radius = 6, border = 2, border_color = "slate500", background = "slate800", image = s.icon,
		tooltip = function() return tooltip{ title = s.name, text = s.description } end,
		s.seconds > 0 and { at = "fill", background = "black/65", filled = s.waits, filled_from = "clock" },
		s.seconds > 0 and { name = "seconds", at = "center", text = s.seconds, font_size = 30, bold = true, outline = 2 },
		pips,
		{ at = "bottom_left", x = -6, y = 6, padding = { x = 5 }, radius = 4, background = "slate900", text = ("<key:%s>"):format(s.action), font_size = 16 },
	}
end)

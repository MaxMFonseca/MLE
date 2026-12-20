-- swatches{ item = "show.fog.color" }: a CVar that is the name of a color
return ui.component({ item = ui.needed }, function(o)
	return {
		width = "rest", padding = { x = 10, y = 6 }, gap = 8,
		{ text = tr(o.item) },
		{ dir = "row", gap = 6, wrap = true, width = "rest",
			ui.each(cvars.info(o.item).choices, function(name)
				local is_on = cvars[o.item] == name
				return {
					name = name, width = 26, height = 26, radius = 13, background = name, border = is_on and 3 or 1, border_color = is_on and "white" or "ink_line",
					hover = { scale = 1.15 }, transition = 0.1, on_click = function() cvars[o.item] = name end,
				}
			end),
		},
	}
end)

-- tooltip{ text = , title = }. `tooltip = "text"` of an element makes this box too
return ui.component({ text = ui.needed, title = false }, function(o)
	return {
		padding = 12, gap = 6, max_width = 380, background = "slate900/95", border = 1, border_color = "slate500", radius = 6, shadow = 10,
		o.title and { text = o.title, bold = true, font_size = 22 },
		{ text = o.text, font_size = 18, color = "slate200" },
	}
end)

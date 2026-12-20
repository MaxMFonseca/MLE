-- bar{ value = 87, max = 120, color = "green500", before = "+12 ", note = "2.5/s", hits = 3 }: the slash is always in the middle
return ui.component({ value = ui.needed, max = ui.needed, color = ui.needed, before = "", note = false, hits = false }, function(o)
	return {
		width = "rest", height = 34, radius = 5, background = "slate900/80", border = 2, border_color = "slate400",
		flash = o.hits and { on = o.hits, border_color = "red100", time = 0.3 },
		{ at = "fill", background = o.color, filled = o.value / o.max, transition = 0.1, flash = o.hits and { on = o.hits, background = "red200", time = 0.3 } },
		{ at = "fill", dir = "row", gap = 6,
			{ width = "rest", align = "right", text = o.before .. o.value },
			{ text = "/" },
			{ width = "rest", text = o.max },
		},
		{ at = "right", x = -8, text = o.note, font_size = 16 },
	}
end)

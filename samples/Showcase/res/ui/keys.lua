-- keys{ list = { { "<key:showcase.move>", "hud.walk" }, ... } }: what the keys do, in one strip
return ui.component({ list = ui.needed }, function(o)
	return {
		dir = "row", wrap = true, gap = 20, max_width = live.panel and 672 or 1248, padding = { x = 14, y = 9 }, radius = 10, background = "ink/75", font_size = 16,
		ui.each(o.list, function(item)
			return { name = item[2], dir = "row", gap = 8, { text = item[1], bold = true }, { text = tr(item[2]), color = "slate200" } }
		end),
	}
end)

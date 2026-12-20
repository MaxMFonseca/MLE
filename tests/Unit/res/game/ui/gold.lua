return ui.component(function()
	local self = ui.state{ open = false }
	return {
		at = "top_left", x = 16, y = 16, padding = 12, gap = 8, radius = 6, background = "slate900/90",
		{ text = "<amber400>" .. live.gold .. "</> gold", color = "slate300", hover = { color = "white" }, on_click = function() self.open = not self.open end },
		self.open and { text = "Found in " .. live.map, font_size = 16 },
	}
end)

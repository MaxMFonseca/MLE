return ui.component(function()
	return {
		width = 420, height = "rest", radius = 8, background = { top = "slate800", bottom = "slate950" }, view = "character", -- C++ turns it while a button holds it
		{ at = "bottom", y = -12, text = live.character.name, font_size = 26, bold = true },
	}
end)

local settings = require("mle/ui/settings")

local ENTRY = {
	font_size = 44, bold = true, color = "slate400", outline = 3, outline_color = "slate800", hover = { color = "cyan500", x = 8 }, transition = 0.1,
}

return ui.component(function()
	local self = ui.state{ settings = false }
	return {
		modal = true, at = "fill", image = "camp/1.png", crop = { 2410, 485, 2600, 1462 }, image_fit = "cover",
		{ at = "right", height = "93%", aspect = 1, view = "violet" },
		{ at = "left", x = 120, height = "100%", gap = 30, align = "left",
			{ image = "ui/Logo.png", height = "39%" },
			{ name = "buttons", x = 40, gap = 4,
				{ name = "play", style = ENTRY, text = tr("menu.play"), on_click = G.play_game },
				{ name = "achievements", style = ENTRY, text = tr("menu.achievements"), on_click = G.show_achievements },
				{ name = "gallery", style = ENTRY, text = tr("menu.gallery"), on_click = G.model_preview },
				{ name = "settings", style = ENTRY, text = tr("menu.settings"), on_click = function() self.settings = true end },
				{ name = "credits", style = ENTRY, text = tr("menu.credits"), on_click = G.show_credits },
				{ name = "quit", style = ENTRY, text = tr("menu.quit"), on_click = C.stop },
			},
		},
		{ at = "bottom_left", x = 16, y = -10, text = "Wisp " .. C.version, color = "cyan500" },
		self.settings and settings{ on_close = function() self.settings = false end },
	}
end)

-- What the player sees above the room. The game writes live.health, dash, wave, left, kills and dead in every step.

return ui.component(function()
	return {
		at = "fill",
		{
			at = "bottom_left",
			padding = 32,
			gap = 10,
			dir = "row",
			{ width = 40, height = 40, image = "icons/health.png", tint = "red400" },
			{
				width = 380,
				height = 34,
				background = "slate900/85",
				border = 2,
				border_color = "slate400",
				radius = 6,
				shadow = 10,
				{ at = "fill", background = { top = "red400", bottom = "red700" }, filled = live.health },
				{ at = "center", text = ("%d"):format(math.ceil(live.health * 100)), font_size = 18, bold = true, outline = 2 },
			},
			{
				width = 120,
				height = 34,
				background = "slate900/85",
				border = 2,
				border_color = "slate500",
				radius = 6,
				shadow = 10,
				{ at = "fill", background = "sky700/70", filled = 1 - live.dash },
				{ at = "center", text = "<key:arena.dash>", font_size = 16, outline = 2 },
			},
		},
		live.wave > 0 and {
			at = "top",
			padding = 24,
			gap = 2,
			align = "top",
			{ text = "Wave " .. live.wave, font_size = 30, bold = true, color = "amber200", outline = 3 },
			{ text = live.left .. " left", font_size = 18, color = "slate200", outline = 2 },
		},
		{ at = "top_right", padding = 32, { text = "<icons/skull.png> " .. live.kills, font_size = 28, outline = 2 } },
		live.dead and {
			at = "center",
			gap = 14,
			padding = 40,
			align = "center",
			background = "black/60",
			radius = 12,
			{ text = "You are dead", font_size = 48, bold = true, color = "red300", outline = 3 },
			{ text = "<key:arena.again> to fight again", font_size = 22 },
		},
	}
end)

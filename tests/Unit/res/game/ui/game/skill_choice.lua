return ui.component(function()
	return {
		modal = "slate900/70", width = "100%", dir = "row", align = "center", gap = 24, padding = { x = 24 },
		ui.each(live.choice, function(skill, i)
			return {
				name = "option " .. i, width = "rest", max_width = 420, height = "rest", padding = 24, gap = 12, align = "top",
				background = "slate800/92", border = 2, border_color = "slate400", radius = 7,
				hover = { background = "slate600/94", border_color = "slate100" }, transition = 0.1, enter = { opacity = 0, y = 40, time = 0.15 + i * 0.05 },
				on_click = function() G.select_skill(i) end,
				{ image = skill.icon, width = 96, height = 96 },
				{ name = "name", text = skill.name, font_size = 26, bold = true, align = "center" },
				{ name = "description", text = skill.description, font_size = 18, color = "slate200", align = "center" },
			}
		end),
	}
end)

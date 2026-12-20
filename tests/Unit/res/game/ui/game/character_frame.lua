local bar = require("ui/bar")
return ui.component(function()
	local h, s, xp = live.health, live.shield, live.xp
	return {
		name = "character", width = 460, dir = "row", gap = 6,
		{ width = 112, height = 112, radius = 8, border = 2, border_color = "slate400", view = "player_face" },
		{ name = "bars", width = "rest", gap = 4,
			bar{ name = "health", color = "green500", value = h.value, max = h.max, hits = h.hits,
				before = h.overheal > 0 and ("<green200>+%d</> "):format(h.overheal), note = ("%.1f/s"):format(h.regen) },
			bar{ name = "shield", color = "blue500", value = s.value, max = s.max, note = s.wait > 0 and ("%ds"):format(s.wait) or ("%.1f/s"):format(s.regen) },
			bar{ name = "xp", color = "blue900", value = xp.value, max = xp.max, note = "Lv " .. xp.level, height = 24 },
		},
	}
end)

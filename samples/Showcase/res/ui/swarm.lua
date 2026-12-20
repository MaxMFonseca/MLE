-- How the fight goes, while somebody plays it. The game writes live.stage four times in a second.
-- While the panel is open, it stands in the middle of what is left.
local LEFT = -288

local last = ui.component({ kills = ui.needed }, function(o)
	return {
		name = "last", at = "below", y = 10, padding = { x = 14, y = 8 }, radius = 10, background = "ink/75", text = tr("swarm.last", { n = o.kills }), font_size = 18,
		opacity = 0, enter = { opacity = 1, time = 8 },
	}
end)

-- A weapon has the color of its light.
local function weapon(name, count, color)
	return count > 0 and { name = name, dir = "row", gap = 7,
		{ width = 10, height = 10, radius = 5, background = color }, { text = tr("swarm." .. name, { n = count }) },
	}
end

return ui.component(function()
	local s = live.stage
	local is_low = s.health < 0.35
	return {
		at = "top", x = live.panel and LEFT or 0, y = 16, transition = 0.2, width = 420, padding = { x = 16, top = 10, bottom = 12 }, gap = 8, radius = 12, background = "ink/75", align = "top",
		{ dir = "row", width = "rest", font_size = 18,
			{ name = "level", width = "rest", text = tr("swarm.level", { n = s.level }), bold = true },
			{ name = "time", text = ("%d:%02d"):format(math.floor(s.seconds / 60), s.seconds % 60), font_size = 24, bold = true },
			{ name = "kills", width = "rest", align = "right", text = tr("swarm.kills", { n = s.kills }), color = "slate200" },
		},
		{ name = "health", width = "rest", height = 12, radius = 6, background = "black/60",
			{ at = "fill", radius = 6, background = "red500", filled = s.health, transition = 0.25, loop = is_low and { background = "red300", time = 0.5 } },
		},
		{ name = "progress", width = "rest", height = 5, radius = 2, background = "black/60",
			{ at = "fill", radius = 2, background = "cyan400", filled = s.progress, transition = 0.25 },
		},
		{ name = "weapons", dir = "row", gap = 18, font_size = 15, color = "slate200",
			weapon("fireballs", s.fireballs, "orange400"), weapon("orbs", s.orbs, "blue300"), weapon("bolts", s.bolts, "fuchsia400"),
		},
		s.last_kills >= 0 and last{ name = "last " .. s.last_kills, kills = s.last_kills },
	}
end)

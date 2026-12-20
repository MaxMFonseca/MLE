-- What the engine has measured, in milliseconds. The game writes live.performance.
return ui.component(function()
	-- Below the bar of the fight, which needs the top
	local y = live.scene == "swarm" and live.mode == "play" and 150 or 16
	return {
		at = "top_left", x = 16, y = y, padding = 12, gap = 2, width = 420, max_height = 640 - y, scroll = "y", radius = 10, background = "ink/85", font_size = 15,
		{ dir = "row", width = "rest", color = "slate400", { width = "rest", text = tr("performance.what") }, { width = 70, text = tr("performance.usual") }, { width = 60, text = tr("performance.worst") } },
		ui.each(live.performance, function(line)
			return {
				dir = "row", width = "rest", color = line.depth == 0 and "amber200" or "slate200",
				{ width = "rest", padding = { left = line.depth * 14 }, text = ui.plain(line.name), max_lines = 1 },
				{ width = 70, text = ("%.2f"):format(line.ms) },
				{ width = 60, text = ("%.1f"):format(line.worst) },
			}
		end),
	}
end)

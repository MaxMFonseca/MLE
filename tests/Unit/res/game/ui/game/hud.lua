local bar, character_frame, skill_icon = require("ui/bar"), require("ui/game/character_frame"), require("ui/game/skill_icon")

local function message(m) -- comes in from the side, fades when it is gone, and moves up when others are gone
	return {
		text = m.text, padding = { x = 14, y = 8 }, radius = 5, background = "slate900/85",
		enter = { opacity = 0, x = 80, time = 0.2 }, exit = { opacity = 0, time = 0.5 }, glide = 0.2,
	}
end

return ui.component(function()
	local boss, prompt, edge = live.boss, live.prompt, 100 - 200 * cvars["ui.hud_margin"] .. "%"
	return {
		at = "fill",
		{ at = "fill", view = "enemy_marks" }, -- life bars and damage numbers, drawn by C++
		prompt and {
			name = "prompt", at = prompt.pos, y = -16, padding = { x = 12, y = 6 }, radius = 6, background = "slate900/85", text = "<key:game.use> " .. tr(prompt.text),
			enter = { opacity = 0, y = 0, time = 0.15 }, exit = { opacity = 0, time = 0.15 },
		},
		{ at = "center", width = edge, height = edge,
			boss and {
				name = "boss", at = "top", width = "60%", max_width = 900, gap = 6, align = "top",
				enter = { y = -140, time = 0.6 }, exit = { y = -140, time = 0.6 },
				{ text = boss.name, font_size = 28, bold = true, outline = 3 },
				bar{ value = boss.health, max = boss.max, color = "red600", hits = boss.hits },
			},
			{ name = "messages", at = "right", gap = 6, align = "right", ui.each(live.messages, message) },
			{ name = "minimap", at = "top_right", width = 220, height = 220, radius = 110, border = 3, border_color = "slate400", view = "minimap" },
			character_frame{ at = "bottom_left" },
			{ name = "skills", at = "bottom_right", dir = "row", gap = 10, ui.each(live.skills, skill_icon) },
		},
	}
end)

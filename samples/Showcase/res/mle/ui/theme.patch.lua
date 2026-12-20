local theme, colors = require("mle/ui/theme"), require("ui/scene_colors")

theme.panel = { background = "ink", border = 1, border_color = "ink_line", radius = 12, padding = 20, gap = 12, shadow = 14 }
theme.button = {
	background = "ink_light", border = 1, border_color = "ink_line", radius = 8, padding = { x = 18, y = 8 }, align = "center", font_size = 20,
	hover = { background = "ink_line", border_color = "slate300" }, pressed = { y = 2 }, transition = 0.1,
}
theme.row = { radius = 6, hover = { background = "ink_line/60" } }
theme.value = { width = 164, height = 28, padding = { x = 10 }, align = "center", radius = 6, background = "ink_light", border_color = "slate300" }
theme.ring = "white"

-- The accent is the light of the scene that is there. A mod can still set one for all of them.
theme.accent = nil
setmetatable(theme, { __index = function(_, name) return name == "accent" and colors.deep[live.scene] or nil end })

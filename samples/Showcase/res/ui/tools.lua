-- What the player can open while playing. Always in the same corner, and the panel opens below it.
local theme = require("mle/ui/theme")

local function tool(name, is_on, on_click)
	return {
		name = "open " .. name, dir = "row", gap = 8, padding = { x = 12, y = 6 }, radius = 7, background = is_on and theme.accent, transition = 0.1,
		hover = not is_on and { background = "ink_line" }, on_click = function() C.audio.play("show.click") on_click() end,
		{ text = tr("input.showcase." .. name) }, { text = "<key:showcase." .. name .. ">", bold = true },
	}
end

return ui.component(function()
	local is_open = live.panel
	return {
		dir = "row", gap = 2, padding = 4, radius = 10, background = "ink/75", font_size = 16,
		tool("panel", is_open, function() G.panel(not is_open) end),
		tool("photo", false, function() G.begin("photo") end),
		tool("menu", false, function() G.begin("menu") end),
	}
end)

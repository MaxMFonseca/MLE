-- While the next scene loads. The game writes live.loading.
local colors, title = require("ui/scene_colors"), require("ui/title")

return ui.component(function()
	local id = live.loading.scene
	return {
		at = "fill", background = "ink",
		{ name = "picture", at = "fill", image = "scenes/" .. id .. ".jpg", image_fit = "cover", opacity = 0.4, enter = { opacity = 0, time = 0.3 } },
		-- At the same place as over the ride that comes next
		title{ name = "title", item = id, at = "bottom_left", x = 40, y = -40, enter = { opacity = 0, time = 0.3 } },
		{ name = "bar", at = "bottom", width = "100%", height = 5, background = colors[id], filled = live.loading.part, transition = 0.15 },
	}
end)

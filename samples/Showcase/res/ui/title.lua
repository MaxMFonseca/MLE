-- title{ item = "cave" }: the name of a scene and what it is about
local colors = require("ui/scene_colors")

return ui.component({ item = ui.needed }, function(o)
	return {
		width = 660, gap = 8,
		{ name = "name", text = tr("scene." .. o.item), font_size = 64, bold = true, color = colors[o.item], outline = 2, outline_color = "ink/60" },
		{ name = "about", width = "rest", text = tr("scene." .. o.item .. ".about"), font_size = 20, color = "slate100", outline = 2, outline_color = "ink/60" },
	}
end)

-- a page that only this mod has
local button, theme = require("mle/ui/button"), require("mle/ui/theme")

return ui.component(function()
	return {
		style = theme.panel, modal = "black/60", width = 700, padding = 30, align = "top", on_back = ui.close,
		{ text = "Arena", font_size = 34, bold = true },
		{ text = ("%d kills until now"):format(live.statistics.kills) },
		button{ name = "back", text = tr("ui.back"), on_click = ui.close },
	}
end)

-- question{ text = , yes = , no = , on_yes = , on_no = }
local button, theme = require("mle/ui/button"), require("mle/ui/theme")

return ui.component({ text = ui.needed, yes = false, no = false, on_yes = ui.needed, on_no = ui.needed }, function(o)
	return {
		style = theme.panel, name = "question", modal = "black/50", max_width = 700, padding = 30, gap = 24, align = "top", on_back = o.on_no,
		enter = { opacity = 0, scale = 0.95, time = 0.12 },
		{ text = o.text, font_size = 26, align = "center" },
		{ dir = "row", gap = 16,
			button{ name = "yes", text = o.yes or tr("ui.yes"), on_click = o.on_yes },
			button{ name = "no", text = o.no or tr("ui.no"), on_click = o.on_no, first = true },
		},
	}
end)

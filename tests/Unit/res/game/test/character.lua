local view, theme = require("ui/lobby/character_view"), require("mle/ui/theme")

return ui.component(function()
	return { style = theme.panel, modal = true, width = 600, height = "90%", max_height = 700, align = "top", view{ name = "view" } }
end)

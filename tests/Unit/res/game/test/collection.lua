local collection, theme = require("ui/lobby/collection"), require("mle/ui/theme")

return ui.component(function()
	return { style = theme.panel, modal = true, width = "90%", max_width = 1500, height = "90%", max_height = 900, collection{} }
end)

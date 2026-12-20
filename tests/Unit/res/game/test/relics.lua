local relics, theme = require("ui/lobby/relics"), require("mle/ui/theme")

return ui.component(function()
	return { style = theme.panel, modal = true, width = 1100, height = 520, relics{} }
end)

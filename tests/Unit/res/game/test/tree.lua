local tree, theme = require("ui/lobby/skill_tree"), require("mle/ui/theme")

return ui.component(function()
	return { style = theme.panel, modal = true, width = "90%", height = "90%", tree{} }
end)

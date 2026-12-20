-- button{ text = "Play", on_click = G.play_game }, and every other key of an element
local theme = require("mle/ui/theme")

return ui.component({ selected = false }, function(o)
	return { style = theme.button, background = o.selected and theme.accent }
end)

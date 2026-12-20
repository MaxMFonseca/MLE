local dialogue = require("ui/dialogue")

local lines = {
	{
		portrait = "portraits/violet.png", crop = { 0, 0, 250, 250 },
		text = "I found this <icons/gold.png> near the <amber400>old gate</>. There must be a lot more of it, but the way down is full of <red400>wolves</>.",
	},
	{
		portrait = "portraits/violet.png", crop = { 251, 0, 250, 250 },
		text = "Will you go?",
		choices = { { text = "Of course", on_click = G.accept }, { text = "Not today", on_click = G.refuse } },
	},
}

return ui.component(function() return dialogue{ on_close = G.close, lines = lines } end)

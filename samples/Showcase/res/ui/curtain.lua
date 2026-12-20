-- Dark while one scene goes and the next one comes. A new scene opens it.
return ui.component(function()
	return live.curtain and { name = "dark", at = "fill", background = "black", enter = { opacity = 0, time = 0.3 } }
		or { name = "light", at = "fill", background = "black", opacity = 0, enter = { opacity = 1, time = 0.8 } }
end)

-- choices{ list = { value, ... }, value = , text_of = , on_change = , on_close = }: the list that opens below its parent
local theme = require("mle/ui/theme")

return ui.component({ list = ui.needed, value = ui.needed, text_of = tostring, on_change = ui.needed, on_close = ui.needed }, function(o)
	return {
		name = "choices", modal = true, at = "below", y = 4, width = "100%", max_height = 400, scroll = "y", on_back = o.on_close, on_outside = o.on_close,
		background = "slate900", border = 1, border_color = "slate500", radius = 6, shadow = 10,
		ui.each(o.list, function(value)
			return {
				style = theme.row, width = "rest", padding = { x = 14, y = 8 }, text = o.text_of(value), color = value == o.value and theme.accent,
				first = value == o.value, on_click = function() o.on_close() o.on_change(value) end,
			}
		end),
	}
end)

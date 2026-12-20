-- tabs{ list = { value, ... }, value = , text_of = , on_change = function(value) end }
local button = require("mle/ui/button")

return ui.component({ list = ui.needed, value = ui.needed, text_of = tostring, on_change = ui.needed }, function(o)
	local function turn(step) o.on_change(o.list[((table.find(o.list, o.value) or 1) - 1 + step) % #o.list + 1]) end
	return {
		dir = "row", gap = 8,
		on_action = { ["ui.previous_tab"] = function() turn(-1) end, ["ui.next_tab"] = function() turn(1) end },
		{ text = "<key:ui.previous_tab>" },
		ui.each(o.list, function(value)
			return button{ text = o.text_of(value), selected = value == o.value, first = value == o.value, on_click = function() o.on_change(value) end }
		end),
		{ text = "<key:ui.next_tab>" },
	}
end)

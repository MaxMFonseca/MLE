-- setting{ text = "Speed", value = 0.5, min = 0, max = 1, step = 0.05, on_change = function(value, done) end }: a line that shows a value and lets the
-- player change it. true or false is on or off, a number is a slider, with `list = { value, ... }` a list opens. done: the mouse has let go of the slider
local choices, theme = require("mle/ui/choices"), require("mle/ui/theme")

return ui.component({ text = false, value = ui.needed, on_change = ui.needed, min = 0, max = 1, step = 0.05, list = false, text_of = false }, function(o)
	local self = ui.state{ open = false }
	local value, accept, step, slide, part = o.value, nil, nil, nil, nil -- step(-1) and step(1): left and right. part: how far the slider is

	if o.list then
		accept = function() self.open = true end
		step = function(by)
			local place = table.find(o.list, value)
			if not place then -- nobody knows what is beside it
				return accept()
			end
			o.on_change(o.list[math.clamp(place + by, 1, #o.list)], true)
		end
	elseif type(value) == "boolean" then
		accept = function() o.on_change(not value, true) end
		step = accept
	else
		local function set(new, done) o.on_change(math.clamp(math.round(new, o.step), o.min, o.max), done) end
		accept = function() end -- so that it can be chosen
		step = function(by) set(value + by * o.step, true) end
		slide = function(share, done) set(o.min + (o.max - o.min) * share, done) end
		part = o.max > o.min and (value - o.min) / (o.max - o.min) or 0
	end

	return {
		style = theme.row, dir = "row", width = "rest", height = 48, padding = { x = 14 }, gap = 16, on_click = accept,
		on_action = { ["ui.left"] = function() step(-1) end, ["ui.right"] = function() step(1) end },
		o.text and { width = "rest", text = o.text },
		{
			style = theme.value, on_slide = slide,
			part and { at = "left", width = part * 100 .. "%", height = "100%", radius = 4, background = theme.accent .. "/50" },
			{ text = o.text_of and o.text_of(value) or type(value) == "boolean" and tr(value and "ui.on" or "ui.off") or value, color = value == false and theme.quiet },
			self.open and choices{ list = o.list, value = value, text_of = o.text_of or tostring, on_change = o.on_change, on_close = function() self.open = false end },
		},
	}
end)

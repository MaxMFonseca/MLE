-- dialogue{ lines = { { portrait = , crop = , text = , choices = { { text = , on_click = } } } }, on_close = }
local button = require("mle/ui/button")

return ui.component({ lines = ui.needed, on_close = ui.needed }, function(o)
	local self = ui.state{ line = 1, done = false } -- done: all letters of the line are there
	local line = o.lines[self.line]
	local choices = self.done and line.choices

	local function show(number)
		if number > #o.lines then return o.on_close() end
		self.line, self.done = math.max(1, number), false
	end

	return {
		name = "dialogue", modal = true, at = "bottom", y = -40, width = "90%", max_width = 1300, min_height = 280, gap = 20,
		image = "ui/crafting_page_9s.png", slice = 90, padding = { left = 470, top = 50, right = 50, bottom = 40 },
		on_click = not choices and function() if self.done then show(self.line + 1) else self.done = true end end, on_back = o.on_close,
		on_action = not choices and { ["ui.left"] = function() show(self.line - 1) end, ["ui.right"] = function() show(self.line + 1) end },
		{ at = "bottom_left", x = 10, y = -20, height = 440, image = line.portrait, crop = line.crop },
		{ name = "text", width = "rest", height = "rest", text = line.text, font_size = 34,
			typed = not self.done and 30, on_typed = function() self.done = true end },
		choices and { name = "choices", first = true, enter = { opacity = 0, time = 0.3 }, dir = "row", width = "rest", gap = 16,
			ui.each(choices, function(choice) return button{ text = choice.text, width = "rest", on_click = choice.on_click } end),
		},
		self.done and not choices and { at = "bottom_right", x = -40, y = -30, text = ">", font_size = 34, loop = { opacity = 0, time = 0.6 } },
	}
end)

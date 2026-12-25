-- cvar{ item = "audio.volume.music" }: the line of a settings page for one CVar. Its kind decides how it looks, input.* are the keys of an action
local setting, theme = require("mle/ui/setting"), require("mle/ui/theme")

return ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ pulled = false, waits = false } -- pulled: the value while the mouse holds the slider
	local name, var, value = o.item, cvars.info(o.item), cvars[o.item]
	if var.type ~= "binding" then
		local is_number = var.type == "number"
		if is_number and not var.choices and not (var.min and var.max) then
			error(name .. " cannot be a slider, because this CVar has no .min and .max")
		end
		if var.type == "text" and not var.choices then
			error(name .. " is a text without choices, so there is nothing that the player could choose")
		end
		local text_of = var.type == "enum" and function(v) return tr(name .. "." .. v) end
			or is_number and var.choices and function(v) return v == 0 and tr(name .. ".0") or ("%g"):format(v) end
			or var.type == "text" and function(v) return v == "" and tr(name .. ".auto") or v end
			or is_number and var.max <= 2 and function(v) return ("%.0f%%"):format(v * 100) end
		return setting{
			text = tr(name), value = self.pulled or value, min = var.min, max = var.max, step = var.step, list = var.choices,
			text_of = text_of,
			on_change = function(new, done)
				self.pulled = name == "ui.scale" and not done and new -- with another scale the slider would run away from the mouse
				if name:find("^window%.") then C.window.try(name, new) elseif not self.pulled then cvars[name] = new end
			end,
		}
	end

	local action = name:match("^input%.(.+)$")
	local same = C.input.conflicts(action)[1]
	return {
		style = theme.row, dir = "row", width = "rest", height = 48, padding = { x = 14 }, gap = 16,
		tooltip = same and tr("settings.conflict", { action = tr("input." .. same) }),
		on_click = function()
			self.waits = true
			C.input.capture(function(binding) self.waits = false if binding then C.input.rebind(action, binding) end end) -- nil: the player does not want to
		end,
		{ width = "rest", text = tr(name) },
		{ style = theme.value, text = self.waits and tr("ui.press_a_key") or ("<key:%s>"):format(action), color = same and "red400", border = self.waits and 2 },
	}
end)

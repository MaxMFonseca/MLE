-- line{ line = "show.sun.hour" }: one line of a panel, for an item of `lines` in topics.lua. The panel writes `title` above it.
local cvar, setting, swatches = require("mle/ui/cvar"), require("mle/ui/setting"), require("ui/swatches")

-- For graph.show. Not all of them are there all the time.
local IMAGES = { "off", "Albedo", "Normal", "Emission", "Lit", "SunShadow", "RC.Light", "Bloom", "Mask" }
local HEIGHT, PADDING = 36, { x = 10 }

return ui.component({ line = ui.needed }, function(o)
	local line = o.line
	if type(line) == "string" or line.item and not line.unit then
		return cvar{ item = line.item or line, height = HEIGHT, padding = PADDING }
	elseif line.colors then
		return swatches{ item = line.colors }
	elseif line.images then
		return setting{
			text = tr(line.images), height = HEIGHT, padding = PADDING, value = cvars[line.images], list = IMAGES,
			on_change = function(name) cvars[line.images] = name end,
		}
	end
	local name = line.item
	local var = cvars.info(name)
	return setting{
		text = tr(name), height = HEIGHT, padding = PADDING, value = cvars[name], min = var.min, max = var.max, step = var.step,
		text_of = function(value) return ("%g%s"):format(math.round(value, 0.01), line.unit) end,
		on_change = function(value) cvars[name] = value end,
	}
end)

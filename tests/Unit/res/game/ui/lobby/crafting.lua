-- crafting{ relic = id, on_close = }: the resonator with its five sockets, and the materials
local button, theme = require("mle/ui/button"), require("mle/ui/theme")
local SOCKETS = { { "50%", "21%" }, { "82%", "44%" }, { "73%", "77%" }, { "27%", "77%" }, { "18%", "44%" } }

return ui.component({ relic = ui.needed, on_close = ui.needed }, function(o)
	local self = ui.state{ hovered = false } -- the text of the material under the mouse
	local crafting = live.crafting

	return {
		style = theme.panel, name = "crafting", modal = "black/60", width = 1200, height = 700, dir = "row", gap = 24, border_color = "amber500",
		on_back = o.on_close,
		{ name = "sockets", height = "rest", aspect = 1, image = "ui/Resonator.png",
			ui.each(SOCKETS, function(place, i)
				local material = crafting.sockets[i]
				return { at = place, width = "15%", aspect = 1, radius = 60, image = material and material.icon, hover = { background = "white/10" },
					on_click = function() G.empty_socket(i) end }
			end),
		},
		{ width = "rest", height = "rest", gap = 14,
			{ name = "message", width = "rest", height = 90, text = self.hovered or crafting.message },
			{ name = "materials", first = true, width = "rest", height = "rest", scroll = "y", columns = 6, gap = 8,
				ui.each(crafting.materials, function(material)
					return {
						width = "rest", aspect = 1, image = material.icon, disabled = material.count == 0, hover = { background = "slate600" },
						on_click = function() G.fill_socket(material.id) end, on_hover = function(inside) self.hovered = inside and material.description end,
						{ at = "bottom_right", x = -4, y = -2, text = material.count, font_size = 16, outline = 2 },
					}
				end),
			},
			button{ name = "craft", width = "rest", text = tr("crafting.start"), disabled = not crafting.ready, on_click = function() G.craft(o.relic) end },
		},
	}
end)

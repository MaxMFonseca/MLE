local crafting = require("ui/lobby/crafting")
local CELL = 64

local function modifiers(relic)
	return {
		padding = 10, gap = 4, align = "top", background = "neutral900", border = 2, border_color = "amber600", radius = 4,
		{ text = tr("relics.modifiers"), color = "amber400", bold = true },
		ui.each(relic.affixes, function(affix) return { text = affix, font_size = 17 } end),
	}
end

return ui.component(function()
	local self = ui.state{ crafting = false } -- the id of the relic whose crafting page is open
	local drag = live.drag                    -- { item = relic, over = cell or "list", ok = it can lie there } while a relic hangs at the cursor
	local to = drag and type(drag.over) == "table" and drag.over

	local function cell(c)
		local line = to and drag.item.mask[c.y - to.y + 1]
		return {
			width = CELL, height = CELL, drop = c, image = c.blocked and "ui/relic_box_slot_blocked.png" or "ui/relic_box_slot.png", tint = "neutral500",
			flip = (c.y % 2 == 0 and "x" or "") .. (c.x % 2 == 0 and "y" or ""),
			line and line[c.x - to.x + 1] and { at = "fill", background = drag.ok and "green500/50" or "red500/50" },
		}
	end

	local function icon(relic) -- in the box when it has a place, otherwise in the list
		return {
			cell = relic.x and { relic.x, relic.y, relic.w, relic.h }, width = relic.w * CELL, height = relic.h * CELL,
			image = relic.icon, drag = relic, grab = { CELL / 2, CELL / 2 }, hover = { tint = "amber200" },
			tooltip = relic.affixes[1] and function() return modifiers(relic) end,
			on_right_click = function() if relic.x then G.remove_relic(relic.id) else self.crafting = relic.id end end,
		}
	end

	local function tier(number)
		local relics = table.where(live.relics, function(relic) return relic.tier == number and not relic.x end)
		return relics[1] and {
			name = "tier " .. number, width = "rest", gap = 6,
			{ text = tr("relics.tier", { n = number }), color = "slate300" },
			{ dir = "row", wrap = true, gap = 10, width = "rest", ui.each(relics, icon) },
		}
	end

	return {
		dir = "row", gap = 20, width = "rest", height = "rest", align = "top_left",
		{ name = "box", width = 7 * CELL, columns = 7,
			accepts = function(relic, c) return G.can_place_relic(relic.id, c.x, c.y) end, on_drop = function(relic, c) G.place_relic(relic.id, c.x, c.y) end,
			ui.each(live.relic_cells, cell),
			ui.each(table.where(live.relics, function(relic) return relic.x end), icon),
		},
		{ name = "list", width = "rest", height = "rest", scroll = "y", padding = { x = 12 }, gap = 12,
			drop = "list", on_drop = function(relic) G.remove_relic(relic.id) end,
			ui.each({ 1, 2, 3, 4, 5, 6, 7, 8 }, tier),
		},
		self.crafting and crafting{ relic = self.crafting, on_close = function() self.crafting = false end },
	}
end)

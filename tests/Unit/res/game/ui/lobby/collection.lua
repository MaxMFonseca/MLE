local theme = require("mle/ui/theme")

return ui.component(function()
	local self = ui.state{ filter = "", selected = false } -- selected: an id
	local found = table.where(live.collection, function(entry) return entry.name:partial_match(self.filter) end)
	local shown = table.where(live.collection, function(entry) return entry.id == self.selected end)[1]

	local function row(entry)
		return {
			style = theme.row, width = "rest", height = 40, padding = { x = 10 }, dir = "row", gap = 10, background = entry == shown and theme.accent,
			on_click = function() self.selected = entry.id end,
			{ width = 30, height = 30, image = entry.icon },
			{ width = "rest", text = entry.name, max_lines = 1, color = not entry.known and theme.quiet },
		}
	end

	return {
		dir = "row", width = "rest", height = "rest", gap = 24, align = "top_left",
		{ width = 420, height = "rest", gap = 10,
			{ name = "filter", width = "rest", height = 44, padding = { x = 12 }, align = "left", radius = 6, border = 2, border_color = "slate500",
				background = "slate950", hover = { border_color = "white" }, field = self.filter, on_change = function(text) self.filter = text end,
				self.filter == "" and { at = "left", x = 12, text = tr("collection.filter"), color = theme.quiet },
			},
			{ name = "list", first = true, width = "rest", height = "rest", scroll = "y", scroll_reset = self.filter, gap = 2, ui.each(found, row) },
			#found == 0 and { text = tr("collection.nothing"), color = theme.quiet },
		},
		shown and { name = "details", width = "rest", height = "rest", gap = 14,
			{ name = "title", text = shown.name, font_size = 34, bold = true },
			{ width = "rest", height = "rest", view = "collection", view_data = shown.id, radius = 8 },
			{ width = "rest", text = shown.description, color = "slate300" },
		},
	}
end)

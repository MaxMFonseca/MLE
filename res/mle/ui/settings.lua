-- settings{ on_close = }: the pages of ui/settings_pages.lua. A page is a list of names of CVars, or of components for special lines
local button, cvar, question = require("mle/ui/button"), require("mle/ui/cvar"), require("mle/ui/question")
local tabs, theme, pages = require("mle/ui/tabs"), require("mle/ui/theme"), require("ui/settings_pages")

return ui.component({ on_close = ui.needed }, function(o)
	local self = ui.state{ page = pages[1].id }
	local page, trial = table.where(pages, function(p) return p.id == self.page end)[1], live.window_trial
	return {
		style = theme.panel, name = "settings", modal = "black/60", width = 900, height = 640, on_back = o.on_close,
		tabs{ list = table.map(pages, function(p) return p.id end), value = self.page,
			text_of = function(id) return tr("settings." .. id) end, on_change = function(id) self.page = id end },
		{ name = self.page, first = true, width = "rest", height = "rest", scroll = "y", gap = 4,
			ui.each(page, function(line, i) return type(line) == "string" and cvar{ item = line } or line{ name = "line " .. i } end),
		},
		{ dir = "row", width = "rest", gap = 12, align = "right",
			button{ name = "restore", text = tr("settings.restore"), on_click = function() cvars.reset(unpack(page)) end },
			button{ name = "back", text = tr("ui.back"), on_click = o.on_close },
		},
		trial and question{ text = tr("settings.keep_size", { seconds = trial.seconds }), on_yes = C.window.keep_size, on_no = C.window.undo_size },
	}
end)

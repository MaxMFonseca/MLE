-- For the page about the UI: elements whose keys are sliders. Everything here is only state of the screen, and the game does not know of it.
local button, question, setting = require("mle/ui/button"), require("mle/ui/question"), require("mle/ui/setting")
local tooltip = require("mle/ui/tooltip")

-- slider(self, "radius", 0, 40, 1): changes self.radius
local function slider(self, key, min, max, step)
	return setting{
		name = key, height = 36, padding = { x = 0 }, text = key, value = self[key], min = min, max = max, step = step,
		text_of = function(value) return ("%g"):format(value) end, on_change = function(value) self[key] = value end,
	}
end
local function choice(self, key, list)
	return setting{ name = key, height = 36, padding = { x = 0 }, text = key, value = self[key], list = list, on_change = function(value) self[key] = value end }
end

local element = ui.component(function()
	local self = ui.state{
		items = 5, columns = 3, gap = 8, padding = 12, radius = 8, border = 2, shadow = 8, font_size = 20, scale = 1, opacity = 1, filled = 0.6,
		align = "center", color = "cyan700",
	}
	local items = {}
	for i = 1, self.items do
		items[i] = {
			width = "rest", padding = self.padding, radius = self.radius, border = self.border, border_color = "slate300", shadow = self.shadow,
			background = "ink_light", align = self.align, font_size = self.font_size, hover = { border_color = "white" },
			{ at = "fill", radius = self.radius, background = self.color, filled = self.filled, transition = 0.2 },
			{ text = tostring(i) },
		}
	end
	return {
		width = "rest", gap = 2,
		{ name = "shown", width = "rest", padding = 12, columns = self.columns, gap = self.gap, scale = self.scale, opacity = self.opacity, ui.each(items) },
		slider(self, "items", 1, 12, 1), slider(self, "columns", 1, 6, 1), slider(self, "gap", 0, 30, 1), slider(self, "padding", 0, 30, 1),
		slider(self, "radius", 0, 40, 1), slider(self, "border", 0, 10, 1), slider(self, "shadow", 0, 30, 1), slider(self, "font_size", 12, 40, 1),
		slider(self, "filled", 0, 1, 0.05), slider(self, "scale", 0.5, 1.2, 0.05), slider(self, "opacity", 0, 1, 0.05),
		choice(self, "align", { "left", "center", "right" }), choice(self, "color", { "cyan700", "red600", "green600", "violet600", "amber600" }),
	}
end)

local text = ui.component(function()
	local self = ui.state{ typed = 30, again = 0, size = 22 }
	return {
		width = "rest", gap = 8,
		{ text = tr("play.name"), color = "slate300", font_size = 17 },
		{
			name = "field", field = live.player_name, width = "rest", padding = 10, background = "ink_light", border = 1, border_color = "ink_line", radius = 6,
			on_change = function(name) if #name <= 24 then G.rename(name) end end,
			live.player_name == "" and { at = "left", x = 10, text = tr("play.empty"), color = "slate500" },
		},
		{ width = "rest", text = tr("play.marks"), font_size = self.size },
		{ name = "typed " .. self.again, width = "rest", text = tr("play.typed"), font_size = self.size, color = "amber200", typed = self.typed },
		slider(self, "size", 12, 40, 1), slider(self, "typed", 5, 100, 5),
		button{ name = "again", text = tr("act.again"), padding = { x = 14, y = 6 }, font_size = 19, on_click = function() self.again = self.again + 1 end },
	}
end)

local drag = ui.component(function()
	local self = ui.state{ places = { "icons/health.png", "icons/skull.png", false, false, false, false, false, false }, drops = 0 }
	local now = live.drag
	return {
		width = "rest", gap = 8,
		{ width = "rest", text = tr("play.drag_about"), color = "slate300", font_size = 17 },
		{ name = "places", columns = 4, gap = 8, width = "rest",
			accepts = function(from, to) return to ~= 8 and from ~= to end,
			on_drop = function(from, to)
				local places = table.copy(self.places)
				places[from], places[to] = places[to], places[from]
				self.places, self.drops = places, self.drops + 1
				C.audio.play("show.click")
			end,
			ui.each({ 1, 2, 3, 4, 5, 6, 7, 8 }, function(i)
				local over = now and now.over == i
				return {
					name = "place " .. i, width = "rest", aspect = 1, radius = 6, background = i == 8 and "red900/60" or "slate800", drop = i,
					border = 2, border_color = over and (now.ok and "green500" or "red500") or "ink_line",
					self.places[i] and { name = "thing", at = "fill", image = self.places[i], drag = i, tooltip = tr("play.thing") },
				}
			end),
		},
		{ text = tr("play.drops", { n = self.drops }), color = "amber200", font_size = 17 },
	}
end)

local moves = ui.component(function()
	local self = ui.state{ list = { 1, 2, 3, 4 }, next = 5, time = 0.3, way = 80, loop = true, asks = false }
	local function change(fn)
		local list = table.copy(self.list)
		fn(list)
		self.list = list
	end
	return {
		width = "rest", gap = 8,
		{ dir = "row", gap = 8, wrap = true, width = "rest",
			button{ name = "add", text = tr("play.add"), padding = { x = 12, y = 6 }, font_size = 18, disabled = #self.list >= 6, on_click = function()
				change(function(list) table.insert(list, 1, self.next) end)
				self.next = self.next + 1
			end },
			button{ name = "turn", text = tr("play.turn"), padding = { x = 12, y = 6 }, font_size = 18, disabled = #self.list < 2, on_click = function()
				change(function(list) table.insert(list, table.remove(list, 1)) end)
			end },
			button{ name = "remove", text = tr("play.remove"), padding = { x = 12, y = 6 }, font_size = 18, disabled = #self.list == 0, on_click = function()
				change(function(list) table.remove(list, 1) end)
			end },
			button{ name = "ask", text = tr("play.ask"), padding = { x = 12, y = 6 }, font_size = 18, on_click = function() self.asks = true end },
		},
		{ name = "list", width = "rest", height = 290, gap = 6,
			ui.each(self.list, function(i)
				return {
					name = "row " .. i, width = "rest", padding = { x = 14, y = 8 }, radius = 5, background = i % 2 == 0 and "violet700" or "cyan800", text = tr("play.row", { n = i }),
					glide = self.time, enter = { opacity = 0, x = -self.way, time = self.time }, exit = { opacity = 0, x = self.way, time = self.time },
					hover = { background = "slate500", x = 6 }, transition = self.time, loop = self.loop and i % 3 == 0 and { background = "amber600", time = 0.6 },
					tooltip = function() return tooltip{ title = tr("play.row", { n = i }), text = tr("play.tooltip") } end,
				}
			end),
		},
		slider(self, "time", 0, 2, 0.05), slider(self, "way", 0, 300, 10),
		setting{ name = "loop", height = 36, padding = { x = 0 }, text = "loop", value = self.loop, on_change = function(value) self.loop = value end },
		self.asks and question{ text = tr("play.question"), on_yes = function() self.asks = false end, on_no = function() self.asks = false end },
	}
end)

local PAGES = { element = element, text = text, drag = drag, moves = moves }

return ui.component(function()
	local self = ui.state{ page = "element" }
	return {
		width = "rest", gap = 10, padding = { x = 10, bottom = 10 },
		{ name = "tabs", dir = "row", gap = 6, width = "rest",
			ui.each({ "element", "text", "drag", "moves" }, function(page)
				return button{
					name = page, width = "rest", padding = { x = 4, y = 6 }, font_size = 18, text = tr("play." .. page), selected = page == self.page,
					on_click = function() self.page = page end,
				}
			end),
		},
		PAGES[self.page]{ name = self.page },
	}
end)

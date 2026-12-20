-- The menu, with the scene behind it. The game writes live.scene, the one that is there, and live.scenes, all that there are.
-- Left: the scene and what to do in it. Top right: what belongs to the whole program. Below: the way to the other scenes.
local button, question, title = require("mle/ui/button"), require("mle/ui/question"), require("ui/title")
local settings, colors = require("mle/ui/settings"), require("ui/scene_colors")

local WIDTH, GAP = 1200, 12

-- A tall window into a scene. Only the one that is there, or that somebody points at, has its light on.
local card = ui.component({ item = ui.needed, number = ui.needed, width = ui.needed, is_lit = ui.needed, on_point = ui.needed }, function(o)
	local color, is_here = colors[o.item], o.item == live.scene
	return {
		width = o.width, height = 220, radius = 10, border = is_here and 3 or 1, border_color = is_here and color or "ink_line",
		hover = { border_color = color, y = -8 }, transition = 0.12,
		on_hover = function(inside) o.on_point(inside and o.item) end,
		on_click = function() C.audio.play("show.click") G.travel(o.item) end,
		{ at = "fill", image = "scenes/" .. o.item .. ".jpg", image_fit = "cover", radius = 8 },
		{ at = "fill", radius = 8, background = "ink/50", opacity = o.is_lit and 0 or 1, transition = 0.2 },
		{ at = "bottom", width = "100%", height = 100, radius = 8, background = { top = "ink/0", bottom = "ink/90" } },
		{ name = "name", at = "bottom_left", x = 14, y = -12, width = o.width - 28, text = tr("scene." .. o.item), font_size = 19, bold = true, color = o.is_lit and color or "white" },
		{ name = "key", at = "top_right", x = -8, y = 8, padding = { x = 6, y = 3 }, radius = 6, background = "ink/70", text = "<key:showcase.scene_" .. o.number .. ">", font_size = 14 },
	}
end)

return ui.component(function()
	-- `over` is what lies over the menu: "settings", "leave" or nothing.
	local self = ui.state{ over = false, pointed = false }
	local function back() self.over = false end
	local function play() G.begin("play") end
	local here, shown = live.scene, self.pointed or live.scene
	local count = #live.scenes
	local width = math.min(230, (WIDTH - GAP * (count - 1)) / count)

	local function action(name, on_click) return button{ name = name, text = tr("menu." .. name), on_click = on_click } end
	return {
		name = "menu", at = "fill", modal = "black/0", on_back = play, enter = { opacity = 0, time = 0.4 },
		{ at = "bottom", width = "100%", height = "80%", background = { top = "ink/0", bottom = "ink/90" } },
		-- Darker behind the text, so it can be read over a bright scene too
		{ at = "left", width = "75%", height = "100%", background = { top_left = "ink/0", top_right = "ink/0", bottom_left = "ink", bottom_right = "ink/0" } },
		{ name = "program", at = "top_right", x = -40, y = 32, dir = "row", gap = 10,
			action("settings", function() self.over = "settings" end),
			action("leave", function() self.over = "leave" end),
		},
		{ name = "page", at = "bottom_left", x = 40, y = -32, width = WIDTH, gap = 22,
			title{ name = "title", item = shown },
			{ name = "actions", dir = "row", gap = 10, wrap = true, width = "rest",
				button{
					name = "play", text = tr("menu.play"), first = true, padding = { x = 34, y = 8 }, bold = true, color = "ink", background = colors[here], border = 2, border_color = colors[here],
					hover = { border_color = "white" }, on_click = play,
				},
				action("tour", function() G.begin("tour") end),
				action("photo", function() G.begin("photo") end),
			},
			{ name = "scenes", dir = "row", gap = GAP, width = "rest",
				ui.each(live.scenes, function(id, i)
					return card{ name = id, item = id, number = i, width = width, is_lit = id == shown, on_point = function(item) self.pointed = item end }
				end),
			},
		},
		self.over == "settings" and settings{ on_close = back },
		self.over == "leave" and question{ text = tr("menu.really"), on_yes = C.stop, on_no = back },
	}
end)

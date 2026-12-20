-- All numbers that somebody can change, in every scene. The game writes live.panel, topic, topics, mode, stage and player_name.
local button, line, play, topics = require("mle/ui/button"), require("ui/line"), require("ui/play"), require("topics")
local theme, colors = require("mle/ui/theme"), require("ui/scene_colors")

local function hit() C.audio.play("show.hit") end

-- What the buttons do that need nothing of the game
local ACTS = {
	hit = hit,
	hits = function() for _ = 1, 40 do hit() end end,
	chime = function() C.audio.play("show.chime") end,
}

local function name_of(item) return type(item) == "string" and item or item.item or item.colors or item.images end

local function numbers(id)
	if id == "dead" then
		return tr("panel.dead", { up = live.stage.up, graves = live.stage.graves })
	elseif id == "land" then
		return tr("panel.land", { trees = live.stage.trees, pieces = live.stage.pieces })
	elseif id == "village" then
		return tr("panel.village", { out = live.stage.out, home = live.stage.home })
	elseif id == "crystals" then
		return tr("panel.crystals", { n = live.stage.crystals, grown = live.stage.grown })
	elseif id == "swarm" then
		return tr("panel.swarm", { foes = live.stage.foes, shots = live.stage.shots, lamps = live.stage.lamps, ms = ("%.2f"):format(live.stage.ms) })
	end
end

local function heading(text) return { width = "rest", padding = { x = 10, top = 10, bottom = 2 }, text = text, font_size = 14, bold = true, color = "slate400" } end

-- The names of some pages, below each other
local function names(name, list, shown)
	return {
		name = name, width = "rest", gap = 2,
		heading(tr("panel." .. name)),
		ui.each(list, function(t)
			local is_shown = t.id == shown
			return {
				name = t.id, width = "rest", padding = { x = 10, y = 6 }, radius = 7, font_size = 16, text = tr("topic." .. t.id), color = is_shown and "white" or "slate300",
				background = is_shown and theme.accent, hover = not is_shown and { background = "ink_line/60" }, transition = 0.1,
				on_click = function() C.audio.play("show.click") G.topic(t.id) end,
			}
		end),
	}
end

return ui.component(function()
	if live.mode ~= "play" or live.riding or not live.panel then
		return { at = "top_right", width = 1, height = 1 }
	end
	local here = table.where(topics, function(t) return table.contains(live.topics, t.id) end)
	local everywhere = table.where(topics, function(t) return t.everywhere end)
	local function find(list) return table.where(list, function(t) return t.id == live.topic end)[1] end
	local topic = find(here) or find(everywhere) or here[1]
	local id = topic.id
	local shown = numbers(id)
	-- The other lines are settings of the player.
	local own = table.where(table.map(topic.lines, name_of), function(name) return name:find("^show%.") end)
	return {
		style = theme.panel, name = "panel", at = "top_right", x = -16, y = 68, width = 560, max_height = 636, dir = "row", padding = 0, gap = 0, align = "top_left",
		on_click = function() end, -- So the mouse is for the panel, and not for the game.
		{ at = "top", width = 100, height = 1, view = "panel" }, -- Nothing is drawn there: the camera wants to know how much of the picture is covered.
		{ name = "topics", width = 146, padding = { x = 8, top = 4, bottom = 10 }, gap = 4,
			names("here", here, id),
			names("everywhere", everywhere, id),
		},
		{ width = 1, height = "100%", background = "ink_line" },
		{ name = "page", width = "rest", padding = { left = 14, right = 14, y = 14 }, gap = 10,
			{ name = "head", dir = "row", width = "rest", gap = 10, padding = { left = 10 },
				{ name = "title", width = "rest", text = tr("topic." .. id), font_size = 26, bold = true, color = colors[live.scene] },
				#own > 0 and button{ name = "reset", text = tr("act.reset"), padding = { x = 12, y = 4 }, font_size = 16, on_click = function() G.reset(own) end },
			},
			shown and { name = "numbers", width = "rest", padding = { x = 10, y = 7 }, radius = 7, background = "ink_light", text = shown, font_size = 15 },
			{ name = id, width = "rest", height = "fit", scroll = "y", scroll_reset = id, gap = 2, font_size = 17,
				{ name = "about", width = "rest", padding = { x = 10, bottom = 4 }, text = tr("topic." .. id .. ".about"), font_size = 15, color = "slate300" },
				id == "ui" and play{ name = "play" },
				ui.each(topic.lines, function(item)
					return { name = name_of(item), width = "rest", type(item) == "table" and item.title and heading(tr("group." .. item.title)), line{ line = item } }
				end),
			},
			topic.acts and { name = "buttons", dir = "row", width = "rest", wrap = true, gap = 8, padding = { left = 10 },
				ui.each(topic.acts, function(act)
					return button{ name = act, text = tr("act." .. act), padding = { x = 14, y = 6 }, font_size = 17, on_click = ACTS[act] or function() G.act(act) end }
				end),
			},
		},
	}
end)

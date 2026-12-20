-- What lies over a scene when no menu is open. Bottom left: what the hands do in this scene. Top right: what can be opened, see ui/tools.lua.
local keys, swarm, title, tools = require("ui/keys"), require("ui/swarm"), require("ui/title"), require("ui/tools")

local WALK, DASH = { "<key:showcase.move>", "hud.walk" }, { "<key:showcase.dash>", "input.showcase.dash" }
local BACK = { "<key:photo.back>", "hud.back" }
local FLY = { { "<key:photo.move>", "hud.fly" }, { "<key:photo.up>", "hud.up" }, { "<key:photo.grab>", "hud.look" }, { "<key:photo.zoom>", "hud.zoom" } }

local KEYS = {
	all = { WALK, DASH },
	island = { WALK, DASH, { "<key:showcase.pull>", "hud.pull" }, { "<key:showcase.dig>", "hud.dig" }, { "<key:showcase.flat>", "hud.flat" } },
	cave = { WALK, DASH, { "<key:showcase.pull>", "hud.grow" }, { "<key:showcase.dig>", "hud.break" } },
	tour = { { "<key:showcase.dash>", "hud.play_here" }, { "<key:showcase.menu>", "input.showcase.menu" } },
	photo = { FLY[1], FLY[2], FLY[3], FLY[4], { "<key:photo.freeze>", "hud.freeze" }, BACK },
	frozen = { FLY[1], FLY[2], FLY[3], FLY[4], { "<key:photo.freeze>", "hud.unfreeze" }, BACK },
}

return ui.component(function()
	local mode, id = live.mode, live.scene
	local plays = mode == "play" and not live.riding
	return {
		at = "fill",
		live.riding and mode ~= "menu" and { name = "ride " .. id, at = "fill",
			-- On a tour it fades from the beginning, so the end of the ride belongs to the scene.
			opacity = mode == "tour" and 0 or 1, enter = { opacity = mode == "tour" and 1 or 0, time = mode == "tour" and 9 or 1.2 },
			exit = { opacity = 0, time = 0.5 },
			{ at = "bottom", width = "100%", height = 300, background = { top = "ink/0", bottom = "ink/70" } },
			title{ name = "title", item = id, at = "bottom_left", x = 40, y = -40 },
		},
		plays and keys{ name = "keys", list = KEYS[id] or KEYS.all, at = "bottom_left", x = 16, y = -16, enter = { opacity = 0, time = 0.6 }, exit = { opacity = 0, time = 0.2 } },
		plays and tools{ name = "tools", at = "top_right", x = -16, y = 16, enter = { opacity = 0, time = 0.6 }, exit = { opacity = 0, time = 0.2 } },
		plays and id == "swarm" and swarm{ name = "swarm" },
		mode == "tour" and keys{ name = "tour", list = KEYS.tour, at = "bottom_right", x = -16, y = -16 },
		-- It goes away, so nothing is in the picture.
		mode == "photo" and keys{ name = "photo", list = live.frozen and KEYS.frozen or KEYS.photo, at = "bottom", y = -16, opacity = 0, enter = { opacity = 1, time = 7 } },
		live.reach and { name = "touch", at = live.reach, y = -30, padding = { x = 11, y = 6 }, radius = 8, background = "ink/80", font_size = 16,
			text = "<b><key:showcase.use></>  " .. tr("input.showcase.use") },
	}
end)

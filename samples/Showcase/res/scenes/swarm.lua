-- The yard of a ruin at night, with walls all around and not much in the way. The enemies come out of the ground, see src/Fight.cpp.
local place = require("scene")()
local add = place.add

local EAST, NORTH = 22.5, 16.5

for _, x in ipairs({ -16, 16 }) do
	for _, y in ipairs({ -12, 12 }) do
		add("world/floor.gltf", { x, y }, { ground = true })
	end
end

-- Walls are 3 meters long. Those that the camera would look at from behind are low.
for x = -21, 21, 3 do
	add("wall", { x, NORTH }, { wall = 3 })
	add("wall_low", { x, -NORTH }, { wall = 3 })
end
for y = -15, 15, 3 do
	add("wall_low", { EAST, y }, { turns = 1, wall = 3 })
	add("wall_low", { -EAST, y }, { turns = 1, wall = 3 })
end
for _, x in ipairs({ -EAST, -7.5, 7.5, EAST }) do
	add("pillar", { x, NORTH }, { radius = 0.65 })
end

-- What is left of the hall
for _, at in ipairs({ { -13, 6 }, { 13, -6 } }) do
	add("pillar", at, { radius = 0.65 })
end
add("pillar_broken", { 13, 6 }, { radius = 0.7, turns = 0.6 })
add("pillar_broken", { -13, -6 }, { radius = 0.7, turns = 2.3 })
add("rubble", { 16.5, 12 }, { radius = 0.9, turns = 0.4 })
add("rubble", { -8, -12.6 }, { radius = 0.9, turns = 2.7 })
add("coffin", { -17.5, 11.6 }, { radius = 0.9, turns = 0.3 })
add("coffin", { 6.5, 12.4 }, { radius = 0.9, turns = 1.2 })
add("bricks", { 3.4, -11 }, { small = true })
add("bricks", { -4.8, 9.6 }, { small = true, turns = 1.3 })
for i, at in ipairs({ { 2.2, 7 }, { -9.4, 1.6 }, { 9.8, -1.4 }, { -2.6, -7.4 }, { 18, 2.2 }, { -18.4, -1 } }) do
	add("skull", at, { small = true, turns = i * 0.7 })
end

-- Light: fires, and crystals with a line around them
for _, x in ipairs({ -19.8, 19.8 }) do
	for _, y in ipairs({ -13.8, 13.8 }) do
		add("brazier", { x, y }, { radius = 0.45, fire = 0.26, embers = true })
	end
end
for _, x in ipairs({ -7.5, 7.5 }) do
	add("brazier", { x, 4.6 }, { radius = 0.45, fire = 0.24, embers = true })
	add("brazier", { x, -4.6 }, { radius = 0.45, fire = 0.24, embers = true })
	add("crystals", { x * 2.2, 0 }, { radius = 0.6, size = 1.3, turns = x * 0.1, role = "outlined" })
end

return place.finish{
	start = { 0, 0 }, turns = 0, heights = { 0, 4 },
	middle = { 0, 0 }, reach = { 21.5, 15.5 }, -- They come out of the ground in here.
	carries = "graveyard/lantern.glb",
	topics = { "swarm", "fires" },
	values = {
		["show.sun.hour"] = 22.5, ["show.sun.moon"] = 0.3, ["show.sun.sky"] = 0.1, ["show.fires.power"] = 0.8,
		["show.camera.distance"] = 19,
		["show.fog.density"] = 0.2, ["show.fog.height"] = 0.2, ["show.fog.fade"] = 0.4,
		["show.picture.outline"] = 2, ["show.picture.outline_color"] = "cyan400", ["show.picture.contrast"] = 1.1, ["show.picture.vignette"] = 0.3,
		["show.picture.bloom"] = 0.07,
		["show.sound.track"] = "chase", ["show.sound.state"] = "danger",
	},
	opening = {
		seconds = 6,
		keys = {
			{ from = { 9, -9, 3 }, to = { 0, 0, 1 }, fov = 45 },
			{ from = { 5, -13, 8 }, to = { 0, 0, 0.6 } },
			{ from = { 0, -10.3, 15.9 }, to = { 0, 0, 0 } },
		},
	},
	menu = {
		seconds = 60, loops = true,
		keys = {
			{ from = { -8, -10, 5 }, to = { 0, 1, 0.5 } }, { from = { 0, -12, 7 }, to = { 0, 1, 0.5 } },
			{ from = { 9, -9, 5 }, to = { 0, 1, 0.5 } }, { from = { 0, -12.5, 9 }, to = { 0, 0, 0.5 } },
		},
	},
	tour = {
		seconds = 20,
		keys = {
			{ from = { 6, -6, 2.4 }, to = { 0, 0, 1 }, fov = 45 }, { from = { -6, -8, 4 }, to = { 0, 1, 0.6 } },
			{ from = { -9, -7, 7 }, to = { 0, 1, 0.4 } }, { from = { 0, -12, 13 }, to = { 0, 0, 0 } },
		},
	},
}

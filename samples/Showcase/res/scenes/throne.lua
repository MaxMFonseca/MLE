-- The hall of a dead king, who gives a feast. The camera looks to the north, where he sits, so the walls on that side are high and the one behind it is low.
local place = require("scene")()

local HALF_WIDTH, NORTH, SOUTH = 12, 16.5, -16.5
local TABLES = 5.4 -- Meters from the middle to each of the two long tables

local function add(name, at, more)
	return place.add(name:find("/") and name or "throne/" .. name .. ".glb", at, more)
end
-- The same on the left and on the right side
local function both(name, at, more)
	for _, side in ipairs({ -1, 1 }) do
		local own = table.copy(more or {})
		own.turns = (own.turns or 0) * side
		add(name, { at[1] * side, at[2], at[3] }, own)
	end
end

-- Floor and walls ------------------------------------------------------------------------------------------------------------------------------------

for x = -10.5, 10.5, 3 do
	for y = -15, 15, 3 do
		add("floor_tile_large", { x, y, -0.0375 }, { ground = true })
	end
	add(math.abs(x) == 4.5 and "wall_archedwindow_gated" or math.abs(x) == 10.5 and "wall_arched" or "world/wall.glb", { x, NORTH }, { wall = 3 })
	add("world/wall_low.glb", { x, SOUTH }, { wall = 3 })
end
for i = 0, 10 do
	local y = -15 + 3 * i
	local name = i % 2 == 1 and "wall_archedwindow_gated" or i == 0 and "wall_doorway" or "world/wall.glb"
	both(name, { HALF_WIDTH, y }, { turns = -1, wall = 3 })
end
for _, x in ipairs({ -1, 1 }) do
	add("world/pillar.glb", { x * HALF_WIDTH, NORTH }, {})
	add("world/pillar.glb", { x * HALF_WIDTH, SOUTH }, {})
end

-- Nobody sees the roof, but the moon does: it only comes in through the windows.
add("roof", { 0, 0 }, { only_shadow = true })
-- Outside, it must not light the mist up to the horizon. There the roofs are so low that its light still gets to the windows.
for x = -1, 1 do
	for y = -1, 1 do
		if x ~= 0 or y ~= 0 then
			add("roof", { x * 64, y * 87, -20 }, { size = 4, only_shadow = true })
		end
	end
end

-- The king -------------------------------------------------------------------------------------------------------------------------------------------

local STAGE = { center = { 0, 13.1 }, size = { 9, 6 }, height = 0.75, steps = 1.2 }
add("dais", STAGE.center, { ground = true })
add("carpet_steps", { 0, 10.09 }, { small = true })
add("throne", { 0, 15, STAGE.height }, { radius = 0.95 })
add("characters/brute.glb", { 0, 15, STAGE.height }, {
	clip = "characters/sit_brute.glb#sit_throne", toast = "characters/sit_brute.glb#sit_cheer", role = "host",
	holds = { crown = "throne/crown.glb", goblet = "throne/goblet.glb" },
})
both("candelabra", { 2.1, 14.6, STAGE.height }, { radius = 0.3, fire = 0.09, power = 2.2 })
both("chest_gold", { 3.4, 14.9, STAGE.height }, { radius = 0.7, turns = -0.35 })
both("coin_stack_large", { 3.6, 13.4, STAGE.height }, { radius = 0.5, turns = 0.4 })
both("coin_stack_medium", { 2.7, 15.5, STAGE.height }, { turns = 1.2 })
both("banner_patternA_red", { 1.5, 16.12, 0.9 })
both("banner_triple_red", { 7.5, 16.12, 0.5 })
both("torch_mounted", { 3, 16.12, 1.9 }, { fire = 0.17 })
both("torch_mounted", { 9, 16.12, 1.9 }, { fire = 0.17 })

for y = -9.4, 8.6, 3 do
	add("carpet", { 0, y }, { ground = true })
end
add("carpet_end", { 0, -11.65 }, { ground = true })

-- What he has taken from the living
local function treasure(x, y, turns)
	add("chest_gold", { x, y }, { radius = 0.75, turns = turns })
	add("coin_stack_large", { x + 1.3, y - 0.5 }, { radius = 0.5, turns = turns + 0.7 })
	add("coin_stack_medium", { x + 0.4, y - 1.2 }, { radius = 0.35, turns = turns + 1.5 })
	add("coin_stack_small", { x - 0.8, y - 1.1 }, { radius = 0.3, turns = turns })
	add("coin", { x + 0.9, y - 1.8, 0.05 }, { small = true })
	add("coin", { x - 0.2, y - 1.9, 0.05 }, { small = true })
	add("coin", { x + 1.6, y - 1.5, 0.05 }, { small = true })
end
treasure(-10.2, 15, -0.3)
treasure(8.7, 15, 0.3)
add("chest", { 6.6, 15.4 }, { radius = 0.65, turns = 0.1 })
add("trunk_large_A", { -7.4, 15.4 }, { radius = 0.6, turns = 0.05 })

-- The feast -----------------------------------------------------------------------------------------------------------------------------------------

local FOOD = { "plate_food_B", "plate", "plate_food_A", "plate_food_B" }
local CLIPS = { "sit", "sit_drink", "sit", "sit_cheer", "sit_drink", "sit" }
local number = 0
for _, x in ipairs({ -TABLES, TABLES }) do
	for i = 0, 4 do
		local y = -7.5 + 3 * i
		if i % 2 == 0 then
			add("table_long_tablecloth_decorated_A", { x, y }, { turns = i == 2 and 2 or 0 })
			add("candle_triple", { x + 0.1, y + 0.1, 0.75 }, { small = true, fire = 0.075, power = 1.3 })
		else
			add("table_long", { x, y }, {})
			add("candelabra", { x, y, 0.75 }, { size = 0.6, small = true, fire = 0.07, power = 1.6 })
			add("bottle_A_labeled_brown", { x + 0.3, y - 0.9, 0.75 }, { size = 0.7, small = true })
			add("bottle_B_green", { x - 0.2, y + 0.8, 0.75 }, { size = 0.7, small = true })
		end
		for _, side in ipairs({ -1, 1 }) do
			for _, along in ipairs({ -0.78, 0.78 }) do
				number = number + 1
				local at = { x + side * 1.24, y + along }
				local to_table = side == 1 and -1 or 1
				-- Somebody has left already.
				local is_there = number % 7 ~= 5
				add(number % 3 == 0 and "stool" or "chair", { at[1] + (is_there and 0 or side * 0.3), at[2] }, { radius = 0.42, turns = to_table + (is_there and 0 or 0.25) })
				if i % 2 == 1 then
					add(FOOD[number % #FOOD + 1], { x + side * 0.48, at[2], 0.75 }, { size = 0.6, small = true, turns = number * 0.7 })
				end
				add("goblet", { x + side * 0.42, at[2] + 0.36 * side, 0.75 }, { small = true, size = 1.2 })
				if is_there then
					add("characters/skeleton.glb", at, {
						turns = to_table, clip = "characters/sit.glb#" .. CLIPS[number % #CLIPS + 1], toast = "characters/sit.glb#sit_cheer",
						holds = number % 2 == 0 and { goblet = "throne/goblet.glb" } or nil,
					})
				end
			end
		end
	end
	for _, y in ipairs({ -6, 3 }) do
		add("chandelier", { x, y, 3.4 }, { small = true, fire = 0.08, power = 5 })
	end
end

-- Along the walls -----------------------------------------------------------------------------------------------------------------------------------

-- Between the windows, so the moon gets past them
for _, y in ipairs({ -9, -3, 3, 9 }) do
	both("pillar_decorated", { 9.2, y }, { radius = 0.65 })
	both("torch_mounted", { HALF_WIDTH - 0.38, y - 0.9, 1.8 }, { turns = -1, fire = 0.17 })
end
both("banner_shield_red", { HALF_WIDTH - 0.38, 9.4, 0.4 }, { turns = -1 })
both("sword_shield_gold", { HALF_WIDTH - 0.38, -2.6, 1.2 }, { turns = -1 })
both("banner_patternB_red", { HALF_WIDTH - 0.38, -8.6, 0.4 }, { turns = -1 })
both("shelf_small_candles", { HALF_WIDTH - 0.38, 3.3, 1.1 }, { turns = -1, fire = 0.06, power = 0.7 })

-- The south, where somebody comes in
both("candelabra", { 2.2, -12, 0 }, { radius = 0.3, fire = 0.09, power = 2.2 })
both("candelabra", { 2.2, -3, 0 }, { radius = 0.3, fire = 0.09, power = 2.2 })
both("candelabra", { 2.2, 6, 0 }, { radius = 0.3, fire = 0.09, power = 2.2 })
add("keg_decorated", { -9.6, -14.6 }, { radius = 1.1 })
add("world/barrel.glb", { -7.4, -15 }, { radius = 0.5 })
add("world/barrel.glb", { -6.6, -14.2 }, { radius = 0.5 })
add("table_long_decorated_C", { 10.2, -13.6 }, { radius = 0.9 })
add("world/crate.glb", { 8, -15.2 }, { radius = 0.6, turns = 0.2 })
add("world/crate_small.glb", { 7, -15 }, { radius = 0.4, turns = 0.6 })
add("floor_tile_small_decorated", { -4.6, -13.6, 0 }, { small = true, fire = 0.07, power = 1.2, radius = 0.4 })
add("floor_tile_small_decorated", { 4.8, -13.2, 0 }, { small = true, fire = 0.07, power = 1.2, radius = 0.4, turns = 1 })

return place.finish{
	start = { 0, -10.5 }, turns = 2, heights = { 0, 5.7 }, middle = { 0, 0 }, reach = { 8, 10 },
	podiums = { STAGE },
	topics = { "fires", "feast" },
	values = {
		["show.sun.hour"] = 19.75, ["show.sun.turn"] = 180, ["show.sun.moon"] = 3, ["show.picture.temperature"] = -0.1,
		["show.camera.distance"] = 15,
		["show.fog.density"] = 0.4, ["show.fog.height"] = 0.15, ["show.fog.fade"] = 0.35, ["show.fog.wind"] = 0.2,
		["show.picture.vignette"] = 0.25, ["show.picture.bloom"] = 0.06,
		["show.sound.track"] = "calm",
	},
	opening = {
		seconds = 9,
		keys = {
			{ from = { 1.5, 8, 2.2 }, to = { 0, 15, 1.9 }, fov = 40 },
			{ from = { 1.2, 1, 2.7 }, to = { 0, 14, 1.4 } },
			{ from = { 0, -14, 2.7 }, to = { 0, 2, 0.8 } },
		},
	},
	-- The camera stays lower than the walls, or it sees that there is nothing behind them.
	menu = {
		seconds = 60, loops = true,
		keys = {
			{ from = { 3, -8, 2.7 }, to = { -1, 6, 1 } }, { from = { 1, 3, 2.7 }, to = { -1, 15, 1.4 } },
			{ from = { -2, -2, 2.7 }, to = { 4, 8, 0.9 } }, { from = { -3, -10, 2.7 }, to = { 1, 4, 0.9 } },
		},
	},
	tour = {
		seconds = 24,
		keys = {
			{ from = { 3.4, -11, 2 }, to = { 5.6, -4, 1 }, fov = 45 }, { from = { 2.6, -1, 2.6 }, to = { 5.4, 6, 0.9 }, fov = 45 },
			{ from = { 1, 6, 2.6 }, to = { 0, 15, 1.8 } }, { from = { 0, 1, 7 }, to = { 0, 12, 0.5 } }, { from = { 0, -14, 11 }, to = { 0, 4, 0 } },
		},
	},
}

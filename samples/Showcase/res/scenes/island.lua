-- A small island with a village. The land is made of numbers: src/Land.cpp says what the mouse can do with them.
local place = require("scene")()

local function add(name, at, more)
	return place.add(name:find("/") and name or "island/" .. name .. ".glb", at, more)
end
-- Always the same numbers between 0 and 1, so the place is the same each time.
local seed = 11
local function random()
	seed = (seed * 16807) % 2147483647
	return seed / 2147483647
end

-- Land -----------------------------------------------------------------------------------------------------------------------------------------------

local SIDE, CELL = 129, 0.5 -- Corners, and meters from one to the next
local BOTTOM = -2.5 -- Of the sea

local function smooth(t)
	t = math.max(0, math.min(1, t))
	return t * t * (3 - 2 * t)
end
-- How much of a hill is left so far from its top
local function hill(x, y, at_x, at_y, radius)
	return smooth(1 - math.sqrt((x - at_x) ^ 2 + (y - at_y) ^ 2) / radius)
end
local function heightAt(x, y)
	-- A coast that is not round
	local angle = math.atan2(y, x)
	local coast = 1 + 0.07 * math.sin(3 * angle + 0.6) + 0.05 * math.sin(5 * angle + 2.1) + 0.03 * math.sin(9 * angle)
	local inside = coast - math.sqrt((x / 22.5) ^ 2 + (y / 18.5) ^ 2)
	inside = inside - 0.2 * hill(x, y, 4, -19, 7) -- The harbor
	local z = math.min(inside * 8, 1.15 + 0.6 * math.max(inside, 0))
	z = z + 3.6 * hill(x, y, -11.5, 10.5, 9.5) + 2.4 * hill(x, y, 1.5, 13.5, 8) + 1.3 * hill(x, y, 11, 8, 7) + 0.5 * hill(x, y, -13, -2, 6)
	z = z + 0.12 * math.sin(0.9 * x + 0.4 * y) * math.sin(0.7 * y - 0.3 * x)
	-- Rocks for the lighthouse, steep on all sides but the one of the village
	local rocks = 3.1 - 1.9 * math.max(math.sqrt((x - 20.5) ^ 2 + (y - 12.5) ^ 2) - 3.2 - 0.4 * math.sin(4 * math.atan2(y - 12.5, x - 20.5)), 0)
	local bridge = 2 - 1.1 * math.max(math.abs(y - 10.5 - 0.25 * (x - 14)) - 1.4, 0) - 0.8 * math.max(12 - x, x - 20, 0)
	return math.max(z, rocks, bridge, BOTTOM)
end
local heights = {}
for y = 0, SIDE - 1 do
	for x = 0, SIDE - 1 do
		heights[#heights + 1] = heightAt((x - (SIDE - 1) / 2) * CELL, (y - (SIDE - 1) / 2) * CELL)
	end
end

-- Ways, from the harbor to the square, and from there to every door. Houses look to -y without a turn, and a turn is a quarter to the left.
local ways = {
	{ 3, -15.4, 1.6, -9 }, { 1.6, -9, 0, -3.6 }, { 0, -3.6, -4.5, 2.2 }, { 0, -3.6, 3.9, -5.2 }, { 3.9, -5.2, 12.4, -7.4 }, { 0, -3.6, -7.2, -6.8 },
	{ 0, -3.6, -8.9, 0.6 }, { -8.9, 0.6, -10, 7.9 }, { 0, -3.6, 6.4, 3 }, { 6.4, 3, 15, 0.6 }, { 10.8, 1.8, 11, 7.6 }, { 11, 7.6, 18.6, 10.4 },
	{ 1.6, -9, -1.7, -11.2 }, { 1.6, -9, 5, -11.8 },
}

-- Houses ---------------------------------------------------------------------------------------------------------------------------------------------

local function house(name, at, turns, radius, more)
	add(name, at, table.merged({ role = "HOUSE", turns = turns, radius = radius, plot = radius + 0.9 }, more or {}))
end
house("home_A", { -10, -7 }, 1, 2.2, { role = "HOME" })
house("home_B_yellow", { -13, 0 }, 1, 2.6, { role = "HOME" })
house("home_A_blue", { 6.4, 6.2 }, 0, 2.2, { role = "HOME" })
house("home_B", { 14.6, 4.4 }, 0, 2.6, { role = "HOME" })
house("home_A_blue", { -4.6, -11.4 }, 1, 2.2, { role = "HOME" })
house("tavern", { 7.6, -2 }, 3.5, 2.9, { bodies = { { -0.75, -3, 0.8 }, { 1.6, -2.9, 0.9 }, { -0.8, 3, 0.9 }, { 2, 1.5, 0.9 }, { -2, 1.5, 0.9 } } })
house("church", { -4.5, 6.6 }, 0, 3)
house("blacksmith", { 14.4, -4 }, 0, 2.9, { bodies = { { 1.1, 0.5, 2.3 }, { -2.6, 0.4, 1 }, { -3, -1.8, 0.45 }, { -1, -1.9, 0.7 }, { 0, -3.2, 0.75 }, { 2.9, -2, 0.6 } } })
house("market", { 8.2, -11.6 }, 3, 2.7, {
	size = 0.8, bodies = { { -3.6, -1.4, 0.75 }, { -2.5, -2.45, 1 }, { 2.5, -2.4, 1 }, { 3.25, -1.5, 0.65 }, { 2.2, 3.1, 0.8 }, { -2.2, 3.1, 0.8 } },
})
house("windmill", { -11.4, 10.9 }, 0.3, 2.6, { role = "MILL" })
house("lighthouse", { 20.5, 12.5 }, 3.4, 2.1, { role = "LIGHTHOUSE" })

-- Square ---------------------------------------------------------------------------------------------------------------------------------------------

add("well", { -0.6, -1.2 }, { radius = 1.2, plot = 1.3, size = 0.75, turns = 0.2 })
add("stall", { -4.6, -1.6 }, {
	radius = 1.6, plot = 1.8, size = 0.8, turns = 0.4, bodies = { { -2.1, -0.1, 0.9 }, { 2.1, -0.1, 0.9 }, { -1.4, 1.7, 0.8 }, { 1.25, 1.75, 0.7 } },
})
local function lantern(x, y, turns, shadow)
	add("graveyard/post_lantern.glb", { x, y }, { fire = 0.1, power = 5, radius = 0.25, turns = turns, shadow = shadow })
end
lantern(2.3, -2.2, 3, true)
lantern(-2.9, -5.9, 1, true)
lantern(0.1, -9.9, 1, true)
lantern(-7.4, 2.4, 1, true)
lantern(9.4, 3.2, 0, true)
lantern(5, -14.2, 3, true)

local function some(name, list, more)
	for _, at in ipairs(list) do
		add(name, { at[1], at[2] }, table.merged({ turns = at[3] or random() * 4, radius = at[4] or 0.45 }, more or {}))
	end
end
some("barrel", { { 5.5, -8.9 }, { 6.3, -8.7 }, { 10.4, 0.6 }, { 0.9, -15 }, { 17.6, -5 } })
some("crate", { { 4.9, -9.6 }, { 0.4, -14.1 }, { 1.2, -13.6 }, { 17.4, -3.9 } })
some("sack", { { -8.6, 9.8 }, { -8.3, 10.4 }, { -3, -2.6 } }, { small = true })
some("hay", { { -14.8, 6.6, nil, 1 }, { -6.6, 12.6, nil, 1 }, { 2.4, 11.8, nil, 1 } })
some("wheelbarrow", { { -8.2, 8.6, 0.6, 0.6 }, { 11.6, -9, 2.4, 0.6 } })
some("stump", { { -15.6, -4.6 }, { 5, 13.4 }, { 11, 11.6 } })
-- A meadow for the sheep
for i = 0, 3 do
	add("fence", { 1 + 2 * i, 9.2 }, { wall = 2 })
end
for i = 0, 2 do
	add("fence", { 0, 10.2 + 2 * i }, { turns = 1, wall = 2 })
end
some("sheep", { { 2, 10.6 }, { 4.1, 12.2 }, { 5.8, 10.8 }, { 1.3, 13.4 }, { 7.6, 12.6 } })

-- Sea ------------------------------------------------------------------------------------------------------------------------------------------------

add("jetty", { 3, -14.6 }, { floats = true })
add("boat_row", { 5.4, -18.6, 0 }, { floats = true, turns = 0.2 })
add("flag", { 1.3, -15.6 }, { radius = 0.2 })
some("rock_big", { { 17.4, 15.4, nil, 1.6 }, { 23.8, 14.6, nil, 1.6 }, { -20.6, 5, nil, 1.6 }, { -17.4, -12.4, nil, 1.6 } })
some("rock_4", { { 22.8, 9.6 }, { -18.8, 7.6 }, { -19.8, 2.6 }, { 15.6, -13 } })
some("rock_3", { { 18, -9.4 }, { -14.6, -13 }, { -8, -16 }, { 9, 17.4 }, { -16.2, 13.6 } })
some("rock_2", { { 16.6, -11.2 }, { -12.4, -14.2 }, { 12.4, 15.6 } }, { small = true })

-- Where people meet
local spots = {
	{ 1.4, -4.4 }, { -1.6, -3.4 }, { -3.6, -3.6 }, { 2.8, -14 }, { 1.4, -10.4 }, { 4.6, -6.8 }, { -4.4, 1 }, { -9.6, 7 }, { 11.4, -7.2 }, { 8.6, 2 }, { 17.2, 9.8 },
	{ -6.6, -4.6 }, { 5.2, -13.2 }, { -7.4, -0.8 }, { 12.6, 7.6 },
}

return place.finish{
	start = { 0.9, -6.6 }, turns = 2, heights = { BOTTOM - 0.1, 14 }, middle = { 0, -1 }, reach = { 13, 10 },
	hills = { cell = CELL, heights = heights, ways = ways, way_width = 1.5 }, spots = spots,
	topics = { "land", "village" },
	values = {
		["show.sun.hour"] = 16.75, ["show.sun.speed"] = 0.1, ["show.sun.turn"] = 35, ["show.sun.moon"] = 0.45,
		["show.camera.distance"] = 23, ["show.camera.pitch"] = 50,
		["show.fog.haze"] = 0.0, ["show.fog.clear"] = 40,
		["show.picture.contrast"] = 1.05, ["show.picture.saturation"] = 1.1, ["show.picture.vignette"] = 0.15,
		["show.sound.track"] = "island",
	},
	opening = {
		seconds = 9,
		keys = {
			{ from = { -26, -24, 9 }, to = { 0, 0, 1 }, fov = 40 }, { from = { -8, -28, 8 }, to = { 0, -4, 1.5 } }, { from = { 1, -22, 13 }, to = { 1, -7, 1 } },
		},
	},
	menu = {
		seconds = 90, loops = true,
		keys = {
			{ from = { -20, -22, 11 }, to = { 0, 0, 1.5 } }, { from = { 14, -24, 11 }, to = { 0, 1, 1.5 } }, { from = { 25, -6, 12 }, to = { 0, 2, 1.5 } },
			{ from = { 4, -20, 15 }, to = { -1, 2, 1 } },
		},
	},
	tour = {
		seconds = 30,
		keys = {
			{ from = { 10, -20, 6 }, to = { 2, -3, 1.5 } }, { from = { -13, -19, 12 }, to = { -5, 1, 1.5 } }, { from = { 0, -24, 16 }, to = { 0, 0, 1 } },
		},
	},
}

-- An old graveyard at night. The way leads from the gate in the south to the crypt in the north, around the old tree, where the dead dance.
local place = require("scene")()

local PIECE = 2.625 -- Of the fence, from pillar to pillar
local GATE = 1.58
local EAST, SOUTH = GATE + 5 * PIECE, -14
local NORTH = SOUTH + 12 * PIECE
local RING = 4.3 -- Where they dance, see src/Dead.cpp

local function add(name, at, more)
	return place.add(name:find("/") and name or "graveyard/" .. name .. ".glb", at, more)
end
-- Always the same numbers between 0 and 1, so the place is the same each time.
local seed = 7
local function random()
	seed = (seed * 16807) % 2147483647
	return seed / 2147483647
end

-- Ground and fence -----------------------------------------------------------------------------------------------------------------------------------

add("ground", { 0, 0 }, { ground = true })
-- Two pieces share the pillar between them.
local function fence(x, y, turns, is_broken)
	add(is_broken and "fence_broken" or "fence", { x, y }, { turns = turns, wall = 3 })
end
add("gate", { 0, SOUTH }, { wall = 3.2 })
for i = 0, 4 do
	fence(-GATE - PIECE * (i + 0.5), SOUTH, 0, i == 3)
	fence(GATE + PIECE * (i + 0.5), SOUTH, 0, i == 1)
end
for i = 0, 10 do
	fence(EAST * (2 * i - 10) / 11, NORTH, 0, i == 8)
end
for i = 0, 11 do
	fence(-EAST, SOUTH + PIECE * (i + 0.5), 1, i == 4)
	fence(EAST, SOUTH + PIECE * (i + 0.5), 1, i == 8)
end

local PATHS = { "path_A", "path_B", "path_C", "path_D" }
local function stones(x, y)
	add(PATHS[1 + math.floor(random() * 4)], { x, y }, { small = true, ground = true, turns = random() * 4 })
end
for i = 0, 5 do
	stones((random() - 0.5) * 0.4, -13.7 + 1.5 * i)
end
for i = 0, 2 do
	stones((random() - 0.5) * 0.3, 5.8 + 1.45 * i)
end
for i = 0, 17 do
	local angle = i / 18 * 2 * math.pi
	stones(RING * math.cos(angle), RING * math.sin(angle))
end

-- In the middle --------------------------------------------------------------------------------------------------------------------------------------

add("tree_dead_large_decorated", { 0, 0 }, { size = 1.25, radius = 0.5, fire = 0.09, power = 2.5 })
add("crypt", { 0, 12.4 }, { radius = 2.9 })
add("bell_frame", { 5.2, 8.3 }, { radius = 0.75, role = "bell" })
add("shrine_candles", { -5.2, 8.4 }, { radius = 0.5, fire = 0.07, power = 1.5 })

-- A lamp shines out of the holes of each face.
local function jack(name, x, y, turns, size)
	add(name, { x, y }, { radius = 0.55 * size, turns = turns, size = size, fire = 0.1, power = 5, hollow = true })
end
jack("jack_orange", -2.5, 8.9, 0.15, 1.1)
jack("jack_yellow", 2.5, 8.9, -0.2, 1)
jack("jack_orange", 2.5, -11.6, 1.4, 1)
jack("jack_yellow", -9.6, -9.4, 0.5, 1.2)
add("pumpkin_small", { -3.5, 8 }, { radius = 0.25 })
add("pumpkin_orange", { 3.5, 8.1 }, { radius = 0.4, turns = 0.6 })
add("plaque_candles", { -1.55, 7.7 }, { size = 0.6, small = true, fire = 0.06, power = 1.1 })
add("skull_candle", { 1.6, 7.9 }, { small = true, size = 0.7, radius = 0.3, turns = -0.2, fire = 0.06, power = 0.9 })

for _, at in ipairs({ { -1.9, -8.4, 1 }, { 6.3, -1.2, 1 }, { -6.3, 1.6, -1 }, { 2.1, -5.9, -1 } }) do
	add("post_lantern", { at[1], at[2] }, { turns = at[3], radius = 0.2, fire = 0.09, power = 3 })
end
add("bench", { -5.9, -2.6 }, { turns = 1.35, radius = 0.55 })
add("bench_decorated", { 5.4, -3.9 }, { turns = -1.6, radius = 0.6, fire = 0.07, power = 1.5 })

-- Graves ---------------------------------------------------------------------------------------------------------------------------------------------

local STONES = { "grave_A", "gravestone", "grave_B", "grave_A_destroyed", "gravestone" }
local TOPS = { grave_A = 1.58, gravestone = 1.19, grave_B = 1.62 }
local number = 0
local earth = {}
-- For crows: on the fence, on the bell, and on some of the stones
local perches = {
	{ 5.2, 8.3, 2.58 }, { EAST, SOUTH + 4 * PIECE, 1.65 }, { -EAST, SOUTH + 6 * PIECE, 1.65 }, { GATE + PIECE, SOUTH, 1.65 }, { EAST * 5 / 11, NORTH, 1.65 },
}
-- Whoever lies under loose earth gets up when the bell rings.
local function grave(x, y, is_loose, name)
	number = number + 1
	name = name or STONES[1 + number % #STONES]
	add(name, { x, y }, { radius = 0.55, turns = (random() - 0.5) * 0.12 })
	if number % 5 == 2 and TOPS[name] then
		perches[#perches + 1] = { x, y, TOPS[name] }
	end
	if is_loose then
		earth[#earth + 1] = { x, y - 1.35 }
		add("mound", { x, y - 1.35 }, { small = true, role = "grave", turns = (random() - 0.5) * 0.1 })
	end
	if random() < 0.3 then
		add("lantern_standing", { x + 0.75, y - 0.45 }, { small = true, fire = 0.07, power = 1.3, radius = 0.2, turns = random() * 4 })
	end
end
for _, side in ipairs({ -1, 1 }) do
	grave(side * 7.8, 5.7, true)
	grave(side * 10.2, 6, true)
	grave(side * 12.2, 5.6, false, "gravemarker_A")
	grave(side * 8.2, 1.7, true)
	grave(side * 10.5, 2, true)
	grave(side * 12.4, 1.6, side == 1, "gravemarker_B")
	grave(side * 8.3, -2.3, side == -1)
	grave(side * 10.7, -2, true)
	grave(side * 7.6, 12.8, false)
	grave(side * 10.2, 12.5, false)
end
grave(-7.4, -6.2, false, "gravemarker_A")
grave(-9.8, -5.9, false, "gravemarker_B")

-- Somebody has dug here not long ago.
add("open_grave", { 9, -7 }, { ground = true, radius = 1.15 })
add("coffin_decorated", { 11.8, -7.4 }, { radius = 0.9, turns = 0.12 })
add("grave_B", { 9, -4.9 }, { radius = 0.55 })
add("lantern_standing", { 7, -5.6 }, { small = true, fire = 0.08, power = 2, radius = 0.2 })
add("skull", { 7.2, -8.6 }, { small = true, size = 0.6, turns = 0.7 })
add("bone", { 7.6, -9, 0.06 }, { small = true, turns = 0.4 })
add("ribcage", { 11, -9.6, 0.25 }, { small = true, turns = 0.8 })

-- Trees and pumpkins ---------------------------------------------------------------------------------------------------------------------------------

add("tree_dead_large", { -12.2, 9.4 }, { radius = 0.35, turns = 0.4 })
add("tree_dead_medium", { 12.3, 9.2 }, { radius = 0.3, turns = 2.2 })
add("tree_dead_medium", { -5.6, -9.8 }, { radius = 0.3, turns = 1 })
add("tree_dead_small", { 5.6, -10.6 }, { radius = 0.25, turns = 3 })
add("tree_dead_large", { 12.4, -11.6 }, { radius = 0.35, turns = 1.7 })

for i = 1, 13 do
	local angle, far = i * 2.4, 0.75 * math.sqrt(i) + 0.4
	local name = i % 3 == 0 and "pumpkin_yellow" or i % 3 == 1 and "pumpkin_orange" or "pumpkin_small"
	local size = 0.75 + 0.5 * random()
	add(name, { -9.8 + 1.15 * far * math.cos(angle), -10 + 0.8 * far * math.sin(angle) }, { turns = random() * 4, size = size, radius = 0.33 * size })
end

-- On the hills around, but not in front of the camera
local PINES = { "pine_orange_large", "pine_yellow_medium", "pine_orange_medium", "pine_yellow_large" }
local function pine(x, y)
	local out = math.max(math.abs(x) - 17, y - 18, 0)
	add(PINES[1 + math.floor(random() * 4)], { x, y, math.min(out * 0.12, 2) }, { turns = random() * 4, size = 0.9 + 0.35 * random() })
end
for i = 0, 11 do
	for _, side in ipairs({ -1, 1 }) do
		pine(side * (17.8 + 1.4 * random()), -11 + 2.9 * i + random())
		pine(side * (21 + 3 * random()), -9 + 2.9 * i + random())
	end
end
for i = 0, 10 do
	pine(-14 + 2.8 * i + random(), 20.2 + 1.2 * random())
	pine(-15.5 + 3.1 * i + random(), 23.4 + 2 * random())
end

-- Grass, but not on the way, not on fresh earth, and not where they dance
local function isFree(x, y)
	for _, at in ipairs(earth) do
		if math.abs(x - at[1]) < 0.65 and math.abs(y - at[2]) < 1.1 then
			return false
		end
	end
	return x * x + y * y > 35 and math.abs(x) > 1.5 and not (math.abs(x - 9) < 1.35 and math.abs(y + 7) < 1.35) and not (math.abs(x) < 2.6 and y > 9)
end
for _ = 1, 760 do
	local x, y = -16 + 32 * random(), -14.5 + 33 * random()
	if isFree(x, y) then
		add("grass_" .. 1 + math.floor(random() * 3), { x, y }, { small = true, turns = random() * 4, size = 0.8 + 0.7 * random() })
	end
end

return place.finish{
	start = { 0, -10.6 }, turns = 2, heights = { 0, 8 }, middle = { 0, 0 }, reach = { 9.5, 7.5 },
	carries = "graveyard/lantern.glb",
	perches = perches,
	topics = { "dead", "night", "fires" },
	values = {
		["show.sun.hour"] = 20.5, ["show.sun.turn"] = 125, ["show.sun.moon"] = 0.5, ["show.sun.sky"] = 0.1, ["show.fires.power"] = 0.75,
		["show.camera.distance"] = 15.5,
		["show.fog.density"] = 0.15, ["show.fog.height"] = 0.25, ["show.fog.fade"] = 0.5, ["show.fog.wind"] = 0.3,
		["show.picture.temperature"] = -0.05, ["show.picture.contrast"] = 1.15, ["show.picture.vignette"] = 0.3, ["show.picture.bloom"] = 0.07,
		["show.sound.track"] = "night", ["show.sound.state"] = "danger",
	},
	opening = {
		seconds = 10,
		keys = {
			{ from = { 1.2, 3, 1.6 }, to = { 0, 12, 2.4 }, fov = 40 },
			{ from = { 4.5, -4, 3 }, to = { 0, 8, 1.2 } },
			{ from = { 0, -17.5, 6 }, to = { 0, -4, 0.5 } },
		},
	},
	menu = {
		seconds = 70, loops = true,
		keys = {
			{ from = { -5, -9, 3.6 }, to = { 1, 3, 1 } }, { from = { -9, -1, 4 }, to = { 2, 6, 1 } },
			{ from = { 0, -3, 5.5 }, to = { 1, 11, 1 } }, { from = { 9, -2, 4 }, to = { -1, 5, 1 } }, { from = { 5, -10, 4.4 }, to = { 0, 1, 1 } },
		},
	},
	tour = {
		seconds = 34,
		keys = {
			{ from = { 2.4, 1.5, 2 }, to = { 5.2, 8.3, 1.6 }, fov = 45 }, { from = { 5, 1, 2.2 }, to = { 9.4, 4.4, 0.6 }, fov = 45 },
			{ from = { 3, -5.5, 4 }, to = { 6, 4, 0.5 } }, { from = { -5, -8.5, 4.4 }, to = { 0, 0, 0.8 } },
			{ from = { -8, -2, 3 }, to = { 0, 1, 1 } }, { from = { 0, -13.5, 10 }, to = { 0, 1, 0 } },
		},
	},
}

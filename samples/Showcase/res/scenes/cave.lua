-- A cave with a lake. There is no lamp in it: crystals, mushrooms, fireflies and the water are all of its light. src/Cave.cpp says what they do.
local place = require("scene")()

local function add(name, at, more) return place.add("cave/" .. name .. ".glb", at, more) end
-- Always the same numbers between 0 and 1, so the place is the same each time.
local seed = 23
local function random()
	seed = (seed * 16807) % 2147483647
	return seed / 2147483647
end
local function between(low, high) return low + (high - low) * random() end

-- Ground ---------------------------------------------------------------------------------------------------------------------------------------------

local SIDE, CELL = 81, 0.5 -- Corners, and meters from one to the next
local LAKE = { 0, 1.5, 7.6, 5.4 } -- Middle and size. Its water is at z = 0.

local function smooth(t)
	t = math.max(0, math.min(1, t))
	return t * t * (3 - 2 * t)
end
-- Below 1 it is in the lake.
local function lakeAt(x, y)
	local dx, dy = (x - LAKE[1]) / LAKE[3], (y - LAKE[2]) / LAKE[4]
	local angle = math.atan2(dy, dx)
	return math.sqrt(dx * dx + dy * dy) * (1 + 0.09 * math.sin(3 * angle + 0.8) + 0.06 * math.sin(5 * angle + 2.4))
end
-- Below 1 it is in the cave.
local function caveAt(x, y)
	local angle = math.atan2(y, x)
	return math.sqrt((x / 16) ^ 2 + (y / 12.6) ^ 2) * (1 + 0.05 * math.sin(4 * angle + 1.1) + 0.04 * math.sin(7 * angle + 0.4))
end
local function rough(x, y) return math.sin(1.7 * x + 2.3 * y) * math.sin(2.9 * x - 1.1 * y) + 0.6 * math.sin(4.3 * x + 0.7) * math.sin(3.7 * y + 1.9) end
local function heightAt(x, y)
	local lake, cave = lakeAt(x, y), caveAt(x, y)
	-- Even, because small bumps throw shadows that are smaller than what indirect light can show.
	local z = 0.05 + 0.5 * smooth((lake - 1) / 0.9)
	if lake < 1.12 then
		z = math.min(z, 0.95 * (lake - 1) * (lake > 1 and 1 or 1.25))
		z = math.max(z, -0.5)
	end
	-- Walls in steps, high in the north and low in front of the camera
	local out = (cave - 1) * 13
	if out > 0 then
		local high = 1.1 + 4.6 * smooth((y + 9) / 9)
		local steps = out * 2.4 + 0.5 * rough(0.5 * x, 0.5 * y)
		z = z + math.min(math.max(steps, 0), high + 0.35 * rough(0.6 * x, 0.7 * y) + 0.12 * out)
	end
	return z
end
local heights = {}
for y = 0, SIDE - 1 do
	for x = 0, SIDE - 1 do
		heights[#heights + 1] = heightAt((x - (SIDE - 1) / 2) * CELL, (y - (SIDE - 1) / 2) * CELL)
	end
end

-- Light ----------------------------------------------------------------------------------------------------------------------------------------------

local ICE, VIOLET, ROSE, EMERALD, AMBER = "#5cc8ff", "#a274ff", "#ff6ab4", "#46f0b0", "#ffb84a"
local taken = {} -- x, y and radius of all that stands there

local function free(x, y, radius)
	for _, one in ipairs(taken) do
		if (x - one[1]) ^ 2 + (y - one[2]) ^ 2 < (radius + one[3]) ^ 2 then
			return false
		end
	end
	return true
end
local function take(x, y, radius) taken[#taken + 1] = { x, y, radius } end
take(0, -7, 1.6) -- The player starts there.

local function crystal(kind, x, y, size, tint)
	add("crystal_" .. kind, { x, y }, { role = "CRYSTAL", turns = random() * 4, size = size, tint = tint })
	take(x, y, 0.55 * size)
end

-- So low that only its top is above the ground of the lake: indirect light is too coarse for its many small sides, and would flicker there.
add("islet", { 0, 1.5, -0.42 }, { turns = 0.4 })
add("heart", { 0, 1.5, 0.55 }, { role = "HEART", radius = 1.9, tint = "#8fe8ff" })
take(0, 1.5, 2.6)

-- Groups in the colors of their neighbors
crystal("D", -10.6, 6.2, 1.25, VIOLET) crystal("A", -11.7, 4.9, 1, VIOLET) crystal("B", -9.5, 7.3, 0.9, ROSE)
crystal("A", 9.7, 7.1, 1.2, EMERALD) crystal("C", 11, 5.9, 1, ICE) crystal("B", 8.6, 8.3, 0.85, EMERALD)
crystal("D", -0.8, 10.1, 1.3, ICE) crystal("C", 0.7, 10.4, 1, VIOLET) crystal("B", -2.2, 9.6, 0.9, ICE)
crystal("A", -12.6, -3.2, 1.1, AMBER) crystal("B", -11.6, -4.3, 0.85, AMBER)
crystal("D", 12.6, -2.4, 1.1, ROSE) crystal("C", 11.7, -3.6, 0.9, ROSE) crystal("B", 13, -1.1, 0.8, VIOLET)
crystal("C", -5.6, -8.2, 0.95, EMERALD) crystal("B", 5.8, -8, 1, AMBER)
crystal("B", -4.2, 3.9, 0.7, ICE) crystal("C", 4.6, -0.9, 0.65, VIOLET) -- In the water

-- Stone ----------------------------------------------------------------------------------------------------------------------------------------------

local function stone(name, x, y, size, radius)
	add(name, { x, y, -0.05 }, { turns = random() * 4, size = size, radius = radius * size })
	take(x, y, radius * size)
end
stone("spike_A", -8.4, 5.2, 1.15, 0.62) stone("spike_B", 7.6, 6.3, 1.1, 0.55) stone("spike_A", 13, 2.2, 1.25, 0.62) stone("spike_B", -13.4, 1.2, 1.2, 0.55)
stone("spike_A", -9.4, -5.7, 1, 0.62) stone("spike_B", 9.4, -5.2, 1.1, 0.55) stone("spike_A", 4.1, 9.4, 1.05, 0.62) stone("spike_B", -5.6, 8.9, 1.15, 0.55)
stone("boulder_A", 10.5, -0.2, 0.75, 1) stone("boulder_B", -10.4, -0.6, 0.8, 1) stone("boulder_A", 2.8, -9.6, 0.6, 1) stone("boulder_B", 7.3, -6, 0.55, 1)
stone("boulder_A", -7.7, -7.7, 0.5, 1) stone("boulder_B", 1.9, 8.4, 0.5, 1)

-- Mushrooms, mostly in groups at the foot of something
local CAPS = { "#7cf5d8", "#6fd0ff", "#c69aff", "#ffd27a" }
local count = 0
for i = 1, 400 do
	local near = taken[1 + math.floor(random() * #taken)]
	local angle, far = random() * 6.283, near[3] + between(0.25, 1.1)
	local x, y = near[1] + math.cos(angle) * far, near[2] + math.sin(angle) * far
	if i % 3 == 0 then
		x, y = between(-14, 14), between(-11, 11)
	end
	if count < 34 and caveAt(x, y) < 0.95 and lakeAt(x, y) > 1.15 and free(x, y, 0.35) then
		local kind = ({ "A", "B", "C" })[1 + math.floor(random() * 3)]
		add("mushroom_" .. kind, { x, y }, { role = "MUSHROOM", turns = random() * 4, size = between(0.75, 1.2), tint = CAPS[1 + math.floor(random() * #CAPS)] })
		take(x, y, 0.3)
		count = count + 1
	end
end

return place.finish{
	start = { 0, -7 }, turns = 2, heights = { -0.8, 7 }, middle = { 0, 0.5 }, reach = { 12, 9 },
	hills = { cell = CELL, heights = heights },
	topics = { "crystals" },
	values = {
		["show.sun.power"] = 0, ["show.sun.sky"] = 0, ["show.sun.moon"] = 0, ["show.sun.lamps"] = 0,
		["show.camera.distance"] = 16, ["show.camera.pitch"] = 52,
		["show.fog.density"] = 0.05, ["show.fog.height"] = 0.3, ["show.fog.fade"] = 0.6, ["show.fog.haze"] = 0,
		["show.picture.exposure"] = 1.5, ["show.picture.contrast"] = 1.05, ["show.picture.vignette"] = 0.2, ["show.picture.bloom"] = 0.08,
		["show.sound.track"] = "cave",
	},
	opening = {
		seconds = 10,
		keys = {
			{ from = { -8, -6.5, 2.7 }, to = { -1, 2, 1.7 }, fov = 40 }, { from = { -2, -8.5, 3 }, to = { 0, 2, 1.4 } }, { from = { 0, -17, 10 }, to = { 0, -3, 0.5 } },
		},
	},
	menu = {
		seconds = 80, loops = true,
		keys = {
			{ from = { -8.5, -7, 3.2 }, to = { 0, 2, 1 } }, { from = { 0, -9.5, 4.2 }, to = { 0, 3, 0.8 } }, { from = { 8.5, -6.5, 3.4 }, to = { 0, 2, 1 } },
			{ from = { 0, -10.5, 6.5 }, to = { 0, 2, 0.5 } },
		},
	},
	tour = {
		seconds = 32,
		keys = {
			{ from = { 5, -5.5, 2.7 }, to = { 0, 2, 1.5 }, fov = 45 }, { from = { 9, -1, 2.8 }, to = { 0, 4, 1 } }, { from = { 3, -8, 4 }, to = { -5, 5, 0.8 } },
			{ from = { -8, -7, 4 }, to = { 0, 2, 0.8 } }, { from = { 0, -14.5, 10 }, to = { 0, 1, 0 } },
		},
	},
}

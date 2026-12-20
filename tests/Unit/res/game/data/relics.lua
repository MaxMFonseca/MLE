
local cells = {}
for i = 1, 49 do cells[i] = { x = (i - 1) % 7 + 1, y = math.ceil(i / 7), blocked = i % 7 == 0 or i > 42 } end
live.relic_cells = cells
local relics = {}
local function add(id, tier, icon, w, h, x, y) relics[#relics + 1] = { id = id, tier = tier, icon = "relics/" .. icon .. ".png", w = w, h = h, x = x or false, y = y or false, mask = {}, affixes = { "+12% damage", "+3 life per second" } } end
add("a", 1, "green1", 1, 1, 2, 2) add("b", 2, "violet2", 2, 2, 4, 3)
for i = 1, 14 do add("g" .. i, 1 + i % 4, ({ "green", "violet", "player" })[1 + i % 3] .. (1 + i % 4), 1 + i % 2, 1 + i % 3 % 2) end
live.relics = relics
for _, r in ipairs(relics) do for y = 1, r.h do r.mask[y] = {} for x = 1, r.w do r.mask[y][x] = true end end end
local function find(id) for i, r in ipairs(relics) do if r.id == id then return i, r end end end
G.can_place_relic = function(id, x, y)
	local _, r = find(id)
	for cx = x, x + r.w - 1 do for cy = y, y + r.h - 1 do
		if cx > 6 or cy > 6 then return false end
		for _, o in ipairs(relics) do if o.x and o ~= r and cx >= o.x and cx < o.x + o.w and cy >= o.y and cy < o.y + o.h then return false end end
	end end
	return true
end
local function change(id, x, y) local i, r = find(id); local new = {}; for k, v in ipairs(relics) do new[k] = v end; new[i] = table.merged(r, { x = x, y = y }); new[i].x = x or false; new[i].y = y or false; relics = new; live.relics = new end
G.place_relic = function(id, x, y) local ok = G.can_place_relic(id, x, y) if ok then change(id, x, y) end return ok end
G.remove_relic = function(id) change(id) end

local materials = {}
for i = 1, 40 do materials[i] = { id = "m" .. i, icon = i % 2 == 0 and "icons/gold.png" or "icons/skills/fireball.png", description = "What material " .. i .. " does", count = i % 5 } end
live.crafting = { message = "Put materials into the sockets.", ready = false, sockets = { materials[2], false, materials[3], false, false }, materials = materials }

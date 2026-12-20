-- What stands in the room. z is up, `at` is { x, y } or { x, y, z }, and `turns` are quarters to the left.
-- Nobody walks through something with a `radius`. A model with the socket `flame` burns, and its fire is so large.
-- Things that are `small` are not in the way of the light that the others send back.

local things = { { model = "world/floor.gltf", ground = true } }

local function add(name, at, more)
	local thing = more or {}
	thing.model = "world/" .. name .. ".glb"
	thing.at = at
	things[#things + 1] = thing
end

for i = -2, 2 do
	add((i == -2 or i == 2) and "wall_window" or "wall", { 3 * i, 6 })
	add("wall_low", { 3 * i, -6 })
end
for i = -1, 1 do
	add("wall", { -8, 3 * i }, { turns = 1 })
	add(i == 0 and "wall_hole" or "wall", { 8, 3 * i }, { turns = 1 })
end
for _, x in ipairs({ -8, 8 }) do
	add("pillar", { x, 5.6 })
	add("pillar", { x, -5.6 })
end
add("pillar", { -3.5, 1.8 }, { radius = 0.65 })
add("pillar", { 3.5, 1.8 }, { radius = 0.65 })
add("pillar_broken", { -3.5, -2.4 }, { radius = 0.65 })

add("torch_wall", { -3, 5.62, 1.6 }, { fire = 0.15 })
add("torch_wall", { 3, 5.62, 1.6 }, { fire = 0.15 })
add("brazier", { 4.3, -2.6 }, { radius = 0.45, fire = 0.24 })
add("brazier", { -6.6, -0.6 }, { radius = 0.45, fire = 0.24 })

add("banner", { 0, 5.6, 0.5 })
add("barrel", { -6.8, 4.6 }, { radius = 0.5 })
add("barrel", { -5.7, 4.9 }, { radius = 0.5, turns = 0.4 })
add("barrel_small", { -6.7, 3.6 }, { radius = 0.35 })
add("crate", { 6.8, 4.5 }, { radius = 0.6, turns = 0.2 })
add("crate", { 6.8, 3.2 }, { radius = 0.6 })
add("crate_small", { 6.8, 4.4, 0.9 }, { turns = 0.5 })
add("coffin", { 0, 3.6 }, { radius = 0.8, turns = 0.9 })
add("crystals", { 7, -5 }, { radius = 0.6 })
add("rubble", { -6.9, -4.9 }, { radius = 0.8, turns = 0.4 })
add("bricks", { 2.2, 4.2 }, { small = true })
add("skull", { 1.8, -3.6 }, { small = true, turns = 0.7 })

return {
	size = { 15.2, 11.2 }, -- Where somebody can walk, around the middle
	things = things,
}

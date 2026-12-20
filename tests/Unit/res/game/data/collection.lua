
local a = { "Old", "Young", "Grey", "Angry", "Quiet", "Burning", "Frozen", "Hollow", "Golden", "Lost" }
local b = { "Wolf", "Bear", "Oak", "Knight", "Witch", "Slime", "Spider", "Golem", "Ghost", "Rat" }
local list = {}
for i = 0, 499 do
	list[i + 1] = { id = "entry" .. i, name = a[i % 10 + 1] .. " " .. b[math.floor(i / 10) % 10 + 1] .. " " .. (math.floor(i / 100) + 1), icon = "icons/skills/fireball.png", known = i % 7 ~= 0, description = "It lives in the forest." }
end
live.collection = list

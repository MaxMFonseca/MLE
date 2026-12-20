-- Colors, a table with every color that has a name. A game adds its own in a file mle/colors.patch.lua:
--
-- require("mle/colors").gold = Color("#FFC83C")

local names = {
	white = "#FFFFFF",
	black = "#000000",
	red = "#FF0000",
	green = "#00FF00",
	blue = "#0000FF",
	magenta = "#FF00FF",
	yellow = "#FFFF00",
	cyan = "#00FFFF",
	gray = "#666666",
	light_gray = "#BFBFBF",
	dark_gray = "#1A1A1A",
	transparent = "#00000000",
}

local Colors = setmetatable({}, {
	__index = function(_, name)
		error("there is no color '" .. tostring(name) .. "'", 2)
	end,
})

for _, list in ipairs({ names, require("mle/tailwind_colors") }) do
	for name, color in pairs(list) do
		Colors[name] = Color(color)
	end
end

return Colors

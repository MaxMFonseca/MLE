-- Helpers that Lua itself does not have. They become part of table, math and string.

-- A new table with the same content. Tables inside are not copied.
function table.copy(t)
	local ret = {}
	for key, value in pairs(t) do
		ret[key] = value
	end
	return ret
end

-- A new table with copies of all tables inside. Metatables are shared.
function table.deep_copy(t)
	local copies = {}
	local function copy(value)
		if type(value) ~= "table" then
			return value
		end
		if not copies[value] then
			local ret = {}
			copies[value] = ret
			for key, inner in pairs(value) do
				ret[key] = copy(inner)
			end
			setmetatable(ret, getmetatable(value))
		end
		return copies[value]
	end
	return copy(t)
end

-- A copy of base with everything that is in changes. Tables inside are merged too, but a list replaces the other one.
function table.merged(base, changes)
	local ret = table.deep_copy(base)
	for key, value in pairs(changes) do
		if type(value) == "table" and type(rawget(ret, key)) == "table" and #value == 0 and next(value) ~= nil then
			ret[key] = table.merged(ret[key], value)
		else
			ret[key] = table.deep_copy(value)
		end
	end
	return ret
end

-- Like pairs(), but always in the same order: numbers first, then texts. pairs() has another order in each start of the game.
-- for name, bow in table.sorted_pairs(bows) do
function table.sorted_pairs(t)
	local keys = {}
	for key in pairs(t) do
		if type(key) ~= "number" and type(key) ~= "string" then
			error("only numbers and texts have an order, and one of the keys is a " .. type(key), 2)
		end
		keys[#keys + 1] = key
	end
	table.sort(keys, function(a, b)
		if type(a) == type(b) then
			return a < b
		end
		return type(a) == "number"
	end)
	local i = 0
	return function()
		repeat
			i = i + 1
		until keys[i] == nil or t[keys[i]] ~= nil -- Somebody may have taken it away in the loop.
		return keys[i], t[keys[i]]
	end
end

function table.contains(t, wanted)
	for _, value in pairs(t) do
		if value == wanted then
			return true
		end
	end
	return false
end

-- The place of a value in a list, or nil.
function table.find(list, wanted)
	for place, value in ipairs(list) do
		if value == wanted then
			return place
		end
	end
	return nil
end

-- A new list with the values for which fn(value) says true.
function table.where(list, fn)
	local ret = {}
	for _, value in ipairs(list) do
		if fn(value) then
			ret[#ret + 1] = value
		end
	end
	return ret
end

-- A new list with fn(value) for each value.
function table.map(list, fn)
	local ret = {}
	for _, value in ipairs(list) do
		ret[#ret + 1] = fn(value)
	end
	return ret
end

function math.clamp(value, min, max)
	return math.max(min, math.min(value, max))
end

function math.lerp(from, to, factor)
	return from + (to - from) * factor
end

-- To the nearest whole number, or the nearest multiple of step.
function math.round(value, step)
	step = step or 1
	return math.floor(value / step + 0.5) * step
end

-- string.split("a,b,,c", ",") is { "a", "b", "", "c" }.
function string.split(text, separator)
	if (separator or "") == "" then
		error('the text between two parts is missing, like string.split(text, ",")', 2)
	end
	local ret = {}
	local start = 1
	while true do
		local first, last = text:find(separator, start, true)
		if not first then
			ret[#ret + 1] = text:sub(start)
			return ret
		end
		ret[#ret + 1] = text:sub(start, first - 1)
		start = last + 1
	end
end

-- Without spaces and line breaks at both ends.
function string.trim(text)
	return (text:match("^%s*(.-)%s*$"))
end

return true

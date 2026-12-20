-- For the files in scenes/, which say where everything is in a scene: local place = require("scene")()
-- z is up, `at` is { x, y } or { x, y, z }, and `turns` are quarters to the left. The front of a model looks to -y.
-- Nobody walks through something with a `radius`, through a line of the length `wall`, or through its `bodies`, which are { x, y, radius } each.
-- A model with the socket `flame`, or with `flame_1`, `flame_2` and so on, burns when `fire` says how large its flames are, and `power` is the light of all
-- of them.
-- With the socket `lamp`, its light comes from there. Things that are `small` are not in the way of the light that the others send back.
-- All keys are in src/Place.h.

return function()
	local place = { things = {} }

	function place.add(name, at, more)
		local thing = more or {}
		thing.model = name:find("/") and name or "world/" .. name .. ".glb"
		thing.at = at
		place.things[#place.things + 1] = thing
		return thing
	end

	-- What is left to say about the scene. `values` are the first numbers of its panel, by the names of the settings.
	function place.finish(rest)
		local values = {}
		for name, value in pairs(rest.values or {}) do
			values[name] = tostring(value)
		end
		rest.values = values
		rest.things = place.things
		return rest
	end

	return place
end

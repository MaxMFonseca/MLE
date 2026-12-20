-- A white surface without pictures. It has everything that a material can say, with the values that count when it does not:
--
-- -- materials/goblin_blood.lua
-- return {
-- 	from = "goblins/Pack1.glb#Body", -- Or another one like this file. What it says counts where this one says nothing.
-- 	base_color = "goblins/blood.png",
-- 	tint = "red300",
-- 	surface = "surfaces/wisp", -- See below
-- 	glow = 1.5,
-- }
return {
	-- Pictures, or false for none
	base_color = false,
	emission_map = false,
	normal = false, -- Its file needs use = "normal" for the cooker.
	orm = false, -- Red is occlusion, green is roughness and blue is metallic. Its file needs use = "data".

	-- They are multiplied with their pictures.
	tint = "white", -- A color for base_color
	emission = "black", -- A color, or with its strength: { "amber300", 2.5 }
	metallic = 0,
	roughness = 1,
	normal_strength = 1,
	occlusion_strength = 1,

	alpha = "opaque", -- "mask" leaves out pixels with less alpha than cutoff, "blend" shows what is behind them.
	cutoff = 0.5,
	both_sides = false,
	thing_color = 0, -- 1 to 4: this one of the colors that the game gives to each thing is multiplied too, for hair or the clothes of a team.

	-- surface = "surfaces/wisp" is a shader of the game, see mle/surface.glsl for how to write one. Its file surfaces/wisp.lua says which more values such a
	-- material can have, for example glow = 1.5. All of them together have place for 12 numbers. A color takes 4 of them, and a picture 1.
	--
	-- return {
	-- 	shader = "surfaces/wisp.frag",
	-- 	parameters = {
	-- 		glow = { type = "number", default = 1 }, -- Or vec2, vec3, vec4, color and picture
	-- 	},
	-- }
}

return {
	shader = "surfaces/beam.frag",
	parameters = {
		light = { type = "color", default = "#ffdf9c" },
		power = { type = "number", default = 1.1 },
		thick = { type = "number", default = 0.5 }, -- How much of what is behind it can still be seen. 0: all
	},
}

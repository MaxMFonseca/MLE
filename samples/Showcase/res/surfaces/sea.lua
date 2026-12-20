return {
	shader = "surfaces/sea.frag",
	parameters = {
		clear = { type = "number", default = 0.95 }, -- In this depth, a third of the light from the ground is left.
		sky = { type = "number", default = 1.3 }, -- How much of the sky it shows
	},
}

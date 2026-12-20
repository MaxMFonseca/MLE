return {
	shader = "surfaces/lake.frag",
	parameters = {
		clear = { type = "number", default = 0.5 }, -- Meters until not much of the ground is seen
		mirror = { type = "number", default = 0.55 }, -- How much of the cave it shows to somebody who looks straight down
	},
}

return {
	shader = "surfaces/pulse.frag",
	parameters = {
		depth = { type = "number", default = 0.7 }, -- 0: always bright, 1: dark between two waves
		speed = { type = "number", default = 2 },
	},
}

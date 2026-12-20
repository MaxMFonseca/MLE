return {
	materials = { palette_glow = "materials/skeleton" },
	clips = {
		attack = { loop = false, events = { { 0.47, "hit" } } },
	},
	sockets = {
		right_hand = { joint = "handslot.r" },
		left_hand = { joint = "handslot.l" },
		head = { joint = "head" },
		crown = { joint = "head", position = { 0, 0.585, 0 } },
		goblet = { joint = "handslot.r", position = { 0, -0.07, 0 } },
	},
}

return {
	clips = {
		walk = { events = { { 0.23, "step" }, { 0.83, "step" } } },
		attack = { loop = false, events = { { 0.83, "hit" } } },
		spin = { loop = false, events = { { 0.55, "hit" }, { 1.00, "hit" } } },
		hit = { loop = false },
		spawn = { loop = false },
		death = { loop = false },
	},
	sockets = {
		right_hand = { joint = "handslot.r" },
		left_hand = { joint = "handslot.l" },
		head = { joint = "head" },
	},
}

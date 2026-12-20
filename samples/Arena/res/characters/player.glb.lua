return {
	materials = { palette = "materials/player" },
	clips = {
		run = { events = { { 0.10, "step" }, { 0.43, "step" } } },
		run_back = { events = { { 0.17, "step" }, { 0.50, "step" } } },
		run_left = { events = { { 0.03, "step" }, { 0.40, "step" } } },
		run_right = { events = { { 0.07, "step" }, { 0.37, "step" } } },
		shoot = { loop = false, events = { { 0.23, "release" } } },
		slash = { loop = false, events = { { 0.25, "hit" } } },
		slash_2 = { loop = false, events = { { 0.17, "hit" } } },
		cast = { loop = false, events = { { 0.27, "release" } } },
		dash = { loop = false },
		death = { loop = false },
	},
	sockets = {
		right_hand = { joint = "handslot.r" },
		left_hand = { joint = "handslot.l" },
		head = { joint = "head" },
	},
}

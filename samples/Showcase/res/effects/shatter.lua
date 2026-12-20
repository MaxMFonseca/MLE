-- A crystal that breaks. The stage says which color, and the large pieces are its own.
return {
	importance = 2,
	light = { color = "white", power = 5, size = 0.4, fades = 0.45 },
	parts = {
		{ burst = 46, life = { 0.4, 1.1 }, speed = { 1, 5.5 }, cone = 85, gravity = -7, drag = 1.2, size = { 0.05, 0.01 }, stretch = 0.03, glow = 9 },
		{ burst = 14, life = { 0.8, 1.9 }, speed = { 0.2, 0.9 }, radius = 0.3, gravity = -0.2, drag = 1, size = { 0.035, 0.01 }, glow = 7 },
		{ burst = 1, life = 0.18, size = { 0.5, 1.5 }, glow = 3 },
	},
}

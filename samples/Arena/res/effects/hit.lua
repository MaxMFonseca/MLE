-- A weapon has found somebody.
return {
	importance = 3,
	light = { color = "#ffb070", power = 1.6, size = 0.25, fades = 0.16 },
	parts = {
		{
			burst = 18,
			life = { 0.15, 0.4 },
			speed = { 3, 8 },
			cone = 100,
			gravity = -9,
			drag = 3,
			size = { 0.06, 0.02 },
			stretch = 0.03,
			glow = 10,
		},
		{ burst = 1, life = 0.12, size = { 0.5, 1.3 }, glow = 3 },
	},
}

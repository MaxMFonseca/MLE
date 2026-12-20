-- Behind a cold light. The stage says which color, and the light of it is a lamp.
return {
	importance = 0.5,
	parts = {
		{
			per_second = 12,
			life = { 0.7, 1.6 },
			speed = { 0.05, 0.3 },
			radius = 0.05,
			gravity = 0.25,
			drag = 0.5,
			size = { 0.05, 0.01 },
			glow = 5,
		},
		{ per_second = 3, life = { 0.5, 0.8 }, size = { 0.16, 0.34 }, opacity = { 0.5, 0 }, glow = 1.5 },
	},
}

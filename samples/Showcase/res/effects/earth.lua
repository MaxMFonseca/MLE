-- Loose earth, where somebody climbs out of the ground or sinks into it
return {
	lasts = 0.9,
	parts = {
		{
			burst = 26,
			per_second = 30,
			life = { 0.5, 1.1 },
			speed = { 0.8, 2.6 },
			cone = 55,
			radius = 0.45,
			gravity = -7,
			size = { 0.09, 0.05 },
			spin = { -300, 300 },
			color = "#6a4e38",
			cover = 1,
			lit = 1,
		},
		{
			burst = 5,
			life = { 0.9, 1.8 },
			speed = { 0.2, 0.7 },
			radius = 0.5,
			drag = 1.5,
			size = { 0.4, 1.3 },
			color = "#80705c",
			opacity = { 0.4, 0 },
			cover = 1,
			lit = 1,
		},
	},
}

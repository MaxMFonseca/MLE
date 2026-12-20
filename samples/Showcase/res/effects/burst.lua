-- A blast: a fireball that hits something, or a new level
return {
	importance = 3,
	light = { color = "#ffd0a0", power = 6, size = 0.4, fades = 0.5 },
	parts = {
		{ burst = 120, life = { 0.5, 1.4 }, speed = { 2, 9 }, cone = 80, gravity = -6, drag = 1.5, size = { 0.09, 0.02 }, stretch = 0.03, glow = 12 },
		{ burst = 1, life = 0.2, size = { 0.8, 2.6 }, glow = 4 },
	},
}

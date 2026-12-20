-- Somebody falls, and this is in the color of what he leaves behind.
return {
	importance = 0.8,
	light = { color = "white", power = 1.5, size = 0.3, fades = 0.25 },
	parts = {
		{ burst = 16, life = { 0.3, 0.8 }, speed = { 1, 4.5 }, cone = 85, gravity = -7, drag = 1.2, size = { 0.06, 0.015 }, stretch = 0.03, glow = 9 },
		{ burst = 4, life = { 0.4, 0.8 }, speed = { 0.2, 0.8 }, radius = 0.25, drag = 1, size = { 0.4, 0.9 }, spin = { -40, 40 }, color = "#8a8078", opacity = { 0.35, 0 }, cover = 1, lit = 1 },
	},
}

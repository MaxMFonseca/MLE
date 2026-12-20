-- Behind a fireball. Its light is a lamp.
return {
	importance = 0.7,
	parts = {
		{ per_meter = 16, life = { 0.2, 0.45 }, speed = { 0.1, 0.6 }, radius = 0.08, gravity = 1, drag = 1, size = { 0.32, 0.12 }, color = { "#ffb040", "#ff2808" }, opacity = { 0.7, 0 }, glow = 8 },
		{ per_meter = 3, life = { 0.3, 0.8 }, speed = { 0.4, 1.6 }, radius = 0.1, gravity = -2, drag = 1, size = { 0.045, 0.015 }, stretch = 0.03, color = { "#ffd080", "#ff5010" }, glow = 14 },
	},
}

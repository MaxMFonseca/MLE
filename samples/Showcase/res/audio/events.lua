-- Of the crystals
local TONES = { "sounds/crystal_1.wav", "sounds/crystal_2.wav", "sounds/crystal_3.wav", "sounds/crystal_4.wav", "sounds/crystal_5.wav" }
local NEAR = { near = 4, far = 26, pan = 0.7 }

return {
	["show.step"] = {
		variants = { "sounds/step_1.wav", "sounds/step_2.wav", "sounds/step_3.wav" },
		volume = { 0.7, 1 }, pitch = { 0.92, 1.08 }, bus = "steps", priority = 20,
	},
	-- Forty at once are one sound that is a bit louder.
	["show.hit"] = {
		variants = { "sounds/hit_1.wav", "sounds/hit_2.wav", "sounds/hit_3.wav" },
		volume = { 0.8, 1 }, pitch = { 0.9, 1.1 }, bus = "combat",
		coalesce = { window_ms = 80, gain_per_doubling = 0.08, max_gain = 1.3 },
	},
	-- Makes the music quieter for a moment
	["show.chime"] = {
		variants = { "sounds/chime.wav" }, priority = 200, limit = { instances = 2, steal = "oldest" },
		duck = { bus = "music", gain_db = -10, attack_ms = 20, release_ms = 900 },
	},
	["show.click"] = { variants = { "sounds/click.wav" }, bus = "ui" },
	["show.bell"] = {
		variants = { "sounds/bell.wav" }, priority = 200, limit = { instances = 2, steal = "oldest" }, spatial = { near = 6, far = 40, pan = 0.4 },
		duck = { bus = "music", gain_db = -9, attack_ms = 20, release_ms = 2500 },
	},
	["show.thunder"] = {
		variants = { "sounds/thunder.wav" }, priority = 200, limit = { instances = 2, steal = "oldest" },
		duck = { bus = "music", gain_db = -6, attack_ms = 20, release_ms = 2000 },
	},
	["show.dig"] = {
		variants = { "sounds/dig.wav" }, volume = { 0.7, 1 }, pitch = { 0.85, 1.15 }, bus = "steps", spatial = { near = 4, far = 24, pan = 0.6 },
	},
	["show.crow"] = {
		variants = { "sounds/crow_1.wav", "sounds/crow_2.wav" }, volume = { 0.7, 1 }, pitch = { 0.9, 1.15 }, spatial = { near = 3, far = 26, pan = 0.7 },
		coalesce = { window_ms = 60 },
	},
	["show.night"] = { variants = { "sounds/night.ogg" }, volume = 0.5 },
	["show.sea"] = { variants = { "sounds/sea.ogg" } },
	["show.crickets"] = { variants = { "sounds/crickets.ogg" } },
	["show.gull"] = { variants = { "sounds/gull_1.wav", "sounds/gull_2.wav" }, spatial = { near = 6, far = 40, pan = 0.8 }, limit = { instances = 2, steal = "oldest" } },
	["show.church"] = { variants = { "sounds/church.wav" }, spatial = { near = 8, far = 60, pan = 0.6 } },
	["show.splash"] = { variants = { "sounds/splash.wav" }, spatial = { near = 6, far = 30, pan = 0.8 } },
	["show.earth"] = { variants = { "sounds/earth.wav" }, volume = 1.5 },
	-- The larger a crystal is, the lower it rings. All of them have the same five tones, so whatever rings together fits.
	["show.crystal_high"] = { variants = TONES, volume = { 0.5, 0.7 }, spatial = NEAR, limit = { instances = 10, steal = "oldest" } },
	["show.crystal_middle"] = { variants = TONES, volume = { 0.7, 0.9 }, pitch = 0.5, spatial = NEAR, limit = { instances = 10, steal = "oldest" } },
	["show.crystal_low"] = { variants = TONES, volume = { 0.9, 1.1 }, pitch = 0.375, spatial = NEAR, limit = { instances = 8, steal = "oldest" } },
	["show.crystal_heart"] = { variants = { "sounds/crystal_1.wav" }, volume = 1.6, pitch = 0.25, spatial = NEAR, limit = { instances = 2, steal = "oldest" } },
	["show.crystal_grows"] = {
		variants = { "sounds/crystal_grows.wav" }, volume = { 0.7, 0.9 }, pitch = { 0.9, 1.15 }, spatial = NEAR, limit = { instances = 6, steal = "oldest" },
	},
	["show.crystal_breaks"] = {
		variants = { "sounds/crystal_breaks_1.wav", "sounds/crystal_breaks_2.wav", "sounds/crystal_breaks_3.wav" }, volume = { 0.7, 0.9 },
		pitch = { 1, 1.3 }, spatial = NEAR, limit = { instances = 6, steal = "oldest" },
	},
	-- All light goes out, and nearly all of the music.
	["show.heart"] = {
		variants = { "sounds/bell.wav" }, pitch = 0.5, priority = 200, spatial = { near = 8, far = 40, pan = 0.4 }, limit = { instances = 1, steal = "oldest" },
		duck = { bus = "music", gain_db = -18, attack_ms = 300, release_ms = 4000 },
	},
	["show.drop"] = {
		variants = { "sounds/drop_1.wav", "sounds/drop_2.wav", "sounds/drop_3.wav" }, volume = { 0.4, 0.8 }, pitch = { 0.8, 1.2 },
		spatial = { near = 3, far = 22, pan = 0.8 }, limit = { instances = 4, steal = "oldest" },
	},
	["show.throw"] = {
		variants = { "sounds/dig.wav" }, volume = { 0.25, 0.35 }, pitch = { 1.7, 2.1 }, bus = "combat", limit = { instances = 3, steal = "oldest" },
	},
	["show.hum"] = { variants = { "sounds/hum.wav" }, volume = 2, spatial = { near = 2, far = 14, pan = 0.9 } },
}

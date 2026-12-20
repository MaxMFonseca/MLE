-- Who fights in the room, and how many of them. A change is in the running game at once, and the fight begins again.
-- 1 unit is 1 meter, and `attack_pause` is in seconds. `feet` is how fast the feet go in the clip `run`, so they do not slide at another speed.
-- `moments` says how many seconds an act lasts, and when a blow hits. They are those of the clips. The rules have them too, because a server has no
-- clips. Without a moment for `hit`, a blow does not stop somebody.

local shared = "characters/clips.glb#"
local player = "characters/player.glb#"
local spider = "characters/spider.glb#"
local brute = "characters/brute.glb#"

return {
	player = {
		model = "characters/player.glb",
		weapon = "weapons/sword.glb",
		clips = {
			idle = player .. "idle",
			run = player .. "run",
			run_back = player .. "run_back",
			run_left = player .. "run_left",
			run_right = player .. "run_right",
			attack = player .. "slash",
			attack_2 = player .. "slash_2",
			dash = player .. "dash",
			death = player .. "death",
		},
		moments = {
			attack = { lasts = 0.63, hits = 0.25 },
			attack_2 = { lasts = 0.67, hits = 0.17 },
		},
		radius = 0.35,
		weight = 5,
		health = 100,
		speed = 4.6,
		feet = 3.2,
		damage = 30,
		reach = 2.1,
		attack_speed = 1.35,
		attack_pause = 0,
	},

	-- `wave` is the first one with this kind, and a kind with twice the `share` comes twice as often.
	enemies = {
		{
			wave = 1,
			share = 3,
			model = "characters/skeleton.glb",
			clips = {
				idle = shared .. "idle",
				run = shared .. "run",
				attack = "characters/skeleton.glb#attack",
				hit = shared .. "hit",
				spawn = shared .. "spawn",
				death = shared .. "death",
			},
			moments = {
				attack = { lasts = 0.87, hits = 0.47 },
				hit = { lasts = 0.43 },
				spawn = { lasts = 1.43 },
			},
			radius = 0.35,
			health = 60,
			speed = 2.3,
			feet = 2.4,
			damage = 9,
			reach = 1.1,
		},
		{
			wave = 2,
			share = 2,
			model = "characters/spider.glb",
			clips = {
				idle = spider .. "idle",
				run = spider .. "run",
				attack = spider .. "attack",
				hit = spider .. "hit",
				spawn = spider .. "spawn",
				death = spider .. "death",
			},
			moments = {
				attack = { lasts = 0.63, hits = 0.33 },
				hit = { lasts = 0.3 },
				spawn = { lasts = 0.73 },
			},
			radius = 0.45,
			weight = 0.6,
			health = 30,
			speed = 3.4,
			feet = 3.4,
			damage = 5,
			reach = 0.9,
		},
		{
			wave = 3,
			share = 1,
			model = "characters/brute.glb",
			weapon = "weapons/great_axe.glb",
			clips = {
				idle = brute .. "idle",
				run = brute .. "walk",
				attack = brute .. "attack",
				spawn = brute .. "spawn",
				death = brute .. "death",
			},
			moments = {
				attack = { lasts = 1.63, hits = 0.83 },
				spawn = { lasts = 1.93 },
			},
			radius = 0.6,
			weight = 6,
			health = 180,
			speed = 1.5,
			feet = 1.4,
			damage = 25,
			reach = 1.9,
			attack_pause = 0.8,
		},
	},

	waves = {
		first = 3, -- Enemies in the first one
		more = 2, -- So many more in each one after it
		most = 14, -- At the same time
		pause = 2.5, -- Seconds
		heal = 20, -- What the player gets back
	},
}

-- The stems of a track play together. A state says how loud each of them is, with a number or the name of a parameter.
local one = { everything = { base = 1 }, quiet = { base = 0.5 }, danger = { base = 1 } }
local two = { everything = { base = 1, drums = 1 }, quiet = { base = 0.5 }, danger = { base = 1, drums = "danger" } }

return {
	-- Somebody plays these two freely, so they have no bpm.
	calm = { volume = 0.6, states = one, stems = { base = "music/calm_base.ogg" } },
	island = { volume = 0.85, states = one, stems = { base = "music/island_base.ogg" } },
	cave = { volume = 0.6, bpm = 110, beats = 4, states = one, stems = { base = "music/cave_base.ogg" } },
	chase = { volume = 0.5, bpm = 125, beats = 4, states = two, stems = { base = "music/chase_base.ogg", drums = "music/chase_drums.ogg" } },
	-- A waltz for the dead. In the state `danger` nobody hears it before they dance.
	night = {
		volume = 0.43, bpm = 120, beats = 3, stems = { base = "music/night_base.ogg" },
		states = { everything = { base = 1 }, quiet = { base = 0.5 }, danger = { base = "danger" } },
	},
}

return {
	master = { limiter_db = -1 },
	steps = { parent = "sfx", voices = 4, gain_db = -8 },
	combat = { parent = "sfx", voices = 12 },
	snapshots = {
		-- While the menu is open, and with the switch in the room
		muffled = { music = { lowpass_hz = 700, gain_db = -4 }, sfx = { lowpass_hz = 700, gain_db = -4 } },
	},
}

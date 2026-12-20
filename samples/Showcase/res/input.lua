return {
	showcase = {
		move = { axis2 = "w a s d, pad:lstick", deadzone = 0.2 },
		dash = "space, pad:a",
		use = "e, pad:x",
		panel = "h, pad:y",
		pull = "mouse_left", dig = "mouse_right", flat = "left_shift", -- Land
		photo = "p, pad:rb",
		menu = "escape, pad:start",
		scene_1 = "1", scene_2 = "2", scene_3 = "3", scene_4 = "4", scene_5 = "5", scene_6 = "6", scene_7 = "7", scene_8 = "8",
	},
	-- Somebody flies the camera.
	photo = {
		move = { axis2 = "w a s d, pad:lstick", deadzone = 0.2 },
		up = { axis = "q e, pad:lt pad:rt" },
		look = { axis2 = "mouse" },
		turn = { axis2 = "pad:rstick", deadzone = 0.2 },
		grab = "mouse_right",
		zoom = { axis = "wheel" },
		fast = "left_shift, pad:lb",
		freeze = "space, pad:y",
		back = "escape, p, pad:b, pad:start",
	},
}

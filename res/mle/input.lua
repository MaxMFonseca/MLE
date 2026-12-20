-- The keys of the engine. The input.lua of a game can replace single ones: return { ui = { accept = "enter, space, pad:a" } }
--
-- Letters, digits and signs are places: "w a s d" are the same four keys on every keyboard, with the names they have in the USA. All others go by the layout of
-- the player: "escape" is Caps Lock for somebody who has swapped the two.

return {
	-- For menus. While one is open, the game gets no keys.
	ui = {
		up = { "up, pad:up, pad:lstick_up", repeats = true },
		down = { "down, pad:down, pad:lstick_down", repeats = true },
		left = { "left, pad:left, pad:lstick_left", repeats = true },
		right = { "right, pad:right, pad:lstick_right", repeats = true },
		page_up = { "page_up", repeats = true },
		page_down = { "page_down", repeats = true },
		accept = "enter, kp_enter, pad:a",
		back = "escape, pad:b",
		alt = "application, pad:x", -- Like a click with the right button
		next_tab = "tab, pad:rb",
		previous_tab = "shift+tab, pad:lb",
		scroll = { axis2 = "pad:rstick" },
		zoom = { axis = "minus equals, pad:lt pad:rt" },
	},

	-- These work everywhere, and go before everything else.
	engine = {
		terminal = "ctrl+m",
		performance = "f3",
	},
}

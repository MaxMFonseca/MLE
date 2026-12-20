-- What everything looks like. Components read it while they run, so a change is on the screen at once
return {
	font = "mle/fonts/Inter-Regular.ttf",
	more_fonts = {},             -- have the letters that a font does not have
	accent = "cyan500",
	quiet = "slate400",

	panel = { background = "slate900/92", border = 2, border_color = "slate500", radius = 8, padding = 20, gap = 12 },
	button = {
		background = "slate800", border = 2, border_color = "slate600", radius = 6, padding = { x = 22, y = 10 }, align = "center", font_size = 22,
		hover = { background = "slate600", border_color = "slate300" }, pressed = { y = 2 }, transition = 0.1,
	},
	row = { radius = 4, hover = { background = "slate600/80" } },
	value = { width = 320, height = 36, padding = { x = 14 }, align = "center", radius = 4, background = "slate800", border_color = "cyan500" },

	-- What C++ draws itself
	ring = "amber400",           -- around what is chosen with keys and has no `hover`
	scroll_bar = "slate400/60",
	caret = "white",
	selection = "cyan700",
	disabled = 0.4,              -- opacity
}

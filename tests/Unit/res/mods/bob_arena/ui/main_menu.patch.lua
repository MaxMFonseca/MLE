local main_menu = require("ui/main_menu")

ui.patch(main_menu, "play", function(play, buttons, place)
	table.insert(buttons, place + 1, table.merged(play, { name = "arena", text = "Arena", on_click = function() ui.open("ui/bob_arena") end }))
end)

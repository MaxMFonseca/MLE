local character_frame = require("ui/game/character_frame")
local kills = ui.component(function() return { name = "kills", text = ("%d kills"):format(live.statistics.kills), font_size = 18 } end)

ui.patch(character_frame, "bars", function(bars) table.insert(bars, kills{}) end)

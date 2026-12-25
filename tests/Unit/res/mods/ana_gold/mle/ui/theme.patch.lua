local theme = require("mle/ui/theme")

theme.panel = table.merged(theme.panel, { radius = 0 })
theme.button = table.merged(theme.button, { radius = 0, border = 4, hover = { background = "amber900", border_color = "amber400" } })

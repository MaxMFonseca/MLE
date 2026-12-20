
live.health = { value = 87, max = 120, overheal = 12, regen = 2.5, hits = 3 }
live.shield = { value = 40, max = 50, regen = 1.2, wait = 2 }
live.xp = { value = 340, max = 900, level = 7 }
live.skills = {
	{ id = "dash", name = "Dash", description = "A short jump.", icon = "icons/dash.png", seconds = 4, waits = 3.2 / 5, charges = 1, max_charges = 2, action = "game.dash" },
	{ id = "q", name = "Fireball", description = "Throws a ball.", icon = "icons/skills/fireball.png", seconds = 7, waits = 6.8 / 8, charges = 0, max_charges = 1, action = "game.skill_1" },
	{ id = "e", name = "Volley", description = "Many arrows.", icon = "icons/skills/volley.png", seconds = 0, waits = 0, charges = 1, max_charges = 1, action = "game.skill_2" },
}
live.messages = { { id = 1, text = "Picked up <amber400>120 gold</>" }, { id = 2, text = "Level 7" }, { id = 3, text = "New relic" } }
live.boss = { name = "The Old Oak", health = 6400, max = 9000, hits = 0 }
live.prompt = { pos = { 2, 1, 1 }, text = "chest.open" }
live.statistics = { kills = 1204 }

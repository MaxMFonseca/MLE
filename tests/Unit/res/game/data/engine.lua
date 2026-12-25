-- The parts of the window and the input that the settings page needs, and functions of a game that do nothing
local real = cvars
local infos = {
	["window.size"] = { type = "text", choices = { "1280 x 720", "1920 x 1080" } },
	["window.mode"] = { type = "enum", choices = { "windowed", "borderless", "exclusive" } },
	["gfx.vsync"] = { type = "bool" },
	["audio.volume.master"] = { type = "number", min = 0, max = 1, step = 0.05 },
	["audio.volume.music"] = { type = "number", min = 0, max = 1, step = 0.05 },
	["audio.volume.sfx"] = { type = "number", min = 0, max = 1, step = 0.05 },
	["input.game.dash"] = { type = "binding" },
	["input.game.skill_1"] = { type = "binding" },
	["input.game.skill_2"] = { type = "binding" },
}
local values = {
	["window.size"] = "1920 x 1080", ["window.mode"] = "borderless", ["gfx.vsync"] = true,
	["audio.volume.master"] = 0.8, ["audio.volume.music"] = 0.5, ["audio.volume.sfx"] = 1,
	["input.game.dash"] = "space", ["input.game.skill_1"] = "q", ["input.game.skill_2"] = "e",
}
cvars = setmetatable({
	info = function(name) return infos[name] or real.info(name) end,
	reset = function() end,
}, {
	__index = function(_, name) if values[name] ~= nil then return values[name] end return real[name] end,
	__newindex = function(_, name, value) if values[name] ~= nil then values[name] = value else real[name] = value end end,
})

local function nothing() end
C = {
	version = "1.4",
	stop = nothing,
	input = { capture = nothing, rebind = nothing, conflicts = function() return {} end },
	window = { try = nothing, keep_size = nothing, undo_size = nothing },
}
for _, name in ipairs({ "accept", "refuse", "close", "play_game", "show_achievements", "model_preview", "show_credits", "select_skill", "buy_skill_node", "refund_skill_node", "empty_socket", "fill_socket", "craft" }) do
	G[name] = nothing
end

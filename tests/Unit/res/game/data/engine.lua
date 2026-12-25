-- Functions of a game that do nothing
for _, name in ipairs({ "accept", "refuse", "close", "play_game", "show_achievements", "model_preview", "show_credits", "select_skill", "buy_skill_node", "refund_skill_node", "empty_socket", "fill_socket", "craft" }) do
	G[name] = function() end
end

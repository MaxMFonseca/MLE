
local nodes = {}
for i = 0, 299 do
	local next = {}
	if i % 20 < 19 then next[1] = "n" .. (i + 1) end
	if i < 280 and i % 3 == 0 then next[#next + 1] = "n" .. (i + 20) end
	nodes[i + 1] = { id = "n" .. i, x = i % 20 + (i % 5) * 0.2, y = math.floor(i / 20) * 1.1 + (i % 7) * 0.1, level = i % 4, max = 3, start = i == 0, available = i % 2 == 0, icon = "icons/skills/arc.png", name = "Node " .. i, description = "More damage.", next = next }
end
local by_id, links = {}, {}
for _, node in ipairs(nodes) do by_id[node.id] = node end
for _, node in ipairs(nodes) do for _, id in ipairs(node.next) do local to = by_id[id]; links[#links + 1] = { x1 = node.x, y1 = node.y, x2 = to.x, y2 = to.y, open = to.level > 0 } end end
live.skill_tree = { background = false, points = 4, nodes = nodes, links = links }

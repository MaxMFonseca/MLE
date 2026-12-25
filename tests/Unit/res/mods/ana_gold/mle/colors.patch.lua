local colors = require("mle/colors")

for _, shade in ipairs({ 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 950 }) do
	colors["slate" .. shade], colors["cyan" .. shade] = colors["stone" .. shade], colors["amber" .. shade]
end

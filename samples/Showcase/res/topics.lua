-- The pages of the panel. `lines` are CVars of src/Params.h or of the engine: ui/line.lua makes a slider, a switch or a list of each.
-- With `title` a group of lines begins, and its text is group.<title>.
-- With `colors` it is a name of mle/colors.lua, and with `images` one of the images that a picture is made of.
-- `acts` are buttons for G.act(). The texts are in languages/en.lua. `everywhere`: each scene has this page, and the others are in the files of the scenes.
return {
	{
		id = "sun", everywhere = true,
		lines = {
			{ title = "sky", item = "show.sun.hour", unit = " h" }, { item = "show.sun.speed", unit = " h/s" }, { item = "show.sun.turn", unit = "°" },
			"show.sun.power", "show.sun.sky", "show.sun.moon", { title = "lamps", item = "show.sun.lamps" }, "show.sun.lamp_power",
			{ item = "show.sun.lamp_reach", unit = " m" }, { title = "quality", item = "gfx.indirect_light" }, "gfx.shadow_size",
		},
	},
	{
		id = "fires",
		lines = { { title = "fire", item = "show.fires.power" }, "show.fires.flicker", "show.fires.shadows", { title = "quality", item = "gfx.lamp_shadows" }, "gfx.lamp_shadow_size", "gfx.indirect_light" },
		acts = { "light", "dark" },
	},
	{ id = "feast", lines = {}, acts = { "toast" } },
	{
		id = "dead",
		lines = { "show.dead.number", "show.dead.lanterns", "show.dead.power", "show.dead.speed" },
		acts = { "bell" },
	},
	{
		id = "night",
		lines = {
			{ title = "wisps", item = "show.night.wisps" }, "show.night.wisp_power", "show.night.wisp_speed", "show.night.wisp_shadows", { colors = "show.night.wisp_color" },
			{ title = "storm", item = "show.night.lightning" },
		},
		acts = { "flash" },
	},
	{
		id = "land",
		lines = {
			{ title = "brush", item = "show.land.brush", unit = " m" }, { item = "show.land.strength", unit = " m/s" }, { title = "island", item = "show.land.trees" }, "show.land.waves", "show.land.foam",
			{ colors = "show.land.sea" },
		},
		acts = { "restore" },
	},
	{
		id = "village",
		lines = {
			{ title = "life", item = "show.village.people" }, "show.village.boats", "show.village.gulls", "show.village.wind", { title = "light", item = "show.village.windows" }, "show.village.beam",
			{ item = "show.village.beam_speed", unit = "°/s" },
		},
		acts = { "dusk", "dawn" },
	},
	{
		id = "crystals",
		lines = {
			{ title = "crystals", item = "show.cave.color" }, "show.cave.size", "show.cave.power", "show.cave.glimmer", "show.cave.flies", { title = "lake", item = "show.cave.water" },
			{ colors = "show.cave.water_color" }, "show.cave.mirror", { title = "quality", item = "gfx.indirect_light" },
		},
		acts = { "heart" },
	},
	{
		id = "swarm",
		lines = { { title = "fight", item = "show.swarm.foes" }, "show.swarm.pace", "show.swarm.safe", { title = "light", item = "show.swarm.light" }, "show.swarm.shadows", { title = "quality", item = "gfx.particles" }, "gfx.lamp_shadows" },
		acts = { "again" },
	},
	{
		id = "fog", everywhere = true,
		lines = {
			{ title = "mist", item = "show.fog.density" }, { item = "show.fog.height", unit = " m" }, { item = "show.fog.fade", unit = " m" }, "show.fog.patches",
			{ item = "show.fog.wind", unit = " m/s" }, { title = "haze", item = "show.fog.haze", unit = "" },
			{ item = "show.fog.clear", unit = " m" }, { item = "show.fog.edge", unit = " m" }, { title = "tone", colors = "show.fog.color" }, "gfx.fog_light",
		},
	},
	{
		id = "picture", everywhere = true,
		lines = {
			{ title = "color", item = "show.picture.exposure" }, "show.picture.temperature", "show.picture.contrast", "show.picture.saturation", { colors = "show.picture.shadows" },
			{ colors = "show.picture.lights" }, { title = "glow", item = "show.picture.bloom" }, "show.picture.bloom_size", "show.picture.vignette",
			{ title = "lines", item = "show.picture.outline", unit = " px" }, { colors = "show.picture.outline_color" }, "show.picture.hidden",
			{ title = "sharpness", item = "show.picture.blur", unit = " px" }, "gfx.antialiasing", "gfx.taa", "gfx.steady_edges", "gfx.scale", { title = "inside", images = "graph.show" },
		},
	},
	{
		id = "camera", everywhere = true,
		lines = {
			{ title = "view", item = "show.camera.pitch", unit = "°" }, { item = "show.camera.distance", unit = " m" }, { item = "show.camera.fov", unit = "°" },
			{ title = "motion", item = "show.camera.speed" }, { item = "show.camera.follow", unit = " s" }, { item = "show.camera.look_ahead", unit = " m" },
			{ title = "shake", item = "show.camera.shake_size", unit = " m" }, { item = "show.camera.shake_time", unit = " s" },
		},
		acts = { "shake", "push" },
	},
	{
		id = "sound", everywhere = true,
		acts = { "hit", "hits", "chime" },
		lines = {
			{ title = "music", item = "show.sound.track" }, "show.sound.state", "show.sound.danger", { item = "show.sound.crossfade", unit = " s" }, "show.sound.bar",
			"show.sound.muffled", { title = "hum", item = "show.sound.hum" }, { item = "show.sound.way", unit = " m" }, "show.sound.speed", "show.sound.pitch",
			"show.sound.gain", { title = "volume", item = "audio.volume.master" }, "audio.volume.music", "audio.volume.sfx",
		},
	},
	{ id = "ui", everywhere = true, lines = { "ui.scale", "ui.language" } },
}

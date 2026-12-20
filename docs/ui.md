# Menus and HUDs

You write UI in Lua. The examples on this page all work once your game provides the data they show. A name like `ui/gold.lua` means `res/ui/gold.lua`.

## Your first screen

A screen is a function that returns a table. The table describes what the screen looks like right now.

~~~lua
-- ui/gold.lua
return ui.component(function()
	local self = ui.state{ open = false }
	return {
		at = "top_left", x = 16, y = 16, padding = 12, gap = 8, radius = 6, background = "slate900/90",
		{
			name = "gold", text = "<amber400>" .. live.gold .. "</> gold", color = "slate300", hover = { color = "white" },
			on_click = function() self.open = not self.open end,
		},
		self.open and { name = "where", text = "Found in " .. live.map, font_size = 16 },
	}
end)
~~~

~~~cpp
UI::i().set("gold", gold);        // In your layer's update(). Cheap if nothing changed
UI::i().set("map", map.name);
gold_ = UI::i().open("ui/gold");  // Once. Stays open for as long as you keep gold_, a ui::ScreenHnd
~~~

- `live` holds the data your game sends to the UI.
- `ui.state` holds what only this screen needs to know, like whether something is open.
- When either changes, the function runs again and the screen updates. You never change elements yourself.
- Anything with an `on_click` works with the mouse, and in menus also with keyboard and gamepad.

Save the file while the game runs and the screen updates, without losing its state. If you made a mistake, the log shows the file and line, and the last working version stays on screen.

## Elements

An element is a table. Named keys describe it, and the rest are its children:

~~~text
{ width = 200, background = "slate900", { text = "a child" }, { text = "another one" } }
~~~

The [list of all keys](#all-keys) is at the end. These rules apply to all of them:

- **`false` means "not set".** That lets you write `key = condition and value`, or `self.open and { ... }` for a child.
- **Lengths** are in units. On a 1920 x 1080 screen one unit is one pixel, on larger screens it is more. Small windows and a large UI scale leave you **1280 x 720 units, so make every screen fit into that**.
- **Sizes** (`width`, `height`) are a length, `"50%"` of the parent, `"rest"` for the space that is left, or `"fit"` for the size of the content.
- **Colors** are `"slate700"`, `"slate700/50"` for half transparent, `"#1E293B"` or `"#1E293BCC"`. The names are in `mle/colors.lua`. Add your own in `mle/colors.patch.lua`: `require("mle/colors").gold = Color("#FFC83C")`.
- **Sides** are one number for all four, or any of `{ x =, y =, left =, top =, right =, bottom = }`.
- **Times** are in seconds.

## Layout

Children are placed in a column. Use `dir = "row"` for a row and `columns` for a grid.

~~~lua
-- ui/quest.lua
return ui.component(function()
	local quest = live.quest
	return {
		at = "top_right", x = -16, y = 16, width = 420, padding = 16, gap = 10, background = "slate900/90", radius = 8,
		{ dir = "row", width = "rest", gap = 12,
			{ image = "icons/quest.png", width = 48, height = 48 },
			{ name = "title", width = "rest", text = quest.title, font_size = 26, bold = true }, -- wraps when it is long
			{ text = quest.gold, color = "amber400" },
		},
		{ width = "rest", height = 10, radius = 5, background = "slate700",
			{ at = "fill", background = "green500", filled = quest.done },
		},
		quest.is_new and { at = "top_right", x = 10, y = -10, padding = { x = 8, y = 2 }, radius = 10, background = "red600", text = "!" },
	}
end)
~~~

`at` takes an element out of the row and places it on its parent. Nothing else moves.

| `at` | Position |
|---|---|
| `"top_left"`, `"top"`, `"top_right"`, `"left"`, `"center"`, `"right"`, `"bottom_left"`, `"bottom"`, `"bottom_right"` | On this corner, edge or center of the parent |
| `"fill"` | Covers the parent, inside its border |
| `"above"`, `"below"`, `"left_of"`, `"right_of"` | Next to the parent |
| `{ "50%", 40 }` | Centered on this point |
| `"cursor"` | Next to the mouse, or next to the selection with a gamepad |
| `{ x, y, z }` | Above this point in the world |

Use `x` and `y` to move it from there. Without `at`, a `modal` is centered and other screens start in the top left corner.

**If something doesn't fit**, text wraps, and `"fit"` elements and scroll areas shrink. Then text gets smaller, down to 75%. What still doesn't fit sticks out, and a [test](#tests) can find it.

Translations can be more than twice as long as the original, so don't give text a fixed `width`.

## Data

The engine remembers what your function has read and runs it again when that changes:

| You read | It runs again when |
|---|---|
| `live.health` | C++ or a script sets a new value |
| `self.open` from `ui.state` | It is set to a new value |
| `cvars["ui.scale"]` | The setting changes |
| `o.item`, an option | The parent passes a new value |
| `G.xyz()` or `C.xyz()` | Any input handler has run |
| `tr()` or a table from a module | The language or the file changes |
| Anything else | **Never. Put everything you show into `live`** |

~~~cpp
UI::i().set("gold", gold);  // Number, bool, text, enum, vector, or a std::vector of these. An empty std::optional becomes false
UI::i().set("health", [&](lua::TableWriter& w) {  // live.health.value
    w.put("value", as<i32>(std::ceil(health.current)));  // Rounded, so the UI only runs when the number on screen changes
    w.put("max", as<i32>(health.max));
});
UI::i().set("relics", relics, [](lua::TableWriter& w, const Relic& relic) {  // A list: live.relics[1].name
    w.put("id", relic.id);  // Keeps track of a row when the list changes
    w.put("name", relic.name);
    w.put("icon", relic.icon);
});
~~~

- Set everything a screen reads before you open it. Use `false` for "nothing".
- Scripts can write too: `live.map = "cave"`. Each name should only be written by one side.
- State disappears with its element. If it should survive, put it in `live`.
- The command `ui.live` prints everything in `live`.

### Calling your game

`G` has the functions of your game, and `C` those of the engine. Add yours in the `start()` of your layer:

~~~cpp
#include "mle/lua/Sol.h"

Client::i().getGameLayerTable().set_function("play", [this] { play(); });
~~~

Now a button can use it: `on_click = G.play`.

## Components

A component is a function with options that you use like an element:

~~~lua
-- ui/bar.lua
-- bar{ value = 87, max = 120, color = "green500", hits = 3 }
return ui.component({ value = ui.needed, max = ui.needed, color = ui.needed, hits = false }, function(o)
	return {
		width = "rest", height = 34, radius = 5, background = "slate900/80", border = 2, border_color = "slate400",
		flash = o.hits and { on = o.hits, border_color = "red100", time = 0.3 },
		{ at = "fill", background = o.color, filled = o.value / o.max, transition = 0.1 },
		{ name = "number", at = "center", text = o.value .. " / " .. o.max },
	}
end)
~~~

~~~lua
-- ui/life.lua
local bar = require("ui/bar")

return ui.component(function()
	return {
		at = "bottom_left", x = 16, y = -16, width = 460, gap = 4,
		bar{ name = "health", color = "green500", value = live.health.value, max = live.health.max, hits = live.hits },
		bar{ name = "shield", color = "blue500", value = 40, max = 50, height = 24, tooltip = "Comes back after 3 seconds without a hit" },
	}
end)
~~~

- The first table lists the options and their defaults. `ui.needed` marks a required option.
- All other keys go to the element that is returned. That's why `height` and `tooltip` work above, although `bar.lua` doesn't mention them.
- Children are passed as `o[1]`, `o[2]` and so on. Put `ui.each(o)` where they should appear, see [Lists](#lists).
- A component only runs again when its options or the data it reads change. That makes it a good fit for list rows and for values that change often.

### Lists

`ui.each(list, fn)` creates an element for each item. Rows are matched by the `id` of their item, so they keep their state when the list is sorted.

~~~lua
-- ui/bag.lua
local row = ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ open = false }
	return {
		width = "rest", padding = 10, gap = 6, radius = 4, hover = { background = "slate600/80" }, glide = 0.2,
		enter = { opacity = 0, time = 0.2 }, exit = { opacity = 0, x = 80, time = 0.2 },
		on_click = function() self.open = not self.open end,
		{ name = "name", text = o.item.name, bold = true },
		self.open and { name = "details", text = o.item.details, font_size = 17, color = "slate300" },
	}
end)

return ui.component(function()
	return {
		modal = "black/60", width = 500, height = 600, padding = 20, gap = 12, background = "slate900", radius = 8, on_back = ui.close,
		{ text = "Bag", font_size = 32, bold = true },
		live.bag[1] and { name = "rows", width = "rest", height = "rest", scroll = "y", gap = 4, ui.each(live.bag, row) }
			or { name = "empty", text = "Nothing in here.", color = "slate400" },
	}
end)
~~~

Rows can slide in, move up and fade out:

~~~lua
-- ui/message.lua
return ui.component(function()
	return {
		at = "top", y = 80, gap = 6, align = "top",
		ui.each(live.messages, function(m)
			return {
				name = m.id, text = m.text, padding = { x = 14, y = 8 }, radius = 5, background = "slate900/85",
				enter = { opacity = 0, y = -20, time = 0.2 }, -- slides in from above
				exit = { opacity = 0, time = 0.5 },           -- fades out when it leaves the list
				glide = 0.2,                                  -- moves up when there is room above
				loop = m.important and { background = "red700/85", time = 0.4 },
			}
		end),
	}
end)
~~~

### Theme

`mle/ui/theme.lua` has the shared colors and styles. Change them in your own `mle/ui/theme.patch.lua`. Read the theme inside the component, so changes show up right away.

### Ready-made components

| File | How to use it |
|---|---|
| `mle/ui/button` | `button{ text = "Play", on_click = G.play }`. Add `selected = true` to highlight it |
| `mle/ui/tabs` | `tabs{ list = { "a", "b" }, value = self.tab, on_change = function(tab) self.tab = tab end }`. `text_of(value)` sets the labels |
| `mle/ui/setting` | A row that edits a value: `setting{ text = "Speed", value = 0.5, min = 0, max = 1, step = 0.05, on_change = fn }`. Use a bool for a switch, or `list` for a dropdown |
| `mle/ui/cvar` | The same row for a setting (a "cvar") of the engine or your game: `cvar{ item = "audio.volume.music" }`. Also works for key bindings, like `"input.game.dash"`, but not for an `axis` or `axis2` |
| `mle/ui/choices` | The dropdown list |
| `mle/ui/question` | `question{ text = "Really?", on_yes = fn, on_no = fn }` |
| `mle/ui/tooltip` | `tooltip{ title = "Dash", text = "Jumps forward." }`, for a `tooltip` that is a function |
| `mle/ui/settings` | A complete settings page: `settings{ on_close = fn }`. Its content comes from `ui/settings_pages.lua` |

~~~lua
-- ui/settings_pages.lua
return {
	{ id = "video", "window.size", "window.mode", "ui.scale", "ui.language" }, -- titled with the text "settings.video"
	{ id = "controls", "input.game.dash", "input.game.use" },
}
~~~

A pause menu with settings and a question:

~~~lua
-- ui/pause.lua
local button, question = require("mle/ui/button"), require("mle/ui/question")
local settings, theme = require("mle/ui/settings"), require("mle/ui/theme")

return ui.component(function()
	local self = ui.state{ over = false } -- what is open on top: "settings", "leave" or nothing
	local function back() self.over = false end
	return {
		style = theme.panel, modal = "black/50", on_back = ui.close, enter = { opacity = 0, y = 20 },
		button{ name = "go on", width = "rest", text = tr("pause.go_on"), on_click = ui.close },
		button{ name = "settings", width = "rest", text = tr("menu.settings"), on_click = function() self.over = "settings" end },
		button{ name = "leave", width = "rest", text = tr("pause.leave"), on_click = function() self.over = "leave" end },
		self.over == "settings" and settings{ on_close = back },
		self.over == "leave" and question{ text = tr("pause.really"), on_yes = G.leave, on_no = back },
	}
end)
~~~

From a script, `ui.open("ui/pause")` opens a screen and `ui.close("ui/pause")` closes it. `ui.close()` closes the current one.

After a change to the window, the settings page asks the player to confirm within 15 seconds and goes back otherwise. If you build your own page for `window.*` settings, show that question too: `live.window_trial.seconds` counts down, and `C.window.keep_size()` confirms.

## Mouse, keyboard and gamepad

**While a `modal` is open, the game gets no actions.** It keeps running though, unless a [layer](guide.md#layers) pauses it. Without a `modal`, a HUD only takes clicks on elements that have a click, slide, drag or text handler. If a HUD panel should block clicks to the game, give it an empty `on_click`.

**Keyboard and gamepad only work inside a `modal`.** You can change the keys for these actions in your `input.lua`, like `ui = { accept = "enter, space, pad:a" }`:

| Action | What it does |
|---|---|
| `ui.up`, `ui.down`, `ui.left`, `ui.right` | Move the selection |
| `ui.accept`, `ui.alt` | Click and right click. Accept also picks up a `drag` and starts editing a `field` |
| `ui.back` | Calls `on_back`. Without one, gamepad players can't leave the screen |
| `ui.page_up`, `ui.page_down`, `ui.scroll`, `ui.zoom` | Scroll and zoom |
| `ui.next_tab`, `ui.previous_tab` | Free for you to use in `on_action` |

`on_action` also takes actions of your game. `on_action = { ["game.inventory"] = ui.close }` closes a screen with the key that opened it.

If the game opens a menu by itself, it ignores input for the first 0.3 seconds, so players don't pick something by accident. That's useful for a screen like this one, which offers a choice of skills:

~~~lua
-- ui/skill_choice.lua
return ui.component(function()
	return {
		modal = "slate900/70", width = "100%", dir = "row", align = "center", gap = 24, padding = { x = 24 },
		ui.each(live.choice, function(skill, i)
			return {
				name = "option " .. i, width = "rest", max_width = 420, height = "rest", padding = 24, gap = 12, align = "top",
				background = "slate800/92", border = 2, border_color = "slate400", radius = 7,
				hover = { background = "slate600/94", border_color = "slate100" }, transition = 0.1,
				enter = { opacity = 0, y = 40, time = 0.15 + i * 0.05 },
				on_click = function() G.select_skill(i) end,
				{ image = skill.icon, width = 96, height = 96 },
				{ name = "name", text = skill.name, font_size = 26, bold = true, align = "center" },
				{ text = skill.description, font_size = 18, color = "slate200", align = "center" },
			}
		end),
	}
end)
~~~

### Drag and drop

While the player drags something, `live.drag` has the fields `item` (what is dragged), `over` (the place under the cursor, or false) and `ok` (whether it fits). Otherwise it is false.

~~~lua
-- ui/hotbar.lua
return ui.component(function()
	local drag = live.drag
	return {
		modal = true, dir = "row", gap = 8, padding = 12, background = "slate900/90", radius = 8, on_back = ui.close,
		accepts = function(skill, slot) return not slot.locked end,
		on_drop = function(skill, slot) G.move_skill(skill.id, slot.id) end,
		ui.each(live.slots, function(slot)
			local over = drag and drag.over == slot
			return {
				name = "slot " .. slot.id, width = 76, height = 76, radius = 6, background = "slate800", drop = slot,
				border = 2, border_color = over and (drag.ok and "green500" or "red500") or "slate500",
				slot.skill and { name = "skill", at = "fill", image = slot.skill.icon, drag = slot.skill, tooltip = slot.skill.name },
			}
		end),
	}
end)
~~~

With a gamepad, accept picks up and drops, and back cancels. That's why an element can't have both `drag` and `on_click`. Use `on_right_click` for a second action.

### Text fields

~~~lua
-- ui/player_name.lua
local button, theme = require("mle/ui/button"), require("mle/ui/theme")

return ui.component(function()
	local self = ui.state{ name = "" }
	return {
		style = theme.panel, modal = "black/60", on_back = ui.close,
		{
			name = "field", field = self.name, first = true, width = 400, padding = 10, background = "slate800", border = 1, border_color = "slate500", radius = 4,
			on_change = function(text) if #text <= 20 then self.name = text end end,
			on_action = { ["ui.accept"] = function() G.set_name(self.name) end },
			self.name == "" and { at = "left", x = 10, text = "Your name ...", color = "slate500" },
		},
		button{ name = "ok", text = "OK", disabled = self.name == "", on_click = function() G.set_name(self.name) end },
	}
end)
~~~

The field always shows the value you give it. To reject an edit, don't store it, like the length limit above. If C++ stores the text, call `UI::i().set()` right in the handler, or fast typing can lose letters.

Set `max_lines` above 1 for several lines. Ctrl + Enter then finishes editing.

## UI in the world

Give an element `at = { x, y, z }` to pin it to a place in the world. It keeps its size at any distance and can't be clicked. This is good for hints and a few names.

For things that move all the time or come in large numbers, draw from C++:

~~~cpp
void Game::draw(FramePacket& packet) {
    auto& painter = UI::i().painter();
    for (const Monster& monster : monsters_) {
        painter.at(monster.head, {0, -12}).bar({40, 5}, monster.health, {.color = red_});  // red_ = UI::i().color("red400")
        painter.at(monster.head, {0, -28}).text(monster.name, {.size = 18});
    }
}
~~~

`monster.head` is a `Moving<vec3f>`. Call its `move()` in every step, and the bar moves as smoothly as the monster. The painter draws below all screens.

### Views

`view = "map"` reserves a box for C++. `UI::i().view("map")` gives you its size, the mouse position inside it, dragging, the wheel and `view_data`. It returns nullptr while the box isn't visible. The engine doesn't draw anything into the box yet.

## Text

| Markup | Result |
|---|---|
| `<red400>...</>`, `<#FFAA00>`, `<red400/50>` | Colored text |
| `<b>...</>` | Bold |
| `<icons/gold.png>` | An inline icon |
| `<key:game.dash>` | The key or button for this action, on the device the player is using |
| `<<` | A literal `<` |

Use `ui.plain(text)` for text that players typed, so markup in it is ignored.

### Translations

Use `tr("quest.kills", { n = 3 })` instead of writing text directly into a screen. Each language has its own file, and missing texts fall back to English. The engine loads `languages.lua` by itself, and players choose a language with the setting `ui.language`.

~~~lua
-- languages.lua
return require_all("languages")
~~~

~~~lua
-- languages/en.lua
Data.en["pause.go_on"] = "Go on"
Data.en["pause.leave"] = "Leave the game"
Data.en["pause.really"] = "Really leave?"
Data.en["menu.settings"] = "Settings"
Data.en["input.game.dash"] = "Dash" -- shown on the settings page
Data.en["input.game.use"] = "Use"
Data.en["quest.kills"] = "Kill {n} more"
Data.en["quest.items"] = function(v) return v.n == 1 and "1 item" or v.n .. " items" end -- a function, for plurals
~~~

~~~lua
-- languages/de.lua
Data.de["ui.language.de"] = "Deutsch" -- its name in the language list
Data.de["pause.go_on"] = "Weiter"
Data.de["quest.kills"] = "Noch {n} besiegen"
~~~

The engine's own texts come in English and Brazilian Portuguese. For other languages, translate the ones in `res/mle/languages/en.lua` too.

### Dialogue

`typed = 30` shows 30 letters per second. Here a click shows the rest of the line, and the next click continues:

~~~lua
-- ui/dialogue.lua
return ui.component({ text = ui.needed, on_next = ui.needed }, function(o)
	local self = ui.state{ all = false }
	return {
		modal = true, at = "bottom", y = -60, width = 900, padding = 24, gap = 10, background = "slate900/92", radius = 8,
		on_click = function() if self.all then o.on_next() else self.all = true end end,
		{ name = "line", width = "rest", text = o.text, font_size = 24, typed = not self.all and 30, on_typed = function() self.all = true end },
		{ width = "rest", align = "right", text = "<key:ui.accept>", opacity = self.all and 1 or 0, loop = { x = 4, time = 0.5 } },
	}
end)
~~~

Pass the options when you open it: `ui.open("ui/dialogue", { text = tr("smith.hello"), on_next = G.next_line })`.

## Mods

A mod can change any screen, as long as the element it wants to change has a `name`:

~~~lua
-- ui/pause.patch.lua
local button = require("mle/ui/button")

ui.patch(require("ui/pause"), "leave", function(leave, menu, place)
	leave.text = "Give up"
	table.insert(menu, place, button{ name = "arena", width = "rest", text = "Arena", on_click = function() ui.open("ui/arena") end })
end)
~~~

- `ui.patch(component, name, fn)` runs `fn` with the element, its parent and its position in the parent. Leave out the name to get the whole screen.
- `mle/colors.patch.lua` and `mle/ui/theme.patch.lua` change the look of everything.
- A file with the same name replaces the original. It must accept the same options.

## Tests

You can test a screen without a window or graphics card. To test a whole game, see the [guide](guide.md#testing-a-game).

~~~cpp
#include "mle/ui/TestUI.h"

TEST(SkillChoice, AClickSelectsTheSecondOne) {
    TestUI test;
    int selected = 0;
    test.function("select_skill", [&](int i) { selected = i; });  // G.select_skill
    UI::i().set("choice", skills, [](lua::TableWriter& w, const Skill& skill) { ... });
    test.open("ui/skill_choice");
    EXPECT_EQ(test.text("option 2/name"), "Fireball");
    test.click("option 2");
    EXPECT_EQ(selected, 2);
    EXPECT_EQ(test.messages(), std::vector<std::string>{});
    EXPECT_EQ(test.misfitsEverywhere(), std::vector<std::string>{});
}
~~~

`misfitsEverywhere()` tries the open screen in different window sizes, UI scales and languages, and lists everything that is cut off or sticks out. Add it to the test of every screen.

## All keys

### Content

| Key | Value (default) | What it does |
|---|---|---|
| `name` | text | Identifies the element for state, tests and mods. In a list, the `id` of the item is used by default |
| `style` | table | Shared keys, like `style = theme.button`. The element's own keys win. Can't contain a name, functions or children |
| `text` | text or number | Text, with optional [markup](#text) |
| `image` | file | An image that fills the element |
| `image_fit` | `"stretch"` | `"contain"` shows the whole image, `"cover"` fills the element and crops the rest. Both keep the aspect ratio |
| `crop` | `{ x, y, w, h }` | Shows only this part of the image, in pixels |
| `flip` | `"x"`, `"y"`, `"xy"`, `""` | Mirrors the image |
| `slice` | number or sides | Nine-slice: the size of the borders in image pixels |
| `line` | 4 or 8 numbers | A line `{ x1, y1, x2, y2 }`, or a curve through four control points. Uses `color` |
| `thickness` | length (1) | Thickness of the line |
| `view`, `view_data` | name, anything | A [box for C++](#views), and data for it |
| `field` | text | An editable [text field](#text-fields) |

### Size and position

| Key | Value (default) | What it does |
|---|---|---|
| `at` | word or position | Places the element on its parent instead of in the row, see [Layout](#layout) |
| `cell` | `{ column, row, columns, rows }` | Position in a parent grid. The last two are optional |
| `width`, `height` | size (`"fit"`) | |
| `min_width`, `max_width`, `min_height`, `max_height` | length | |
| `aspect` | number | Width divided by height |
| `dir` | `"column"` or `"row"` (`"column"`) | Direction of the children |
| `wrap` | true | A row continues on the next line when it is full |
| `columns` | count | Turns the element into a grid |
| `gap` | length (0) | Space between children, and between lines |
| `align` | one of the nine positions from `"top_left"` to `"bottom_right"` | Where children and text go when there is space left (`"left"` in a row, otherwise `"top_left"`) |
| `padding` | length or sides (0) | Space around the content |
| `scroll` | `"x"`, `"y"`, `"free"` | Makes the content scrollable. `"free"` can also be dragged |
| `scroll_reset` | any value | Scrolls back to the start when this value changes |
| `zoom` | `{ min, max }` | Lets the player zoom, together with `scroll = "free"` |
| `font`, `font_size`, `bold` | file, length (20), true | Also apply to everything inside |
| `max_lines` | count | Cuts longer text with "…". The tooltip shows all of it |

### Look

These keys never affect the layout. A table with some of them is called a look, and that is what you animate. Only `filled_from` can't change.

| Key | Value (default) | What it does |
|---|---|---|
| `background` | color | Or a gradient: `{ top =, bottom = }`, `{ left =, right = }`, or the four corners like `top_left` |
| `color` | color (white) | Color of text and lines. Also applies to everything inside |
| `tint` | color (white) | Multiplied with the image |
| `border`, `border_color` | length (0), color (white) | Drawn inside the element, takes no space |
| `radius` | length (0) | Rounded corners |
| `shadow` | length (0) | Width of the shadow |
| `outline`, `outline_color` | length (0), color (black) | Outline around letters, up to a sixth of their size |
| `opacity`, `scale` | 0 to 1, number (1) | Includes everything inside |
| `x`, `y` | length (0) | Moves the element without moving its neighbors |
| `filled`, `filled_from` | 0 to 1 (1), word (`"left"`) | How much of the background and image is drawn, for bars and cooldowns. Starts at `"left"`, `"right"`, `"top"`, `"bottom"` or `"clock"` |

### Animation

| Key | Value (default) | What it does |
|---|---|---|
| `hover`, `pressed` | look | Applied while the player points at it, or holds a button on it |
| `transition`, `glide` | time (0) | How long a change of the look takes, and a change of the position |
| `enter`, `exit` | look and `time` (0.2) | The look it starts with when it appears, and ends with when it disappears |
| `flash` | look, `time`, `on` | Flashes with this look when the value of `on` changes |
| `loop` | look and `time` | Goes back and forth to this look |
| `typed` | letters per second | Text appears letter by letter |

`hover` also applies to the elements around the one you point at, so a whole row lights up. There is no built-in look for selected elements, so set it yourself: `background = o.selected and theme.accent`.

### Input

| Key | Value | What it does |
|---|---|---|
| `on_click()`, `on_right_click()` | function | Also called by the accept and alt buttons |
| `on_hover(inside)` | function | Called when the pointer enters and leaves |
| `on_slide(part, done)` | function | Called while the mouse is held. `part` is the position across the width from 0 to 1, `done` is true on release |
| `on_change(text)` | function | A `field` was edited |
| `on_action` | `{ ["ui.next_tab"] = function }` | Reacts to any input action |
| `on_back()`, `on_outside()` | function | The player wants to go back, or clicked outside of this `modal` |
| `on_typed()` | function | The `typed` animation is done |
| `tooltip` | text or function | A function returns an element |
| `drag`, `grab` | any value, `{ x, y }` | Can be picked up. The value of `drag` identifies it. `grab` is the point held by the cursor, by default the center |
| `drop` | any value | Something can be dropped here. The value identifies the place |
| `accepts(item, place)`, `on_drop(item, place)` | function | Whether this `drag` fits this `drop`, and what happens when it lands. Can be on the place or on anything around it |
| `modal` | true or color | Takes all input, for menus. A color covers the rest of the screen |
| `first` | true | Selected first with keyboard and gamepad |
| `disabled` | true | Grayed out, without input. Tooltips still work, so you can say why |

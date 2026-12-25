# Screens

How a game writes its menus, its HUD and everything else that is flat. All Lua files in this text run in a test, as they stand here.

## The first screen

A screen is a Lua function that returns a table, and the table says how the screen looks right now.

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
gold_ = UI::i().open("ui/gold");  // Once. The screen is there as long as the handle
UI::i().set("gold", gold);        // In every update. The same number as last time costs next to nothing
UI::i().set("map", map.name);
~~~

- It reads what the game knows from `live`, and what only the screen knows from its `ui.state`.
- When something that it has read changes, the engine calls it again, compares the new table with the last one, and changes on the screen only what is different.
- So you never change an element, and never tell a screen that something is new. The game writes its data, a click changes a state, and the table follows.
- What moves by itself (a colour under the mouse, a message that fades, scrolling) is a key in the table, and no Lua runs for it.
- Mouse, keyboard and pad need nothing: what has an `on_click` can be reached with all of them.

**A file can be changed while the game runs.** The screen follows as soon as it is saved, and keeps its state. When there is a mistake in it, a message says the file, the line, the element and what would be right, and the last good version stays on the screen.

## Elements

An element is a table. Its names are the keys below, `[1]`, `[2]`, ... are its children. They are painted in this order.

- **`false` is "not given"**, for every key and every child. So `key = condition and value` works everywhere, and so does a child like `self.open and { ... }`.
- **A length** is a number in units. On a screen of 1920 x 1080 one unit is one pixel, on larger ones more, and `ui.scale` is the setting of the player for it. A screen always has at least **1280 x 720 units, and every page has to fit into that**.
- **A size** (`width`, `height`) is a length, `"50%"` of the parent, `"rest"` (what the others leave) or `"fit"` (what the content needs).
- **A colour** is `"slate700"`, `"slate700/50"` (half see-through), `"#1E293B"` or `"#1E293BCC"`. The names are in `mle/colors.lua`. A game adds one in its `mle/colors.patch.lua` with `require("mle/colors").gold = Color("#FFC83C")`.
- **Sides** are a number for all four, or `{ x =, y =, left =, top =, right =, bottom = }`, any of them.
- **A share** goes from 0 to 1, and **a time** is in seconds.

### What it is

Painted in this order: shadow, background, picture, line, view, border, text, children.

| Key | Value (default) | Meaning |
|---|---|---|
| `name` | text | what it is called among its siblings: for state, tests, mods and messages. Without it: its number, or in a list the `id` of its item |
| `style` | table | keys that several elements share, `style = theme.button`. The element's own keys win. No name, functions or children |
| `text` | text or number | what is written, with [marks](#text) |
| `image` | file | a picture, as large as the element |
| `image_fit` | `"stretch"` | `"contain"`: all of it with its ratio. `"cover"`: with its ratio over the whole element, the rest is cut |
| `crop` | `{ x, y, w, h }` | only this part of the picture, in its pixels |
| `flip` | `"x"`, `"y"`, `"xy"`, `""` | left and right, top and bottom are swapped |
| `slice` | number or sides | nine-slice: so many pixels at the edges of the picture keep their size |
| `line` | 4 or 8 numbers | from `{ x1, y1, x2, y2 }`, or a curve from the first to the last of four points. In the colour `color` |
| `thickness` | length (1) | of the line |
| `view`, `view_data` | name, anything | something that C++ draws, and what it needs to know |
| `field` | text | a [text field](#text-fields) with this text |

### Where it is

| Key | Value (default) | Meaning |
|---|---|---|
| `at` | word or place | takes it out of the flow and puts it on its parent, see [Layout](#layout) |
| `cell` | `{ column, row, columns, rows }` | lies over these cells of a parent with `columns`. The last two are 1 without a number |
| `width`, `height` | size (`"fit"`) | |
| `min_width`, `max_width`, `min_height`, `max_height` | length | limits for every kind of size |
| `aspect` | number | width / height |
| `dir` | `"column"` or `"row"` (`"column"`) | how the children lie behind each other |
| `wrap` | true | a row that goes on in the next line |
| `columns` | count | a grid with so many columns of the same width |
| `gap` | length (0) | between children, and between lines |
| `align` | one of nine words | where children and text lie in the room that is left (`"left"` in a row, otherwise `"top_left"`) |
| `padding` | length or sides (0) | from the edge to the children and the text |
| `scroll` | `"x"`, `"y"`, `"free"` | the content may be larger and is moved. `"free"`: in all directions, also by pulling |
| `scroll_reset` | any value | whenever it is another one, the area goes back to its beginning |
| `zoom` | `{ min, max }` | with `scroll = "free"`: the player can make the content smaller and larger |
| `font`, `font_size`, `bold` | file, length (20), true | everything inside has them too |
| `max_lines` | count | what does not fit into so many lines ends with "…" and is whole in the tooltip |

### How it looks

These keys never change the layout. So states and movements can change them.

| Key | Value (default) | Meaning |
|---|---|---|
| `background` | colour | or a gradient: `{ top =, bottom = }`, `{ left =, right = }`, or all four corners like `top_left` |
| `color` | colour (white) | of text and line. Everything inside has it too |
| `tint` | colour (white) | multiplied with the picture or the view |
| `border`, `border_color` | length (0), colour (white) | inside of the element. It takes no room |
| `radius` | length (0) | round corners |
| `shadow` | length (0) | a soft dark edge around it, so wide |
| `outline`, `outline_color` | length (0), colour (black) | around the letters, at most a sixth of their size |
| `opacity`, `scale` | share, number (1) | with everything inside |
| `x`, `y` | length (0) | moves it with everything inside. Nobody else moves |
| `filled`, `filled_from` | share (1), word (`"left"`) | how much of background and picture is painted, from `"left"`, `"right"`, `"top"`, `"bottom"` or `"clock"`. `filled_from` cannot be changed by a state |

### How it moves

| Key | Value (default) | Meaning |
|---|---|---|
| `hover`, `pressed` | look | while the player points at it, with whatever device; while a button is held on it |
| `transition`, `glide` | time (0) | every change of the look, every change of its place in the parent takes so long |
| `enter`, `exit` | look and `time` (0.2) | how it looks at the first moment; where it goes when the table does not have it any more |
| `flash` | look, `time`, `on` | jumps to this look and fades back, whenever `on` is another value |
| `loop` | look and `time` | sways to this look and back |
| `typed` | letters per second | the text appears letter by letter |

### What the player does

| Key | Value | Meaning |
|---|---|---|
| `on_click()`, `on_right_click()` | function | also accept and alt on keyboard and pad |
| `on_hover(inside)` | function | true when the player begins to point at it. False always follows |
| `on_slide(part, done)` | function | where the mouse is while its button is held, 0 to 1 over the width. `done`: it was let go |
| `on_change(text)` | function | of a `field` |
| `on_action` | `{ ["ui.next_tab"] = function }` | any action of the input system |
| `on_back()`, `on_outside()` | function | the player wants to leave this; he has clicked outside of this `modal` |
| `on_typed()` | function | all letters of `typed` are there |
| `tooltip` | text or function | a function returns an element |
| `drag`, `grab` | any value, `{ x, y }` | it can be picked up, and `drag` says what it is. This point of it hangs at the cursor (its middle) |
| `drop` | any value | something can be put here, and `drop` says what this place is |
| `accepts(item, place)`, `on_drop(item, place)` | function | may this `drag` lie at this `drop`; it was put there. Here, or anywhere around the place |
| `modal` | true or colour | what the player operates now, everything else gets no input. A colour covers the rest of the screen |
| `first` | true | here, or in here, the choice of keys and pad begins |
| `disabled` | true | it and everything inside gets no input and is pale. Its tooltip still works, so it can say why |

## Layout

Children lie one behind the other: in a column, with `dir = "row"` in a row, with `columns` in a grid. `"fit"` is as large as the content, `"rest"` shares what is left.

~~~lua
-- ui/quest.lua
return ui.component(function()
	local quest = live.quest
	return {
		at = "top_right", x = -16, y = 16, width = 420, padding = 16, gap = 10, background = "slate900/90", radius = 8,
		{ dir = "row", width = "rest", gap = 12,
			{ image = "icons/quest.png", width = 48, height = 48 },
			{ name = "title", width = "rest", text = quest.title, font_size = 26, bold = true }, -- breaks into lines when it is long
			{ text = quest.gold, color = "amber400" },
		},
		{ width = "rest", height = 10, radius = 5, background = "slate700",
			{ at = "fill", background = "green500", filled = quest.done },
		},
		quest.is_new and { at = "top_right", x = 10, y = -10, padding = { x = 8, y = 2 }, radius = 10, background = "red600", text = "!" },
	}
end)
~~~

**With `at`** an element leaves the row and lies on its parent, or beside it. It changes nothing around it.

| `at` | Where |
|---|---|
| `"top_left"`, `"top"`, `"top_right"`, `"left"`, `"center"`, `"right"`, `"bottom_left"`, `"bottom"`, `"bottom_right"` | this point of it on the same point of the parent |
| `"fill"` | as large as the parent, inside of its border |
| `"above"`, `"below"`, `"left_of"`, `"right_of"` | outside, beside the parent |
| `{ "50%", 40 }` | its middle lies there |
| `"cursor"` | beside the mouse, with a pad beside what is chosen |
| `{ x, y, z }` | its lower middle stands at this place in the world |

`x` and `y` move it from there. A `modal` without `at` lies in the middle of the screen, and a screen at its upper left corner. What is modal, a tooltip or beside the cursor is pushed back when it would stick out of the screen.

**When there is not enough room**, first texts break into more lines, then `"fit"` elements give way, then letters get smaller, down to 75%, then areas with `scroll` shrink. What still does not fit sticks out, and a message says so. Other languages need 1.4 to 2.5 times as much room, so never put a `width` in units around a text alone.

## Data

The engine remembers what a function has read, and calls it again when that changes. Nobody has to subscribe:

| Read in a component | It runs again |
|---|---|
| `live.health` | when C++ or a script has set another value |
| `self.open`, from `ui.state` | when it was set to another value, also by a callback much later |
| `cvars["ui.scale"]` | when this setting was changed, by whomever |
| `o.item`, an option | when the component around it gives another value |
| an answer of `G.xyz()` or `C.xyz()` | after every handler |
| `tr()`, a table of a module | when the language changes, when a file was loaded again |
| anything else, like a table that the game changes by itself | **not at all. What a screen shows belongs into `live`** |

`G` are the functions of the game, `C` those of the engine. In a development build the engine looks once per second whether a screen still shows what is true, and tells whoever breaks the last rule.

~~~cpp
UI::i().set("gold", gold);  // A number, bool, text, enum, vector, or a std::vector of them. An empty std::optional is false
UI::i().set("health", [&](lua::TableWriter& w) {  // live.health.value
    w.put("value", as<i32>(std::ceil(health.current)));  // What the player reads. So nothing runs as long as he would not see a difference
    w.put("max", as<i32>(health.max));
});
UI::i().set("relics", relics, [](lua::TableWriter& w, const Relic& relic) {  // A list: live.relics[1].name
    w.put("id", relic.id);  // So a row that has moved in the list is still the same one
    w.put("name", relic.name);
    w.put("icon", relic.icon);
});
~~~

- Set everything that a screen reads before you open it, with `false` for "there is none". Reading a name that nobody has set is a message.
- A script can write too: `live.page = "relics"`. Each name belongs to one side, C++ or scripts.
- State is gone when its element is gone. What should survive, or what other screens need, belongs into `live`, a setting or the game. Of a thing of the game, state keeps the `id`, not the table.
- `ui.live` in the terminal prints all names and values.

## Components

What is used in several places becomes a component: a function with options, used like an element.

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

- The table in front has every option with its default. `ui.needed` means that it has to be given.
- **Every other key belongs to the element that comes out**: `height` and `tooltip` above work without a word in `bar.lua`.
- Children in the braces are `o[1]`, `o[2]`, ...: the component puts `ui.each(o)` where they belong.
- A component runs again when one of its options is another value. So it is also the right thing for the rows of a long list, and for a value that changes all the time.
- For everything else a Lua function that returns a table is enough.

**Lists.** `ui.each(list, fn)` makes one element for each item. A row belongs to the `id` of its item, so its state and its place on the screen go with it when the list is sorted. `fn` can be a component with the option `item`.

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

**The theme** is `mle/ui/theme.lua`, a table with colours and `style` tables. Read it inside of the component, then another theme is on the screen at once. A game changes values in its `mle/ui/theme.patch.lua`.

### The ready ones

| File | Use |
|---|---|
| `mle/ui/button` | `button{ text = "Play", on_click = G.play }`, `selected = true` for the one that is on |
| `mle/ui/tabs` | `tabs{ list = { "a", "b" }, value = self.tab, on_change = function(tab) self.tab = tab end }`, and `text_of(value)` |
| `mle/ui/setting` | a line that changes a value: `setting{ text = "Speed", value = 0.5, min = 0, max = 1, step = 0.05, on_change = fn }`. A bool is on or off, and with `list` a list opens |
| `mle/ui/cvar` | `cvar{ item = "audio.volume.music" }`: the same line for a setting of the engine or the game, also for the key of a button: `"input.game.dash"`. An `axis` or `axis2` needs several keys, which this line cannot ask for |
| `mle/ui/choices` | the list that opens below something |
| `mle/ui/question` | `question{ text = "Really?", on_yes = fn, on_no = fn }` |
| `mle/ui/tooltip` | `tooltip{ title = "Dash", text = "Jumps forward." }` for a `tooltip` that is a function |
| `mle/ui/settings` | `settings{ on_close = fn }`: the whole page. What is on it says `ui/settings_pages.lua` |

~~~lua
-- ui/settings_pages.lua
return {
	{ id = "video", "window.size", "window.mode", "ui.scale", "ui.language" }, -- the title is the text "settings.video"
	{ id = "controls", "input.game.dash", "input.game.use" },
}
~~~

A new value for `window.*` only stays when the player says so within 15 seconds, because he may not see anything any more. The page asks him. Who puts such a line on a page of his own has to ask too: `live.window_trial` is `{ seconds = 12 }` then, and `C.window.keep_size()` keeps it.

~~~lua
-- ui/pause.lua
local button, question = require("mle/ui/button"), require("mle/ui/question")
local settings, theme = require("mle/ui/settings"), require("mle/ui/theme")

return ui.component(function()
	local self = ui.state{ over = false } -- what lies over the menu: "settings", "leave" or nothing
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

`ui.open("ui/pause")` shows a screen from a script, `ui.close("ui/pause")` closes it, and `ui.close()` closes the one of the handler that calls it.

## Movement

~~~lua
-- ui/message.lua
return ui.component(function()
	return {
		at = "top", y = 80, gap = 6, align = "top",
		ui.each(live.messages, function(m)
			return {
				name = m.id, text = m.text, padding = { x = 14, y = 8 }, radius = 5, background = "slate900/85",
				enter = { opacity = 0, y = -20, time = 0.2 }, -- comes from there
				exit = { opacity = 0, time = 0.5 },           -- fades when it is not in the list any more
				glide = 0.2,                                  -- moves up when the ones above are gone
				loop = m.important and { background = "red700/85", time = 0.4 },
			}
		end),
	}
end)
~~~

- `hover` is on for the pointed element and for everything around it, so a row lights up when the mouse is on the slider in it. It is also what is chosen with keys or a pad. What has no `hover` gets a ring there.
- What is selected or full is no state of the engine. Write it as data: `background = o.selected and theme.accent`.
- What goes with `exit` gets no input any more, and has no place in the row.
- Movement starts fast and ends slowly, and costs no Lua.

## Input

**Mouse.** A press goes to the nearest element from the pointed one outwards that has `on_click`, `on_slide` or `field`. `on_click` is called when the button is let go over the same one. The wheel moves the nearest area that can still move.

**What the game gets.** No action while something modal is open, whatever contexts it pushes meanwhile. C++ code that asks for a key itself, with `Input::held()`, still sees keys. In the HUD it gets every press that is on nothing with `on_click`, `on_right_click`, `on_slide`, `drag` or `field`; a `tooltip` alone lets it through. A panel of the HUD that has to keep the mouse from the game gets an empty `on_click`.

**Keyboard and pad.** They only work in something modal, with the actions of `ui` in `mle/input.lua`. The `input.lua` of a game can give them other keys.

| Action | What it does |
|---|---|
| `ui.up`, `ui.down`, `ui.left`, `ui.right` | go to the next control in this direction, first inside of the row or column. A list scrolls with them |
| `ui.accept`, `ui.alt` | `on_click` and `on_right_click` of what is chosen. Accept also picks up a `drag` and begins a `field` |
| `ui.back` | `on_back` of the last element that has one. A page without it cannot be left with a pad |
| `ui.page_up`, `ui.page_down`, `ui.scroll`, `ui.zoom` | the area around what is chosen |
| `ui.next_tab`, `ui.previous_tab` | nothing by themselves, for `on_action` |

`on_action` can take every action that is a button: first the one of the chosen element is asked, then those around it, then the others on the page. The others are not asked for `ui.accept`, and for a direction only when nothing is chosen. On a `field`, `ui.accept` first begins it, and its `on_action` gets the one that ends the text. It also gets actions of the game: `on_action = { ["game.inventory"] = ui.close }` closes a page with the key that opens it.

**What is chosen.** When a page opens, that is what has `first`, otherwise its first control. When something is gone, the nearest one follows. When a page over it closes, it is again what it was before.

**A page that the game opens in the middle of a fight** takes no press for 0.3 seconds. So the button that was meant for the fight does not choose a skill.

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

While something hangs at the cursor, `live.drag` is `{ item = the drag, over = the drop or false, ok = accepted }`, otherwise false. So every screen can show what fits.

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

With a pad accept picks it up, the directions carry it from place to place, accept puts it down and back lets it go. So `drag` cannot be together with `on_click`. What else can be done with the thing is `on_right_click`.

### Tooltips

`tooltip` shows a text beside the element after a moment. A function returns an element, and is only called while the tooltip is open. A text that was cut by `max_lines` shows itself.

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

**The field shows what the table says.** A handler that does not take the new text keeps the old one, as with the 20 letters above. When C++ keeps the text, its function should call `UI::i().set()` at once. In the next update is good enough for a player, but of two letters in the same update the first one gets lost. With `max_lines` larger than 1 it has several lines, and ctrl + enter ends it.

### Views

`view = "map"` leaves the box to C++. `const ui::View* map = UI::i().view("map")` has its size in units and pixels, the place of the mouse in it, how far the player has pulled it in this update, the wheel, and `view_data`. It is nullptr when it cannot be seen. With a pad the right stick pulls the first view of a page.

## Text

| Mark | Meaning |
|---|---|
| `<red400>...</>`, `<#FFAA00>`, `<red400/50>` | this colour, until `</>` |
| `<b>...</>` | bold |
| `<icons/gold.png>` | a picture as large as the letters |
| `<key:game.dash>` | the key or button for this action, on the device that the player uses now |
| `<<` | the sign `<` |

`ui.plain(text)` lets no mark in it count, for names that players have typed. A number is written as Lua writes it, so round it first.

A line can end at a space, behind a hyphen, at a soft hyphen (U+00AD), and always ends at `\n`.

**Translations.** A game writes no text into a screen, but `tr("quest.kills", { n = 3 })`. The texts are in one file for each language. What a language does not have is taken from `en`.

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
Data.en["input.game.dash"] = "Dash" -- the name of an action, for the page of settings
Data.en["input.game.use"] = "Use"
Data.en["quest.kills"] = "Kill {n} more"
Data.en["quest.items"] = function(v) return v.n == 1 and "1 item" or v.n .. " items" end -- where the grammar needs more
~~~

~~~lua
-- languages/de.lua
Data.de["ui.language.de"] = "Deutsch" -- what it is called in the list of languages
Data.de["pause.go_on"] = "Weiter"
Data.de["quest.kills"] = "Noch {n} besiegen"
~~~

**Dialogue.** With `typed = 30` thirty letters appear per second. The element has the size of the whole text from the start. A click that should show everything takes the key away:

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

A screen with options is opened with them: `ui.open("ui/dialogue", { text = tr("smith.hello"), on_next = G.next_line })`.

## Mods

A mod changes a screen without a word of the game. It holds on to the `name`s in it, so a game keeps those.

~~~lua
-- ui/pause.patch.lua
local button = require("mle/ui/button")

ui.patch(require("ui/pause"), "leave", function(leave, menu, place)
	leave.text = "Give up"
	table.insert(menu, place, button{ name = "arena", width = "rest", text = "Arena", on_click = function() ui.open("ui/arena") end })
end)
~~~

- `ui.patch(component, name, fn)` changes what the component returns, after each run: `fn` gets the element with this name, the table around it, and its place in there. Without a name it gets the whole element.
- `mle/colors.patch.lua` and `mle/ui/theme.patch.lua` change what everything looks like.
- A file with the same name replaces the whole one, in every screen. It needs all options of the old one.

## Tests

A screen is tested like a player uses it, without a window and a graphics card:

~~~cpp
#include "mle/ui/TestUI.h"

TEST(SkillChoice, AClickSelectsTheSecondOne) {
    TestUI test;
    int selected = 0;
    test.function("select_skill", [&](int i) { selected = i; });  // G.select_skill
    UI::i().set("choice", skills, [](lua::TableWriter& w, const Skill& skill) { ... });
    test.open("ui/skill_choice");
    EXPECT_EQ(test.text("option 2/name"), "Fireball");
    test.click("option 2");       // Also press("ui.right"), type("text"), point, drag, wheel, wait(seconds)
    EXPECT_EQ(selected, 2);
    EXPECT_EQ(test.messages(), std::vector<std::string>{});
    EXPECT_EQ(test.misfitsEverywhere(), std::vector<std::string>{});
}
~~~

`misfitsEverywhere()` lays out what is open for four windows, the smallest and the largest `ui.scale`, every language and a made-up one with very long texts. It says what is cut, sticks out, or has the size 0. Every screen should have this line.

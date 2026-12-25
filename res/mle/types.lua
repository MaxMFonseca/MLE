---@meta
-- Everything the engine adds to Lua, for the Lua language server: put the folder res of the engine into Lua.workspace.library.
-- This file never runs in a game. A test makes sure that it fits the engine.

--- Vectors

---A vector of two numbers. Vec2f(1) is Vec2f(1, 1), and Vec2f(Vec2i(1, 2)) converts.
---@class Vec2f
---@field x number
---@field y number
---@operator add(Vec2f): Vec2f
---@operator sub(Vec2f): Vec2f
---@operator mul(Vec2f|number): Vec2f
---@operator div(Vec2f|number): Vec2f
---@operator unm: Vec2f
---@overload fun(x: number, y: number): Vec2f
---@overload fun(all: number): Vec2f
---@overload fun(other: Vec2i): Vec2f
Vec2f = {}
---@return number
function Vec2f:length() end
---The same direction with length 1. Zero stays zero.
---@return Vec2f
function Vec2f:normalized() end
---@param other Vec2f
---@return number
function Vec2f:dot(other) end
---@param other Vec2f
---@return number
function Vec2f:distance(other) end
---This one when factor is 0, the other one when it is 1.
---@param other Vec2f
---@param factor number
---@return Vec2f
function Vec2f:lerp(other, factor) end

---@class Vec3f
---@field x number
---@field y number
---@field z number
---@operator add(Vec3f): Vec3f
---@operator sub(Vec3f): Vec3f
---@operator mul(Vec3f|number): Vec3f
---@operator div(Vec3f|number): Vec3f
---@operator unm: Vec3f
---@overload fun(x: number, y: number, z: number): Vec3f
---@overload fun(all: number): Vec3f
---@overload fun(other: Vec3i): Vec3f
Vec3f = {}
---@return number
function Vec3f:length() end
---@return Vec3f
function Vec3f:normalized() end
---@param other Vec3f
---@return number
function Vec3f:dot(other) end
---@param other Vec3f
---@return number
function Vec3f:distance(other) end
---@param other Vec3f
---@param factor number
---@return Vec3f
function Vec3f:lerp(other, factor) end

---@class Vec4f
---@field x number
---@field y number
---@field z number
---@field w number
---@operator add(Vec4f): Vec4f
---@operator sub(Vec4f): Vec4f
---@operator mul(Vec4f|number): Vec4f
---@operator div(Vec4f|number): Vec4f
---@operator unm: Vec4f
---@overload fun(x: number, y: number, z: number, w: number): Vec4f
---@overload fun(all: number): Vec4f
---@overload fun(other: Vec4i): Vec4f
Vec4f = {}
---@return number
function Vec4f:length() end
---@return Vec4f
function Vec4f:normalized() end
---@param other Vec4f
---@return number
function Vec4f:dot(other) end
---@param other Vec4f
---@return number
function Vec4f:distance(other) end
---@param other Vec4f
---@param factor number
---@return Vec4f
function Vec4f:lerp(other, factor) end

---A vector of two whole numbers. Vec2i(Vec2f(1.7, 2)) cuts off what is behind the point.
---@class Vec2i
---@field x integer
---@field y integer
---@operator add(Vec2i): Vec2i
---@operator sub(Vec2i): Vec2i
---@operator mul(Vec2i|integer): Vec2i
---@operator unm: Vec2i
---@overload fun(x: integer, y: integer): Vec2i
---@overload fun(all: integer): Vec2i
---@overload fun(other: Vec2f): Vec2i
Vec2i = {}

---@class Vec3i
---@field x integer
---@field y integer
---@field z integer
---@operator add(Vec3i): Vec3i
---@operator sub(Vec3i): Vec3i
---@operator mul(Vec3i|integer): Vec3i
---@operator unm: Vec3i
---@overload fun(x: integer, y: integer, z: integer): Vec3i
---@overload fun(all: integer): Vec3i
---@overload fun(other: Vec3f): Vec3i
Vec3i = {}

---@class Vec4i
---@field x integer
---@field y integer
---@field z integer
---@field w integer
---@operator add(Vec4i): Vec4i
---@operator sub(Vec4i): Vec4i
---@operator mul(Vec4i|integer): Vec4i
---@operator unm: Vec4i
---@overload fun(x: integer, y: integer, z: integer, w: integer): Vec4i
---@overload fun(all: integer): Vec4i
---@overload fun(other: Vec4f): Vec4i
Vec4i = {}

--- Rectangles

---A rectangle with its position at the top left. It does not change.
---@class Rectf
---@field x number
---@field y number
---@field width number
---@field height number
---@field pos Vec2f
---@field size Vec2f
---@overload fun(x: number, y: number, width: number, height: number): Rectf
---@overload fun(pos: Vec2f, size: Vec2f): Rectf
Rectf = {}
---@param point Vec2f
---@return boolean
function Rectf:contains(point) end
---@param other Rectf
---@return boolean
function Rectf:intersects(other) end

---@class Recti
---@field x integer
---@field y integer
---@field width integer
---@field height integer
---@field pos Vec2i
---@field size Vec2i
---@overload fun(x: integer, y: integer, width: integer, height: integer): Recti
---@overload fun(pos: Vec2i, size: Vec2i): Recti
Recti = {}
---@param point Vec2i
---@return boolean
function Recti:contains(point) end
---@param other Recti
---@return boolean
function Recti:intersects(other) end

--- Colors

---A color from 0 to 1, as it looks on the screen.
---Color("#FF8800"), Color("red500"), Color(1, 0.5, 0) and Color(1, 0.5, 0, alpha) make one.
---@class Color
---@field r number
---@field g number
---@field b number
---@field a number
---@overload fun(value: string|table|Color): Color
---@overload fun(r: number, g: number, b: number, a?: number): Color
Color = {}
---@param a number
---@return Color
function Color:with_a(a) end
---Scales the brightness. A factor below 1 makes it darker.
---@param factor number
---@return Color
function Color:lighten(factor) end
---This one when factor is 0, the other one when it is 1.
---@param other Color
---@param factor number
---@return Color
function Color:mix(other, factor) end
---The amount of light, for calculations with light.
---@return Color
function Color:to_linear() end
---@return Color
function Color:to_srgb() end
---Hue from 0 to 360, saturation and value from 0 to 1.
---@return number hue
---@return number saturation
---@return number value
function Color:to_hsv() end
---@param hue number
---@param saturation number
---@param value number
---@return Color
function Color.from_hsv(hue, saturation, value) end
---@return Color
function Color.random() end

---Every color with a name: Colors.red500. A game adds its own in a file mle/colors.patch.lua.
---@type table<string, Color>
Colors = {}

--- Time

---Measures the time since it was made or reset.
---@class Stopwatch
---@overload fun(): Stopwatch
Stopwatch = {}
function Stopwatch:reset() end
---@return number
function Stopwatch:elapsed_sec() end
---@return number
function Stopwatch:elapsed_ms() end

--- Files and messages

---What the file <name>.lua returns, or what it has written into Data. It only runs the first time: require("ui/game/Hud")
---In ui/game/Hud.patch.lua it is the value that this file changes.
---@param name string
---@return any
function require(name) end
---The same, but nil when there is no such file.
---@param name string
---@return any
function try_require(name) end
---Everything that the files in these folders have written into Data, in one table: require_all("weapons", "enemies").weapon.cinder_bow
---@param ... string
---@return table<string, table<string, any>>
function require_all(...) end

---What this file makes: Data.weapon.cinder_bow = { ... }. In a .patch.lua it is what the file changes. It is only there while a file loads.
---@type table<string, table<string, any>>
Data = {}

---Messages with the place in the script. Tables are written out.
log = {}
function log.debug(...) end
function log.info(...) end
function log.warn(...) end
function log.error(...) end

--- The client

---What the client gives to scripts.
C = {}
---Ends the game. For a button: on_click = C.stop, without ().
function C.stop() end
---Seconds since the start of the game.
---@type number
C.time = 0
---Of the game, like "1.4"
---@type string
C.version = ""

---What the player does. An action is something like "game.dash". The files input.lua and mle/input.lua have them all.
C.input = {}
---In this update. With `repeats` also again and again while it is held.
---@param action string
---@return boolean
function C.input.pressed(action) end
---@param action string
---@return boolean
function C.input.is_down(action) end
---A number for an axis, a vector for an axis2 where y is positive up, and 1 for a button that is down.
---@param action string
---@return number|Vec2f
function C.input.value(action) end
---In pixels, from the top left corner of the window.
---@return Vec2f
function C.input.cursor() end

---What to press on the device that was used last: "Space" or "A".
---@param action string
---@return string
function C.input.label(action) end
---Of every slot. An empty one has an empty text.
---@param action string
---@return string[]
function C.input.labels(action) end
---The first key or button of it as `rebind` takes it, "space" or "pad:a", for a picture. "none" when there is no binding.
---@param action string
---@return string
function C.input.source(action) end
---Whose symbols are on the gamepad.
---@return "xbox"|"playstation"|"nintendo"
function C.input.pad_kind() end
---Another number whenever a label can be another one.
---@return integer
function C.input.labels_version() end
---The gamepad was used last, and not the keyboard or the mouse.
---@return boolean
function C.input.uses_gamepad() end

---The actions of a context like "game", in the order of the file.
---@param context string
---@return string[]
function C.input.actions(context) end
---What is in every slot, as `rebind` takes it: "w a s d", "pad:a" or "none".
---@param action string
---@return string[]
function C.input.bindings(action) end
---Other actions of the same context with the same binding, and those of the engine, which takes its keys from everybody.
---@param action string
---@return string[]
function C.input.conflicts(action) end
---The next press goes to this function and to nobody else. It gets a binding, or nil after Escape, another window or 5 seconds.
---A screen that closes calls this without a function, then nobody waits any more.
---@param callback? fun(binding?: string)
function C.input.capture(callback) end
---Replaces the binding of the same device: the gamepad, or keyboard and mouse. False when the binding is wrong. Then nothing changes, and the
---log says why. With a slot from 1 to 8 between the two it replaces what is in there. "none" without a slot is for keyboard and mouse.
---@param action string
---@param binding string Like "ctrl+s" or "pad:a", or "none" for an empty slot.
---@return boolean
---@overload fun(action: string, slot: integer, binding: string): boolean
function C.input.rebind(action, binding) end
---Back to what the file says.
---@param action string
---@return boolean
function C.input.reset(action) end

---The window of the game. Its settings are the CVars window.*
C.window = {}
---Changes a CVar like "window.size" at once, but only for 15 seconds. Then everything is as before, unless keep_size() was called.
---As long as that can happen, live.window_trial is { seconds = 12 }, otherwise false. The settings page asks the player.
---@param name string
---@param value boolean|number|string
---@return boolean ok when not, there is no such setting, or the value is of the wrong kind. Whether the system can do it, only the value of the CVar says afterwards
function C.window.try(name, value) end
function C.window.keep_size() end
function C.window.undo_size() end

---Sounds and music. The files audio/events.lua, audio/music.lua and audio/buses.lua say what they are.
C.audio = {}
---Plays an event like "ui.select" once.
---
---pos: on the ground. Without it, a sound is in the middle and as loud as it can be.
---intensity: a factor for the volume.
---key: a number. Hits with another key do not become one sound.
---@param event string
---@param options? { pos?: Vec2f, intensity?: number, key?: integer }
function C.audio.play(event, options) end
---Plays a track until there is another one. Without a name, the music ends.
---
---sync: when the new track starts. At once, with the next bar of the old one, or at its end.
---@param track? string
---@param options? { crossfade_ms?: number, sync?: "now"|"bar"|"loop" }
function C.audio.music(track, options) end
---Says how loud each stem of a track is, also for the tracks that come later. All of them play in a track that does not have this state.
---@param state string
---@param fade_ms? number
function C.audio.music_state(state, fade_ms) end
---A number that a state uses for a stem, like how much danger there is.
---@param param string
---@param value number From 0 to 1
function C.audio.music_param(param, value) end
---Switches one of the snapshots in audio/buses.lua on or off.
---@param name string
---@param on boolean
function C.audio.snapshot(name, on) end

---What the running layer of the game gives to scripts.
G = {}

--- More for the libraries of Lua, from mle/utils

---True when the letters appear in this order, whatever is between them: ("Fire Staff"):partial_match("fst")
---Upper and lower case are the same in Latin, Greek and Cyrillic.
---@param text string
---@param letters string
---@return boolean
function string.partial_match(text, letters) end
---@param text string
---@param separator string
---@return string[]
function string.split(text, separator) end
---@param text string
---@return string
function string.trim(text) end

---@generic T: table
---@param t T
---@return T
function table.copy(t) end
---@generic T: table
---@param t T
---@return T
function table.deep_copy(t) end
---@param base table
---@param changes table
---@return table
function table.merged(base, changes) end
---@param t table
---@param wanted any
---@return boolean
function table.contains(t, wanted) end
---The place of a value in a list, or nil.
---@param list any[]
---@param wanted any
---@return integer?
function table.find(list, wanted) end
---A new list with the values for which fn says true: table.where(relics, function(relic) return relic.tier == 1 end)
---@generic T
---@param list T[]
---@param fn fun(value: T): any
---@return T[]
function table.where(list, fn) end
---A new list with what fn returns for each value.
---@generic T, R
---@param list T[]
---@param fn fun(value: T): R
---@return R[]
function table.map(list, fn) end

---@param value number
---@param min number
---@param max number
---@return number
function math.clamp(value, min, max) end
---@param from number
---@param to number
---@param factor number
---@return number
function math.lerp(from, to, factor) end
---@param value number
---@param step? number
---@return number
function math.round(value, step) end

--- The UI

---A length in units: on a screen of 1920 x 1080 one is a pixel, times ui.scale. false: not given, like for every other key
---@alias ui.Length number|false
---@alias ui.Color
---| string # a name like "slate700", half see-through "slate700/50", or "#1E293B", "#1E293BCC"
---| Color
---| false
---@alias ui.Size
---| number
---| "fit" # what the content needs, the default
---| "rest" # what the others leave
---| string # "50%" of the parent
---| false
---@alias ui.Sides number|false|{ x?: number, y?: number, left?: number, top?: number, right?: number, bottom?: number }
---@alias ui.Corner "top_left"|"top"|"top_right"|"left"|"center"|"right"|"bottom_left"|"bottom"|"bottom_right"

---How something is painted. States and movements can change it, and it never changes the layout.
---@class ui.Look
---@field background? ui.Color|{ top?: ui.Color, bottom?: ui.Color, left?: ui.Color, right?: ui.Color, top_left?: ui.Color, top_right?: ui.Color, bottom_left?: ui.Color, bottom_right?: ui.Color }
---@field color? ui.Color of text and line, "white". Everything inside has it too
---@field tint? ui.Color multiplied with the picture or the view, "white"
---@field border? ui.Length inside of the element, over its background and picture. It takes no room
---@field border_color? ui.Color "white"
---@field radius? ui.Length round corners of background, picture and view
---@field shadow? ui.Length a soft dark edge around it, so wide
---@field outline? ui.Length around the letters, at most a sixth of their size
---@field outline_color? ui.Color "black"
---@field opacity? number|false 0 to 1, with everything inside
---@field scale? number|false with everything inside, around its middle
---@field x? ui.Length moves it with everything inside, after the layout. Nobody else moves
---@field y? ui.Length
---@field filled? number|false 0 to 1: so much of background and picture is painted. The border stays whole

---A look that something moves from or to
---@class ui.Movement: ui.Look
---@field time? number|false in seconds, 0.2

---@class ui.Flash: ui.Movement
---@field on any whenever this is another value

---An element of the screen: these keys, and its children in [1], [2], ... Each of them can be false, then it is not there.
---@class ui.Element: ui.Look
---@field [integer] ui.Element|false
---@field name? string|number|false what it is called among its siblings: for the next run, for tests, mods and messages. A row of a list has the id of its item
---@field style? ui.Element|false keys that several elements share, like theme.button. The own keys of the element win
---@field text? string|number|false with marks: <red400>, <b>, <icons/gold.png>, <key:ui.accept>, </>. << is a <
---@field image? string|false a file, as large as the element
---@field image_fit? "stretch"|"contain"|"cover"|false "contain": all of it with its ratio. "cover": with its ratio over the whole element
---@field crop? number[]|false { x, y, width, height }: only this part of the picture, in its pixels
---@field flip? "x"|"y"|"xy"|""|false
---@field slice? ui.Sides nine-slice: so many pixels at the edges of the picture keep their size
---@field line? number[]|false { x1, y1, x2, y2 } from the upper left corner, or four points of a curve
---@field thickness? ui.Length of the line, 1
---@field view? string|false something that C++ draws
---@field view_data? any what it needs to know
---@field field? string|number|false a text field with this text
---@field at? ui.Corner|"fill"|"above"|"below"|"left_of"|"right_of"|"cursor"|(number|string)[]|false out of the flow: on or beside its parent, { "50%", 40 } with its middle, { x, y, z } in the world
---@field cell? integer[]|false { column, row, columns, rows } of a parent with columns
---@field width? ui.Size
---@field height? ui.Size
---@field min_width? ui.Length
---@field max_width? ui.Length
---@field min_height? ui.Length
---@field max_height? ui.Length
---@field aspect? number|false width / height
---@field dir? "column"|"row"|false how its children lie behind each other, "column"
---@field wrap? boolean a row that goes on in the next line
---@field columns? integer|false a grid with so many columns of the same width
---@field gap? ui.Length between its children
---@field align? ui.Corner|false where children and text lie in the room that is left
---@field padding? ui.Sides from the edge to the children and to the text
---@field scroll? "x"|"y"|"free"|false its content may be larger, and is moved
---@field scroll_reset? any whenever it is another value, the area goes back to its beginning
---@field zoom? number[]|false { min, max }, with scroll = "free"
---@field font? string|false a file. Everything inside has it too
---@field font_size? ui.Length 20. Everything inside has it too
---@field bold? boolean everything inside is bold too
---@field max_lines? integer|false what does not fit ends with "…"
---@field typed? number|false letters per second: the text appears letter by letter
---@field filled_from? "left"|"right"|"top"|"bottom"|"clock"|false
---@field hover? ui.Look|false while the player points at it, with whatever device
---@field pressed? ui.Look|false while a button is held on it
---@field transition? number|false seconds for every change of the look
---@field glide? number|false seconds for every change of its place in the parent
---@field enter? ui.Movement|false how it looks at the first moment
---@field exit? ui.Movement|false where it goes when the table does not have it any more
---@field flash? ui.Flash|false jumps to this look and fades back
---@field loop? ui.Movement|false sways to this look and back
---@field on_click? fun()|false also accept on keyboard and pad
---@field on_right_click? fun()|false
---@field on_hover? fun(inside: boolean)|false
---@field on_slide? fun(part: number, done: boolean)|false where the mouse is while its button is held, 0 to 1. done: it was let go
---@field on_change? fun(text: string)|false of a field
---@field on_action? table<string, fun()|false>|false { ["ui.next_tab"] = function }
---@field on_back? fun()|false the player wants to leave this
---@field on_outside? fun()|false he has clicked outside of this modal
---@field on_typed? fun()|false all letters of typed are there
---@field tooltip? string|false|fun(): ui.Element|false
---@field drag? any it can be picked up, and this is what it is
---@field grab? number[]|false { x, y }: this point of it hangs at the cursor
---@field drop? any something can be put here, and this is the place
---@field accepts? false|fun(item: any, place: any): any whether this drag may lie at this drop
---@field on_drop? fun(item: any, place: any)|false
---@field modal? boolean|string|Color what the player operates now, everything else gets no input. A colour covers the rest of the screen
---@field first? boolean here, or in here, the choice of keys and pad begins
---@field disabled? boolean it and everything inside gets no input

---What ui.component makes. Calling it gives an element, and it takes all keys of an element beside its own options.
---@alias ui.Component fun(given?: ui.Element|table): ui.Element

ui = {}
---The default of an option that has to be given
ui.needed = {}
---return ui.component({ text = ui.needed, selected = false }, function(o) return { text = o.text } end)
---It runs again whenever something is different that it has read: an option, a state, live, cvars. A file that returns one is a screen.
---@param options table<string, any> every option with its default
---@param fn fun(o: table): ui.Element|false
---@return ui.Component
---@overload fun(fn: fun(): ui.Element|false): ui.Component
function ui.component(options, fn) end
---What only this component knows, as long as it is on the screen: local self = ui.state{ open = false }
---@generic T: table
---@param first T
---@return T
function ui.state(first) end
---One element for each item of a list. A row belongs to the id of its item, or to the item itself when it is a text or a number.
---fn: makes the element, or is a component with the option item. Without it the list has the elements themselves, like ui.each(o).
---@generic T
---@param list T[]|false|nil
---@param fn? fun(item: T, index: integer): ui.Element|false
---@return ui.Element
function ui.each(list, fn) end
---Shows a screen over all others: ui.open("ui/pause")
---@param name string
---@param options? table
function ui.open(name, options) end
---Without a name it is the screen of the handler that runs right now.
---@param name? string
function ui.close(name) end
---Only in files like ui/main_menu.patch.lua: changes what a component of ui/main_menu.lua returns.
---fn gets the element with this name, the one around it, and its place in there.
---@param component ui.Component
---@param name string
---@param fn fun(element: ui.Element, around: ui.Element, index: integer)
---@overload fun(component: ui.Component, fn: fun(element: ui.Element))
function ui.patch(component, name, fn) end
---For names that a player has typed: no mark in it counts.
---@param text string|number
---@return string
function ui.plain(text) end

---What the game shows. C++ writes it with UI::i().set("gold", gold), a script with live.map = "ui/desert".
---Never change a table in here: everybody has the same one, and nobody is told. table.copy(live.items) can be sorted.
---@type table<string, any>
live = {}

---A text in the language of the player, from languages/<language>.lua: tr("relics.tier", { n = 3 })
---@param name string
---@param values? table<string, any>
---@return string
function tr(name, values) end

--- Settings

---cvars["ui.scale"] = 1.2
---@type table<string, boolean|number|string>
cvars = {}
---@param name string
---@return { type: "bool"|"number"|"enum"|"text"|"binding", min: number?, max: number?, step: number?, choices: (string|number)[]? }
function cvars.info(name) end
---Back to their defaults. What is no text in here is left out.
---@param ... string|table
function cvars.reset(...) end

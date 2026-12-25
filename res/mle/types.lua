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

---Sounds have the name of their file. load_sound() has to load them first. There are eight buses, and bus 0 is for all of them.
C.audio = {}
---@param sound string|{ name: string, bus?: integer, volume?: number, pitch?: number, priority?: integer }
function C.audio.play_one_shot(sound) end
---A long sound, like music. It has to be loaded with stream = true.
---@param stream { name: string, id?: integer, looping?: boolean, fade_in_ms?: integer, bus?: integer, volume?: number, pitch?: number }
function C.audio.start_stream(stream) end
---@param params { id: integer, volume?: number, pitch?: number, fade_ms?: integer }
function C.audio.set_stream_params(params) end
---@param id integer
---@param fade_out_ms? integer
function C.audio.stop_stream(id, fade_out_ms) end
---@param id integer
function C.audio.pause_stream(id) end
---@param id integer
function C.audio.resume_stream(id) end
function C.audio.stop_all() end
---@param bus integer
---@param volume number
function C.audio.set_volume(bus, volume) end
---@param bus integer
---@return number
function C.audio.get_volume(bus) end
---How many one-shot sounds of a bus play at the same time, and whether others may take their places.
---@param policy { bus: integer, max_voices?: integer, protected_from_other_buses?: boolean }
function C.audio.set_bus_voice_policy(policy) end
---@param sound string|{ name: string, stream?: boolean }
function C.audio.load_sound(sound) end

---What the running layer of the game gives to scripts.
G = {}
G.window = {}
---In pixels, from the top left corner of the window. Zero while the cursor is somewhere else.
---@return Vec2f
function G.window.cursor_pos() end

--- More for the libraries of Lua, from mle/utils

---True when the letters appear in this order, whatever is between them: ("Fire Staff"):partial_match("fst")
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

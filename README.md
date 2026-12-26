<p align="center">
  <img src="res/mle/textures/mle.png" alt="MLE" width="400">
</p>

<p align="center">
  A C++23 game engine built around Vulkan, Lua, and a game in progress.
</p>

## Project status

> MLE is under active development. It is not a finished engine, a stable SDK, or a drop-in framework yet.

The whole engine is being reworked for top-down 3D games with many enemies on ordinary desktop hardware: a renderer built around Radiance Cascades for its global light, a new UI, and tools that prepare the assets of a game. The old renderer, UI and model code are gone, and the first small game runs on the new ones: <code>samples/Arena</code>.

Nothing stays compatible with older versions, and a game should pin the commit it builds against.

Linux is the main development platform. Windows is supported through Clang and the same CMake build.

## What exists today

### Core

- C++23 with exceptions and RTTI disabled, and <code>Result</code>/<code>Expected</code> for errors.
- Services that start and stop in a fixed order, so a program can start the engine more than once.
- Logs in the terminal and in files, crash reports with a stack trace, and assertions.
- Settings, from the settings file or the command line, and commands from the command line.
- Save files with a checksum and a backup.
- A job system for all processor cores, and queues between threads.
- A main loop with a simulation in steps of 1/60 s, slow motion and pause. Layers like a menu or a world load while the screen before them goes on.
- A render thread that never looks into the game. Things move evenly on a screen of any speed, and when nothing moves, there are no more pictures than turns of the main loop.
- A profiler: <code>perf.capture 300</code> records the next frames for [ui.perfetto.dev](https://ui.perfetto.dev).
- Vectors, rectangles, rays and colors, text in UTF-8, random numbers, flags, enums with names, and more helpers.

### Lua

- LuaJIT for everything that is data or changes often. C++ reads tables with checks, and a mistake names its file, line and key.
- Files load again as soon as they change, while the game runs.
- One call lets a function think for all enemies: 1,000 of them take about 0.01 ms.
- An error never stops the game.

### Helpers for top-down games

- The ground as a field of heights: the height and slope at every place, what the cursor points at, craters, and rooms made of models.
- Who is near: circles, rectangles, beams and the nearest one, among 10,000 things that move.
- Crowds that push each other apart, slide along walls and come to rest.
- A camera that follows, turns, zooms, shakes and stays in the map, the same at every frame rate.
- Smooth approach, easing curves, and random numbers that are the same on every system.

### Files and mods

- One tree of files for everybody. The engine, the game, its DLC and the mods of the player lie on each other in it, as folders or zip files.
- A mod replaces files, or changes what they have made with a few lines of Lua. Many mods can change the same weapon.
- A broken mod never stops the game: it counts as if it was not there, and the message names the mod, the file and the line.

### Models and pictures

- glTF, PNG and JPEG files are cooked into what a graphics card reads: compressed pictures with all their mips, meshes with levels of detail, skeletons, sampled clips and materials.
- Every build cooks what has changed. A game with thousands of files where nothing has changed takes a few hundredths of a second.
- <code>MLECook check</code> finds names of files, clips and models in Lua files that do not exist.

### Assets

- Models, clips and pictures by the names of their files, from any thread. Jobs load them, and until one is ready a stand-in is shown, so no code has to wait or to ask.
- The size of a model, its sockets and joints, and the length and events of a clip are known at once, because the rules of a game need them.
- The same content is only once on the card, whatever file it is in. What nobody uses any more stays until something else needs its memory.
- Groups for loading screens, with their progress and the names that lead to nothing. A layer starts when everything that it waits for is there.
- Materials from models, or from Lua files that change one of these: <code>return { from = "goblins/Pack1.glb#Body", tint = "red300" }</code>. A shader of the game adds parameters of its own.
- A changed material or shader parameter is in the running game after half a second, and a changed model or picture as soon as it is cooked. With a mistake in it, the old one stays.
- Mods bring plain glTF and PNG files. They are cooked once, in the background, and kept in the folder of the player.
- When the memory of the graphics card is full, the pictures that nobody has seen for the longest time get smaller. <code>assets.list</code> says what is loaded, how large it is, and who has asked for it.

### Graphics

- Vulkan 1.3 with one queue for graphics and compute, and a second one for uploads on cards that have it.
- A frame is a list of passes that say what they read and write. Barriers, memory for images, and times on the card come by themselves, passes that nobody needs are left out, and debug builds check the barriers against what the passes say. <code>graph.show Bloom:2</code> shows any image of the frame in the window, here its third mip, and <code>graph.dump</code> writes the passes into the log.
- The window goes on whatever happens to it: other sizes, minimised, another setting for <code>gfx.vsync</code>. Uploads go on too, and the same frames run without a window for tests.
- Memory for each frame, and images and buffers that any thread can destroy at any time.
- Uploads from any thread and of any size, while frames run.
- Shaders read images by their numbers and buffers by their addresses, so nothing has to be bound for a single draw. A struct for both C++ and shaders is written once.
- Shaders are compiled to pipelines in the background. A mod can replace them, and the one of the game stands in for a broken one.
- A shader that changes is compiled again while the game runs, also when it only includes a changed file. With a mistake in it the old one stays, and the message has the file and the line.
- Light for worlds that are seen from above: a sun with soft shadows that do not swim when the camera moves or turns around, up to 256 lamps in a picture, and light from sky and ground. All of it has one unit: with the power 1, a white card is as bright as something that glows with 1. Water, grass and smoke of a game include <code>mle/light.glsl</code> and get the same light as everything else.
- Checks of the graphics card with clear messages for players, and a report for support. When a card stops working, the log says in which pass, if the driver can tell.

### Window and input

- An SDL3 window that remembers its display, size and mode, and counts in pixels on every display.
- Keyboard, mouse and gamepads as one list of events for each update, with names for settings (<code>pad:lstick</code>) and labels for the player (<code>Cross</code>).
- Actions like <code>game.dash</code> with their keys in a Lua file, and contexts that decide who gets a key: the game, a menu, a vehicle.
- Everything for a settings screen where the player changes the keys, in C++ and in Lua.
- <code>input.record</code> and <code>input.replay</code> play a session again, update by update.
- The text of an input field with selection, undo, clipboard and input methods, for characters of all languages.

### Sound

- A game only names what happens. Lua files say what that sounds like, and can change while the game runs.
- Made for hordes: hundreds of hits become a few sounds, and the most important ones are heard. Loudness and sides fit a camera that looks down.
- Music of any length with stems for every mood, and changes on the bar.
- Buses with volumes for the player, ducking, low pass and pause, and a limiter. Without a sound card the game runs in silence.
- WAV, FLAC, MP3, OGG and an own format, exact or five times smaller.

### Tests

- <code>Unit</code> tests for the logic, which need no window, graphics card or sound card, and <code>Engine</code> tests that start the whole engine.
- <code>tests/EngineTest.h</code> plays a game without a window and faster than in real time: open a layer, press keys, run 600 frames, look what has happened, and compare the picture with a file.
- <code>Gpu</code> tests for the graphics code. They need no window, run on a software driver too, and every message of the Vulkan validation layer is a failure.
- <code>Stress</code> tests with thousands of damaged files, with many threads, and with times to look at.
- A small <code>Game</code> that is built and installed like every other one.
- <code>Listen song.flac</code> plays your own music in both sound formats at once, and Enter changes between them. It also writes both as WAV files.

## Building

You need Git, CMake 3.25 or newer, Ninja, Clang 19 or newer and the Vulkan SDK (for <code>glslangValidator</code> and the validation layer). Linux also needs GNU Make for LuaJIT and the [development packages for SDL](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md#build-dependencies); Windows needs Visual Studio with the C++ workload.

### Linux

~~~bash
git clone --recursive https://github.com/MaxMFonseca/MLE.git
cd MLE
source scripts/envsetup.sh
mle_test
~~~

<code>mle_test</code> configures, builds and runs every test, and fails when one of them fails. <code>mle_help</code> lists the other commands. They are thin wrappers, so plain CMake works just as well:

~~~bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
~~~

### Windows

~~~powershell
powershell -ExecutionPolicy Bypass -File scripts\windows.ps1 -Action Test
~~~

The script fetches the submodules, builds and runs the tests.

### Presets

| Preset | For |
|---|---|
| <code>debug</code> | Stepping through code |
| <code>dev</code> | Daily work: optimised, asserts on |
| <code>release</code> | What players get |
| <code>asan</code> | Memory errors and undefined behaviour |
| <code>tsan</code> | Data races, for the tests that need no window |

## Running

A room full of skeletons, lit by its fires. W A S D to walk, the mouse to aim and strike, Space to dash:

~~~bash
mle_run -n Arena
~~~

The player, the enemies and the waves are in <code>samples/Arena/res/rules.lua</code>, and everything in the room is in <code>room.lua</code>. Change them while it runs.

<code>mle_run</code> starts a program. Arguments after <code>--</code> go to it:

~~~bash
mle_run -n Unit -- '--gtest_filter=Justify*'
~~~

Settings and commands are given the same way:

~~~bash
mle_run -n MyGame -- --log.level.stdout debug --lua "1 + 2"
~~~

On a computer without a graphics card, <code>--gpu.software</code> lets the processor draw, which is very slow.

Settings, saves, logs and crash reports are in one user folder. Programs started by <code>mle_run</code> use <code>build/&lt;preset&gt;/user</code>. A game started by a player uses the folder of the system, for example <code>~/.local/share/&lt;org&gt;/&lt;name&gt;</code> or <code>%APPDATA%\&lt;org&gt;\&lt;name&gt;</code>. The environment variable <code>MLE_USER_DIR</code> replaces it.

## Using MLE in a game

Add MLE as a submodule in <code>external/MLE</code>. The game needs a <code>CMakePresets.json</code>, which brings the presets and the compiler:

~~~json
{ "version": 6, "include": ["external/MLE/CMakePresets.json"] }
~~~

and in its <code>CMakeLists.txt</code>:

~~~cmake
add_subdirectory(external/MLE)
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp")
mle_add_game(MyGame SOURCES ${sources} RES res)
~~~

<code>mle_add_game</code> links the engine, compiles the shaders and cooks the models and pictures below <code>res</code>, and writes a <code>layers.txt</code> next to the executable, which is <code>build/&lt;preset&gt;/bin/MyGame/MyGame</code>. It says where the files are, so nothing is copied, and a changed file is in the running game after half a second, a model or picture after the next build. A folder for players: <code>cmake --install build/release --prefix MyGame-1.0</code>. The commands above work there too, after <code>source external/MLE/scripts/envsetup.sh</code> (<code>mle_test</code> once the game has tests). The whole <code>main</code> is:

~~~cpp
#include "mle/Engine.h"

int main(int argc, char** argv) {
    return mle::run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<MyLayer>(); });
}
~~~

### Layers

A game is made of layers: the menu, the world, and on top of it a pause menu.

~~~cpp
class World final : public Layer {
  public:
    Result load(Loading& loading) override;       // The slow part, on a worker: files, maps
    Result start() override;
    void stop() override;
    void simulate(const Step& step) override;     // Always 1/60 s of the game, 0 to 4 times in each turn of the main loop
    void update(const FrameTime& time) override;  // Once in each turn and in real time: the camera, menus
    void draw(FramePacket& packet) override;      // What the render thread needs for the picture
};

Client::i().open(std::make_unique<World>(save), {.loading = std::make_unique<LoadingScreen>()});
Client::i().push(std::make_unique<PauseMenu>());  // The world stands still when its pausesGame() says so.
Client::i().clock().setSpeed(0.3F);               // Fewer steps, never shorter ones: the same input always gives the same result.
~~~

They can do this at any time, also in <code>simulate()</code>. When a layer cannot load or start, the one before it goes on, and <code>failed()</code> tells it why. A HUD or something else that belongs on top of a layer is pushed in its <code>start()</code>.

The render thread never looks into the game. It draws the newest packet, and a layer puts into it what the picture needs:

~~~cpp
void World::draw(FramePacket& packet) {
    packet.moving = true;                        // There is a picture for each one of the screen. It is packet.alpha of the way between the last two steps.
    packet.add(FogData{.height = fog_height_});  // A value of the game, one of each type
    packet.reuse<GrassData>().blades = blades_;  // The same without new memory in every frame
    packet.draw(fog_, PassPlace::BEFORE_UI);     // A GamePass of this layer
}

bursts_.send(Burst{.pos = pos});  // A PacketQueue<Burst>, for what happens only once: packets can be skipped, and this arrives.
~~~

A <code>GamePass</code> is what a game draws by itself. It runs on the render thread:

~~~cpp
void Fog::add(Graph& g, const FramePacket& packet, GraphImage target) {
    const f32 height = packet.find<FogData>()->height;
    g.graphics("Fog").color(target, Keep{}).run([=, this](Pass& p) {
        p.bind(pipeline_, {.height = height});
        p.draw(3);
    });
}
~~~

While nobody can see the window, <code>skip()</code> runs instead of <code>add()</code>. A pass with a <code>PacketQueue</code> empties it in both.

A test looks at the picture with <code>EXPECT_PICTURE("forest/fog", 2)</code>. It compares it with <code>tests/pictures/forest/fog.png</code>, and when they differ, the message says where to find both and the difference.

The player has the settings <code>gfx.vsync</code>, <code>gfx.max_fps</code>, <code>gfx.max_fps_background</code> and <code>gfx.low_latency</code>.

### Files and mods

A file has the same name everywhere: its path below <code>res</code>, like <code>enemies/wolf.glb</code>. Upper and lower case count, also on Windows. The files of the engine start with <code>mle/</code>.

A game that wants many files of one kind collects them:

~~~lua
-- res/data.lua
return require_all("enemies")

-- res/enemies/wolf.lua
Data.enemy.wolf = { model = "enemies/wolf.glb", health = 40, sped = 5.5 }
~~~

A type of the game says which keys it has, and the engine finds the mistakes:

~~~cpp
#include <algorithm>

#include "mle/Engine.h"
#include "mle/lua/TableReader.h"

using namespace mle;

struct Enemy {
    FileName model;
    f32 health = 1.0F;
    f32 speed = 1.0F;

    void read(lua::TableReader& r) {
        r.req("model", model);
        r.req("health", health, {.min = 1});
        r.opt("speed", speed, {.min = 0});
    }
};

struct GameData {
    std::map<std::string, Enemy> enemies;

    void read(lua::TableReader& r) { r.opt("enemy", enemies); }
};

class MyLayer final : public client::Layer {
    void init() override { loadData(); }
    /// Some files have changed, and these modules have run again.
    void reload(const std::vector<std::string>& files) override {
        if (std::ranges::contains(files, "data.lua")) {
            loadData();
        }
    }
    void loadData() {
        if (const auto table_r = Client::i().lua().require("data")) {  // If not, the log says why.
            data_ = lua::read<GameData>(*table_r).value_or(GameData{});
        }
    }

    GameData data_;
};
~~~

~~~text
enemies/wolf.lua:1: enemy.wolf.sped: nothing reads this key, did you mean "speed"?
~~~

A mod is a folder or a zip file with a <code>mod.txt</code> (<code>id = bob_frost</code>) in the folder <code>mods</code> of the player. It has the same folders as the game. A file with the same name replaces the one of the game, and <code>enemies/wolf.patch.lua</code> changes it:

~~~lua
Data.enemy.wolf.health = 80
~~~

The command <code>why enemy.wolf.health</code> says which files have made a value, <code>files wolf</code> where files come from, and <code>lua &lt;code&gt;</code> runs a line of Lua. For completion and checks in an editor, add <code>res</code> of the engine to <code>Lua.workspace.library</code> of the [Lua language server](https://luals.github.io): <code>mle/types.lua</code> describes what the engine adds.

### Sound

An event says what a name in the game sounds like. Only <code>variants</code> has to be there:

~~~lua
-- audio/events.lua
return {
	["combat.enemy_hurt"] = {
		variants = { "sounds/hurt_01.wav", "sounds/hurt_02.wav" }, -- pick = "shuffle", "random" or "in_order"
		volume = { 0.9, 1.1 }, pitch = { 0.95, 1.05 },             -- a number, or two and every sound is somewhere between them
		bus = "combat", priority = 200,                            -- the highest ones are heard when the bus is full. Usually 100
		limit = { instances = 4, cooldown_ms = 40, steal = "quietest" }, -- or "oldest", or "none"
		coalesce = { window_ms = 80, gain_per_doubling = 0.08, max_gain = 1.2 }, -- many hits are one sound that is a bit louder
		spatial = { near = 6, far = 40, pan = 0.6 },               -- in meters from the place the camera looks at
		duck = { bus = "music", gain_db = -4, attack_ms = 20, release_ms = 300 },
	},
}
~~~

~~~cpp
Audio::i().setListener({.focus = player_pos, .yaw = camera_yaw});
Audio::i().play("combat.enemy_hurt", {.pos = pos, .key = enemy.kind});  // Another key is not the same hit.
beam_ = Audio::i().start("skill.beam", {.pos = pos});                    // A loop, for as long as somebody has this VoiceHnd.
~~~

A sound has its full loudness up to <code>near</code>, a quarter of its gain half the way, and none from <code>far</code> on. How far the camera is away makes no difference. A loop goes round between the loop points that a sound editor has written into a WAV file. Without them, all of the file is the loop.

Buses are a tree that ends in <code>master</code>. <code>music</code>, <code>sfx</code> and <code>ui</code> are always there:

~~~lua
-- audio/buses.lua
return {
	master = { limiter_db = -1 },
	combat = { parent = "sfx", voices = 16, gain_db = -2, volume = true },
	snapshots = { paused = { sfx = { pause = true }, music = { lowpass_hz = 900, gain_db = -6 } } }, -- Audio::i().setSnapshot("paused", true)
}
~~~

The player has a setting <code>audio.volume.&lt;bus&gt;</code> from 0 to 1 for the usual ones and for every bus with <code>volume = true</code>. Half of it sounds half as loud. <code>audio.mute_in_background</code> and <code>audio.voices</code> are settings too.

The stems of a track play together, and a state says how loud each of them is: a number, or the name of a parameter that the game sets.

~~~lua
-- audio/music.lua
return {
	forest = {
		volume = 0.7, bpm = 120, beats = 4,
		stems = { base = "music/forest_base.ogg", drums = "music/forest_drums.ogg" },
		states = { explore = { base = 1 }, fight = { base = 1, drums = "danger" } },
	},
}
~~~

~~~cpp
auto& music = Audio::i().music();
music.play("forest", {.crossfade_ms = 800, .sync = MusicSync::BAR});  // With the next bar of the music that plays now
music.setState("fight");
music.setParam("danger", 0.7F);
~~~

Scripts have the same in <code>C.audio</code>. Every mistake in the three files names its line. A sound that is missing or damaged is silent.

### Keys and buttons

A game only asks for actions. Their keys are in a Lua file. Alternatives have a comma between them, modifiers a <code>+</code>:

~~~lua
-- res/input.lua
return {
	game = {
		move = { axis2 = "w a s d, up left down right, pad:lstick", deadzone = 0.2 },
		zoom = { axis = "minus equals, wheel" },
		dash = "space, pad:a",
	},
	menu = {
		up = { "w, up, pad:lstick_up, pad:up", repeats = true },
		save = "ctrl+s",
	},
}
~~~

~~~cpp
std::ignore = Input::i().load("input");  // Mistakes are in the log, and the rest works.
game_ = Input::i().pushContext("game");  // The actions of a context work as long as somebody has its handle.

if (Input::i().action("game.dash").pressed()) {
    dash(Input::i().action("game.move").axis);
}

// Nothing below gets a key while this menu is open.
menu_ = Input::i().pushContext("menu", input::Context::EXCLUSIVE);
~~~

A key goes to the topmost context that has a binding for it. The engine has the contexts <code>ui</code> for menus and <code>engine</code> for the terminal in <code>mle/input.lua</code>, and the file of a game can replace single actions of them. Mods change keys in <code>input.patch.lua</code>. Each action is a setting that the player can change: <code>input.game.dash = enter, pad:b</code>. <code>Input::capture()</code> waits for the next key, <code>bindings()</code>, <code>rebind()</code>, <code>conflicts()</code> and <code>reset()</code> are for the rest of such a screen, and scripts have the same functions in <code>C.input</code>.

### Models and pictures

The build makes <code>enemies/wolf.glb.cooked</code> from <code>enemies/wolf.glb</code> in the folder <code>build/cooked</code>, which all presets share. The preset <code>release</code> compresses the pictures again with the best quality, which takes minutes for a whole game. Nobody writes that ending: for the game, both are the file <code>enemies/wolf.glb</code>. What is inside of a file has a name behind a <code>#</code>, like the clip <code>enemies/wolf.glb#Run</code>. The pictures of models are in the folder <code>shared</code> there, each one once, also when a hundred models have it.

In the engine z is up. The cooker turns models, so export them as every program does, with y up and the front along z: in the game they stand on the ground and look along -y, as in Blender.

Rules for many files are in <code>res/cook.lua</code>. For each value, the first line counts that matches a file and has it:

~~~lua
return {
    { match = "enemies/**.glb", triangles = 4000, max_texture = 1024 },
    { match = "ui/**.png", format = "rgba8", mips = false },
    { match = "terrain/*_normal.png", use = "normal" },
}
~~~

| Setting | What it does |
|---|---|
| <code>triangles</code> | The most that a mesh may have |
| <code>lods</code> | Levels of detail, 1 to 4 |
| <code>max_texture</code> | The most pixels that a side of a picture may have |
| <code>mips</code> | <code>false</code> for pictures that are always shown in their own size |
| <code>format</code> | <code>"compressed"</code>, or <code>"rgba8"</code> where one sees the blocks |
| <code>use</code> | What a picture file is for: <code>"color"</code>, <code>"normal"</code>, <code>"data"</code> or <code>"mask"</code>. In a model, its materials say this |
| <code>premultiplied</code> | <code>false</code> leaves the colors of a picture file as they are, instead of multiplying them with alpha |

A file next to a model has settings for this one only, and what the model itself cannot say:

~~~lua
-- res/enemies/wolf.glb.lua
return {
    triangles = 8000,
    clips = { Bite = { loop = false, events = { { 0.42, "bite" } } } },
    sockets = { mouth = { joint = "Head", position = { 0, 0.1, 0.2 }, rotation = { 0, 180, 0 } } },
}
~~~

A socket without a <code>joint</code> belongs to the whole model, like the tip of a sword. Its numbers are in the axes of the file, so y is up there.

The program that does it is <code>build/&lt;preset&gt;/bin/MLECook/MLECook</code>. It can do more:

~~~bash
MLECook list build/cooked/MyGame/game/enemies/wolf.glb.cooked    # clips, joints, triangles, sizes
MLECook check build/debug/bin/MyGame/layers.txt                  # names in Lua files that lead to nothing
MLECook pack res build/cooked/MyGame/game build/release/shaders/MyGame_game_shaders --out game.zip
~~~

The zip file can take the place of a folder in <code>layers.txt</code>, and has everything but the sources.

## Repository map

~~~text
src/mle/
  assets/     Models, clips, pictures and materials by name: loading, groups, memory of the card, live reload
  audio/      Events, music, buses, mixer, streams, sound files, and sound cards
  client/     Main loop, clock of the game, and layers
  cook/       Turns glTF, PNG and JPEG files into what the graphics card reads: textures, meshes, skeletons, clips
  core/       Startup, folders, files, mods, logging, crash reports, settings, saves, jobs, and profiler
  finish/     From light to the picture: bloom, exposure, grading, outlines, fog, anti-aliasing, blur
  game/       Helpers for top-down games
  gpu/        Vulkan device, memory, uploads, frames, images by number, pipelines, and the pictures of the window
  graph/      The passes of a frame: barriers, shared images, history, and times
  input/      Keyboard, mouse, gamepads, actions, recordings, and text fields
  lighting/   What surfaces look like in images, sun, lamps and sky
  lua/        LuaJIT state, reading of tables, and C++/Lua bindings
  math/       GLM-backed math and shapes
  render/     Render thread and the packets it gets
  ui/         Screens in Lua: elements, layout, data, and what mouse, keys and pad do with them
  utils/      Shared containers and utilities
  window/     SDL3 window, displays, and gamepads

tools/        MLECook, the program around src/mle/cook
res/          Lua files, shaders, fonts, and textures of the engine, all in mle/
tests/Unit/   Logic tests, no window needed
tests/Gpu/    Tests of the graphics code, no window needed
tests/Stress/ Damaged files, many threads, and times
tests/Engine/ Tests that start the engine, with and without a window
tests/pictures/ What they should draw
tests/Game/   A small game and its release
tests/Listen/ A program that plays your music in both sound formats
tests/kit/    Tools for tests: scenes with exactly known light
cmake/        Build functions: shaders, cooked files, layers, releases, LuaJIT, games
scripts/      Short commands around the CMake presets
docs/         How to write screens (ui.md), code style, and settings for Doxygen
~~~

<hr>

<p align="center">
  <img src="docs/media/gameplay.png" alt="In-game scene built alongside MLE" width="100%">
</p>

<p align="center">
  <em>Scene from the game being developed alongside MLE. Engine integration is ongoing. A Steam page is coming soon; more of the game will be shown once it is public.</em>
</p>

# MLE guide

How to build the engine and make a game with it. [Menus and HUDs](ui.md) have their own page.

## Building

You need:

- Git, CMake 3.25 or newer, and Ninja
- Clang 19 or newer
- the Vulkan SDK
- on Linux: GNU Make and the [SDL development packages](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md#build-dependencies)
- on Windows: Visual Studio with the C++ workload
- a graphics card with Vulkan 1.3

### Linux

~~~bash
git clone --recursive https://github.com/MaxMFonseca/MLE.git
cd MLE
source scripts/envsetup.sh
mle_ber -t dev -n Arena
~~~

`mle_ber` builds a program and runs it. Without `-n` it takes Showcase. `mle_run` only runs it, `mle_test` runs all tests, and `mle_help` lists the rest. They only wrap CMake, so plain `cmake --preset dev` works too.

### Windows

~~~powershell
powershell -ExecutionPolicy Bypass -File scripts\windows.ps1 -Action Run -Target Arena -Preset dev
~~~

`-Action Test` runs the tests. The `mle_` commands in the rest of this guide are for Linux. On Windows, use this script instead.

### Presets

| Preset | Use it for |
|---|---|
| `debug` | Stepping through code. The default |
| `dev` | Daily work: optimized, asserts on |
| `release` | What players get |
| `asan` | Finding memory errors and undefined behavior |
| `tsan` | Finding data races |

## Samples

**Arena** is a small game: a room full of skeletons. Walk with WASD, aim and attack with the mouse, dash with Space. The enemies are in `samples/Arena/res/rules.lua` and the room is in `room.lua`. Try changing them while it runs.

**Showcase** is a set of scenes that show what the engine can do. One of them, Swarm, is a small survival game. Press H in a scene to open a panel with its settings, or P for photo mode.

## Starting a game

Add MLE as a submodule:

~~~bash
git submodule add https://github.com/MaxMFonseca/MLE.git external/MLE
git submodule update --init --recursive
~~~

Create a `CMakePresets.json`:

~~~json
{ "version": 6, "include": ["external/MLE/CMakePresets.json"] }
~~~

And a `CMakeLists.txt`:

~~~cmake
cmake_minimum_required(VERSION 3.25)
project(MyGame CXX C)

add_subdirectory(external/MLE)
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp")
mle_add_game(MyGame SOURCES ${sources} RES res)
~~~

Code goes in `src`, everything else in `res`. File names are always the path below `res`, like `enemies/wolf.glb`. Case matters, even on Windows.

This `src/main.cpp` shows an animated wolf next to an orange lamp:

~~~cpp
#include "mle/Engine.h"
#include "mle/game/TopDownCamera.h"
#include "mle/scene/Scene.h"

using namespace mle;

class World final : public Layer {
  public:
    Result start() override {
        wolf_ = Assets::i().model("enemies/wolf.glb");
        run_ = Assets::i().clip("enemies/wolf.glb#Run");
        return Result::OK;
    }
    void simulate(const Step& step) override {
        anim_.play(run_);
        anim_.advance(step.dt);
        view_.follow({0, 0, 1});
        view_.update(step.dt);
        camera_.move(view_.camera());
    }
    void draw(FramePacket& packet) override {
        auto& view = packet.reuse<SceneView>();
        view.camera = camera_;
        view.models = {{.model = wolf_, .anim = anim_}};
        view.lamps = {{.pos = {1, -1, 2}, .color = Color{"#ff8030"}, .power = 3}};
        packet.draw(scene_, PassPlace::BEFORE_UI);
        packet.moving = true;  // Draw at the full frame rate
    }

  private:
    ModelHnd wolf_;
    ClipHnd run_;
    AnimPlayer anim_;
    TopDownCamera view_{{.distance = 8}};
    Moving<Camera> camera_;
    Scene scene_;
};

int main(int argc, char** argv) {
    return run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<World>(); });
}
~~~

One unit is one meter, and z is up. `Assets::i()` is the engine's one instance of `Assets`, and the other systems work the same way.

Build and run it with the commands from above:

~~~bash
source external/MLE/scripts/envsetup.sh
mle_ber -t dev -n MyGame
~~~

To make a folder you can give to players:

~~~bash
mle_build -t release
cmake --install build/release --prefix MyGame-1.0
~~~

For a complete game with enemies, input and a HUD, read `samples/Arena/src`.

## Layers

`World` above is a layer. A game is a stack of them: the world, and a pause menu on top. These are the functions you can override:

~~~cpp
class World final : public Layer {
  public:
    Result load(Loading& loading) override;       // Slow work, on another thread
    Result start() override;
    void stop() override;
    void simulate(const Step& step) override;     // Game rules, always in steps of 1/60 s
    void update(const FrameTime& time) override;  // Once per frame: camera, menus
    void draw(FramePacket& packet) override;      // Hands the renderer what it needs
};

Client::i().open(std::make_unique<World>(save), {.loading = std::make_unique<LoadingScreen>()});
Client::i().push(std::make_unique<PauseMenu>());
Client::i().clock().setSpeed(0.3F);  // Slow motion
~~~

`open()` replaces all layers and `push()` adds one on top. While the new layer loads, players see the loading screen, or the old layers if there is none.

An open menu takes the input, but the game goes on. To pause it, push a layer that returns true from `pausesGame()`.

## Drawing something of your own

`Scene` draws models, lamps, particles and fog. For anything else, write a `GamePass`.

The renderer runs on its own thread and never touches your game, so `draw()` puts a copy of everything it needs into the packet:

~~~cpp
void World::draw(FramePacket& packet) {
    packet.add(FogData{.height = fog_height_});  // Any struct of yours
    packet.draw(fog_, PassPlace::BEFORE_UI);     // Your GamePass
}

void Fog::add(Graph& g, const FramePacket& packet, GraphImage target) {
    const f32 height = packet.find<FogData>()->height;
    g.graphics("Fog").color(target, Keep{}).run([=, this](Pass& p) {
        p.bind(pipeline_, {.height = height});
        p.draw(3);
    });
}
~~~

You only say what a pass reads and writes. The engine takes care of barriers and memory. Shaders are GLSL files in `res/shaders`, and `samples/Showcase/src/ShowPass.cpp` is a complete example.

A packet can be skipped when a newer one is ready. For things that must arrive, like a burst of particles, use a `PacketQueue`.

## Crowds

These helpers do the work for large groups. They are in `src/mle/game`, and each header has an example:

- `PathGrid` finds ways around obstacles.
- `separate()` moves a crowd without overlaps and stops it at walls.
- `SpatialGrid` finds who is near a point or in the way of an arrow.

For entities, [EnTT](https://github.com/skypjack/entt) comes with MLE. Include `<entt/entt.hpp>` and use it as you like. The engine doesn't expect you to.

Swarm uses all of this together. Its rules are in `samples/Showcase/src/Fight.cpp`.

## Game data

Put your data in Lua files. Each file adds to the global table `Data`, and `require_all` runs a whole folder and returns the result:

~~~lua
-- res/data.lua
return require_all("enemies")

-- res/enemies/wolf.lua
Data.enemy.wolf = { model = "enemies/wolf.glb", health = 40, speed = 5.5 }
~~~

In C++, a struct says which keys it expects:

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

class MyLayer final : public Layer {
  public:
    Result start() override {
        loadData();
        return Result::OK;
    }
    void reload(const std::vector<std::string>& files) override {  // Files have changed
        if (std::ranges::contains(files, "data.lua")) {
            loadData();
        }
    }

  private:
    void loadData() {
        if (const auto table_r = Client::i().lua().require("data")) {
            if (auto data_r = lua::read<GameData>(*table_r)) {
                data_ = std::move(*data_r);
            }
        }
    }

    GameData data_;
};
~~~

`reload()` gets the changed file and every Lua file that depends on it, so checking for `data.lua` is enough.

If you misspell a key, the log tells you:

~~~text
enemies/wolf.lua:1: enemy.wolf.sped: nothing reads this key, did you mean "speed"?
~~~

For completion in your editor, add the engine's `res` folder to `Lua.workspace.library` of the [Lua language server](https://luals.github.io).

## Mods

A mod is a folder or zip file in the `mods` folder, which is next to the [settings](#settings-saves-and-logs). It needs a `mod.txt`:

~~~text
id = bob_frost
name = Frost Weapons
version = 1.0
~~~

The rest is laid out like the `res` folder of the game. There are two ways to change something:

- **Replace a file** by using the same name. This works for everything, including sounds and shaders.
- **Patch a Lua file** by adding `.patch` to its name. Patches only change what they mention, so several mods can patch the same file:

~~~lua
-- enemies/wolf.patch.lua
Data.enemy.wolf.health = 80
~~~

Mods don't need any tools. Plain glTF and PNG files work.

A broken file is skipped, and the log says which mod, file and line. To see which files set a value, start the game with `--why enemy.wolf.health`.

`samples/Showcase/example_mod` is a small mod to start from.

## Models and textures

Put glTF, PNG and JPEG files in `res`. The build converts them for the graphics card (we call that cooking), and you keep using the original names.

Export models with y up, as usual. The engine turns them.

You can set limits for many files at once in `res/cook.lua`. If several lines set the same thing for a file, the first one wins:

~~~lua
return {
    { match = "enemies/**.glb", triangles = 4000, max_texture = 1024 },
    { match = "ui/**.png", format = "rgba8", mips = false },
    { match = "terrain/*_normal.png", use = "normal" },
}
~~~

| Setting | What it does |
|---|---|
| `triangles` | Maximum triangles per mesh |
| `lods` | Levels of detail, 1 to 4 |
| `max_texture` | Maximum texture size in pixels |
| `mips` | `false` for images that are always shown at their own size |
| `format` | `"compressed"`, or `"rgba8"` if compression is visible |
| `use` | `"color"`, `"normal"`, `"data"` or `"mask"`. Models set this through their materials |
| `premultiplied` | `false` keeps the colors as they are instead of multiplying them with alpha |

Settings for a single model go in a file next to it. This is also where you add animation events, and sockets, which are places to attach things:

~~~lua
-- res/enemies/wolf.glb.lua
return {
    triangles = 8000,
    clips = { Bite = { loop = false, events = { { 0.42, "bite" } } } },
    sockets = { mouth = { joint = "Head", position = { 0, 0.1, 0.2 }, rotation = { 0, 180, 0 } } },
}
~~~

Socket positions use the axes of the model file, so y is up there.

To find file names in your Lua files that don't exist, run this:

~~~bash
build/dev/bin/MLECook/MLECook check build/dev/bin/MyGame/layers.txt
~~~

## Sound

Your code says what happened, and a Lua file decides how it sounds. Only `variants` is required:

~~~lua
-- audio/events.lua
return {
	["combat.enemy_hurt"] = {
		variants = { "sounds/hurt_01.wav", "sounds/hurt_02.wav" },
		volume = { 0.9, 1.1 }, pitch = { 0.95, 1.05 },                           -- random between the two
		bus = "combat", priority = 200,                                          -- default is 100
		limit = { instances = 4, cooldown_ms = 40, steal = "quietest" },         -- when there are too many, the quietest one stops
		coalesce = { window_ms = 80, gain_per_doubling = 0.08, max_gain = 1.2 }, -- many hits at once become one louder sound
		spatial = { near = 6, far = 40, pan = 0.6 },                             -- in meters
		duck = { bus = "music", gain_db = -4, attack_ms = 20, release_ms = 300 }, -- makes the music quieter for a moment
	},
}
~~~

~~~cpp
Audio::i().setListener({.focus = player_pos, .yaw = camera_yaw});
Audio::i().play("combat.enemy_hurt", {.pos = pos, .key = enemy.kind});
beam_ = Audio::i().start("skill.beam", {.pos = pos});  // Loops until beam_, a VoiceHnd, is gone
~~~

You can use WAV, FLAC, MP3 and OGG files.

### Buses

`master`, `music`, `sfx` and `ui` always exist. Add your own like this:

~~~lua
-- audio/buses.lua
return {
	master = { limiter_db = -1 },
	combat = { parent = "sfx", voices = 16, gain_db = -2, volume = true },
	snapshots = { paused = { sfx = { pause = true }, music = { lowpass_hz = 900, gain_db = -6 } } },
}
~~~

With `volume = true`, players get a volume setting for the bus. A snapshot changes several buses at once: `Audio::i().setSnapshot("paused", true)`.

### Music

A track can have several stems that play together. States set how loud each one is, either with a number or with a parameter that you change from C++:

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
music.play("forest", {.crossfade_ms = 800, .sync = MusicSync::BAR});  // Starts on the next bar
music.setState("fight");
music.setParam("danger", 0.7F);
~~~

## Input

Keys are set in a Lua file, and your code only knows actions. Use a comma for alternatives and `+` for combinations. The four keys of an `axis2` are up, left, down and right.

~~~lua
-- res/input.lua
return {
	game = {
		move = { axis2 = "w a s d, up left down right, pad:lstick", deadzone = 0.2 },
		zoom = { axis = "minus equals, wheel" },
		dash = "space, pad:a",
	},
	boat = {
		row = { "space, pad:a", repeats = true },
		leave = "ctrl+e",
	},
}
~~~

~~~cpp
std::ignore = Input::i().load("input");
game_ = Input::i().pushContext("game");  // Active until game_, an input::ContextHnd, is gone

if (Input::i().action("game.dash").pressed()) {
    dash(Input::i().action("game.move").axis);
}

boat_ = Input::i().pushContext("boat", input::Context::EXCLUSIVE);  // Blocks the contexts below it
~~~

The engine's [settings page](ui.md#ready-made-components) lets players rebind buttons. For an `axis` or `axis2`, call `Input::i().rebind()` yourself.

## Testing a game

With `tests/EngineTest.h` from MLE you can test a game without a window: open a layer, press keys, run some frames and check the result. `tests/Arena` shows how. Screens have [tests of their own](ui.md#tests).

## Commands and settings

Pass commands and settings when you start a game:

~~~bash
mle_run -t dev -n MyGame -- --log.level.stdout debug --lua "1 + 2"
~~~

From C++ you can run them at any time with `Console::i().run("assets.list")`.

| Command | What it does |
|---|---|
| `lua <code>` | Runs a line of Lua |
| `why <value>` | Shows which files set a value |
| `files <text>` | Shows where files come from |
| `assets.list` | Lists loaded assets and their size |
| `graph.dump` | Logs the render passes of the next frame |
| `perf.capture <frames>` | Records some frames for [ui.perfetto.dev](https://ui.perfetto.dev) |
| `input.record <name>`, `input.replay <name>` | Records your input and plays it back |

A few useful settings: `gfx.vsync`, `gfx.max_fps`, `gfx.indirect_light`, `graph.show` to look at any image of the frame, and `gpu.software` to run without a graphics card (very slow).

### Settings, saves and logs

While you develop, they are in `build/<preset>/user`. On a player's computer they are in `~/.local/share/<org>/<name>` or `%APPDATA%\<org>\<name>`.

## Where things are

If you want to change the engine itself, read the [code style](style.md) first.

~~~text
src/mle/
  assets/     Loading models, clips, textures and materials
  audio/      Sound and music
  client/     Main loop and layers
  cook/       Converting models and textures
  core/       Files, mods, logs, settings, saves, jobs, profiler
  effects/    Particles
  finish/     Bloom, exposure, color grading, outlines, anti-aliasing
  game/       Crowds, pathfinding, camera, clock
  gpu/        Vulkan
  graph/      Render graph
  input/      Keyboard, mouse, gamepad, actions
  lighting/   Radiance Cascades, sun, lamps, shadows, fog
  lua/        LuaJIT and bindings
  math/       Vectors and shapes
  net/        Multiplayer
  render/     Render thread and frame packets
  scene/      Drawing the 3D world
  server/     Game servers without a window
  ui/         Menus and HUDs
  utils/      Containers and helpers
  window/     Window and displays

res/mle/      The engine's own Lua files, shaders and fonts
samples/      Arena and Showcase
tests/        Unit, Gpu, Engine and Stress tests
tools/        MLECook, the asset converter
cmake/        Build functions like mle_add_game
~~~

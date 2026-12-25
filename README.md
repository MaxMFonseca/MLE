<p align="center">
  <img src="res/mle/textures/mle.png" alt="MLE" width="400">
</p>

<p align="center">
  A C++23 game engine built around Vulkan, Lua, and a game in progress.
</p>

## Project status

> MLE is under active development. It is not a finished engine, a stable SDK, or a drop-in framework yet.

The whole engine is being reworked for top-down 3D games with many enemies on ordinary desktop hardware: a renderer built around Radiance Cascades for its global light, a new UI, and tools that prepare the assets of a game. The old renderer, UI and model code are gone already. Until the new ones are here, a game shows an empty window.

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
- A profiler: <code>perf.capture 300</code> records the next frames for [ui.perfetto.dev](https://ui.perfetto.dev).
- Vectors, rectangles, rays and colors, text in UTF-8, random numbers, flags, enums with names, and more helpers.

### Lua

- LuaJIT for everything that is data or changes often. C++ reads tables with checks, and a mistake names its file, line and key.
- Files load again as soon as they change, while the game runs.
- An error never stops the game.

### Files and mods

- One tree of files for everybody. The engine, the game, its DLC and the mods of the player lie on each other in it, as folders or zip files.
- A mod replaces files, or changes what they have made with a few lines of Lua. Many mods can change the same weapon.
- A broken mod never stops the game: it counts as if it was not there, and the message names the mod, the file and the line.

### Graphics

- Vulkan 1.3 with one queue for graphics and compute, and a second one for uploads on cards that have it.
- Memory for each frame, and images and buffers that any thread can destroy at any time.
- Uploads from any thread and of any size, while frames run.
- Checks of the graphics card with clear messages for players, and a report for support.

### Window, input and audio

- SDL3 window, keyboard, mouse and text input.
- OpenAL audio on its own thread: one-shot sounds with priorities, streams with fades, and eight volume buses.

### Tests

- <code>Unit</code> tests for the logic, which need no window or graphics card, and <code>Engine</code> tests that start the whole engine.
- <code>Gpu</code> tests for the graphics code. They need no window, run on a software driver too, and every message of the Vulkan validation layer is a failure.
- <code>Stress</code> tests with thousands of damaged files, with many threads, and with times to look at.
- A small <code>Game</code> that is built and installed like every other one.

## Building

You need Git, CMake 3.25 or newer, Ninja, Clang 19 or newer, the Vulkan SDK (for <code>glslangValidator</code> and the validation layer) and OpenAL. Linux also needs GNU Make for LuaJIT and the [development packages for SDL](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md#build-dependencies); Windows needs Visual Studio with the C++ workload.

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

The script fetches the submodules, gets OpenAL through vcpkg, builds and runs the tests.

### Presets

| Preset | For |
|---|---|
| <code>debug</code> | Stepping through code |
| <code>dev</code> | Daily work: optimised, asserts on |
| <code>release</code> | What players get |
| <code>asan</code> | Memory errors and undefined behaviour |
| <code>tsan</code> | Data races, for the tests that need no window |

## Running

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

<code>mle_add_game</code> links the engine, compiles the shaders below <code>res</code> and writes a <code>layers.txt</code> next to the executable, which is <code>build/&lt;preset&gt;/bin/MyGame/MyGame</code>. It says where the files are, so nothing is copied, and a changed file is in the running game after half a second. A folder for players: <code>cmake --install build/release --prefix MyGame-1.0</code>. The commands above work there too, after <code>source external/MLE/scripts/envsetup.sh</code> (<code>mle_test</code> once the game has tests). The whole <code>main</code> is:

~~~cpp
#include "mle/Engine.h"

int main(int argc, char** argv) {
    return mle::run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<MyLayer>(); });
}
~~~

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

## Repository map

~~~text
src/mle/
  audio/      OpenAL playback, streaming, buses, and voice allocation
  client/     Main loop and game layers
  core/       Startup, folders, files, mods, logging, crash reports, settings, saves, jobs, and profiler
  gpu/        Vulkan device, memory, uploads, and frames
  lua/        LuaJIT state, reading of tables, and C++/Lua bindings
  math/       GLM-backed math and shapes
  utils/      Shared containers and utilities
  window/     SDL3 window, input, and text handling

res/          Lua files, fonts, and textures of the engine, all in mle/
tests/Unit/   Logic tests, no window needed
tests/Gpu/    Tests of the graphics code, no window needed
tests/Stress/ Damaged files, many threads, and times
tests/Engine/ Tests that start the engine
tests/Game/   A small game and its release
cmake/        Build functions: shaders, layers, releases, LuaJIT, games
scripts/      Short commands around the CMake presets
docs/         Code style, and settings for Doxygen
~~~

<hr>

<p align="center">
  <img src="docs/media/gameplay.png" alt="In-game scene built alongside MLE" width="100%">
</p>

<p align="center">
  <em>Scene from the game being developed alongside MLE. Engine integration is ongoing. A Steam page is coming soon; more of the game will be shown once it is public.</em>
</p>

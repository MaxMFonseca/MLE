<p align="center">
  <img src="res/textures/mle.png" alt="MLE" width="400">
</p>

<p align="center">
  A C++23 game engine built around Vulkan, Lua, and tools that grow out of a game in progress.
</p>

## Project status

> MLE is under active development. It is not a finished engine, a stable SDK, or a drop-in framework yet.

Most features are being built alongside a game rather than in isolation. Some systems already live in the engine, while others still sit on the game or test-client side until their shape is proven. They will move into MLE over time. Expect APIs, resource formats, and project layout to change.

Everything is being reworked at the moment. Nothing stays compatible with older versions, and a game should pin the commit it builds against.

Linux is the main development platform. Windows is supported through Clang and the same CMake build.

## In motion

### Model tests

<https://github.com/user-attachments/assets/ae60b8b8-0e75-4497-9bf5-92e2ad5f9415>

Interactive model viewer exercising glTF loading, skinned animation, cubemap backgrounds, camera controls, and multiple rendering modes.

### UI tests

<https://github.com/user-attachments/assets/9d4125bd-5d11-46eb-9f94-4d2127072869>

Interactive gallery for layout, scrolling, forms, popups, sprites, nine-slice panels, reusable Lua components, and native UI animation.

## What exists today

### Rendering

- Vulkan renderer using dynamic rendering.
- Swapchain and frame lifecycle management.
- Graphics, compute, and transfer queue support.
- Command pools, synchronization helpers, frame-local buffers, and deferred GPU-resource deletion.
- VMA-backed image and buffer wrappers with explicit layouts and queue ownership.
- SPIR-V shader loading and reflection for vertex inputs, descriptor sets, and push constants.
- Graphics and compute pipeline creation with shader and pipeline caches.
- Push descriptors, descriptor sets, push constants, indexed drawing, instancing, and compute dispatch.
- Off-screen render targets plus image copy, blit, blend, and composition operations.
- Texture, font, shader, pipeline, mesh, skeleton, and animation caches.
- Texture atlases and SDF font rendering.
- Asynchronous asset upload paths.
- Cubemap image loading and skybox rendering.
- HDR rendering, tonemapping, and presentation color correction.

### Models and animation

- glTF 2.0 loading through tinygltf.
- Static and skinned meshes.
- Color and textured PBR vertex formats.
- Materials with base color, emissive, metallic, and roughness data.
- Skeletons, skin bindings, animation clips, and animation evaluation.
- Model and animation resource selectors used by the interactive test client.
- Model-test render modes: PBR, cartoon, wireframe, normals, albedo, hologram, and flat projection.
- Orbit, pan, and zoom camera controls in the model test.
- Runtime cubemap background selection.

### Lua UI

- Retained-mode UI backed by EnTT entities and described in Lua tables.
- Named children, reusable styles, component composition, tags, IDs, and per-element state/functions.
- Vertical, horizontal, reversed, wrapping, packed, and free-position layouts.
- Pixel, relative, flexible, fit-content, anchor, margin, padding, border, origin, and sibling-dependent bounds.
- Scrollable containers, scroll state, clipping, and optional parent-scissor escape.
- Solid backgrounds, rounded borders, sprites, atlas UV regions, nine-slice panels, and render-image elements.
- SDF text with wrapping, justification, color, borders, placeholders, and visible-character control.
- Single-line and multiline text input, focus management, selection/caret display, submit/change callbacks, and programmatic input operations.
- Mouse, keyboard, hover, and scroll handlers.
- Create, update, destroy, resize, and custom event callbacks.
- Native tween tracks for scale, position, size, and color.
- Sprite-sheet and typewriter animation.
- Compute blur and custom Lua-configured shaders.
- Reusable Lua components including color picker, range slider, progress bars, filterable lists, dropdown selectors, carousel selector, multipanel, and scrollbars.
- Built-in performance and terminal debug layers.
- Interactive UI pages for animation, forms, inventory, popups, scrolling, filtering, sprites, and nine-slice rendering.

### Audio

- OpenAL audio engine running through a command mailbox.
- WAV loading through dr_libs.
- One-shot playback with priority-based voice allocation.
- Fixed stream slots, grouped stream startup, looping, pause, resume, stop, and stop-all commands.
- Per-stream volume and pitch changes.
- Start offsets, bounded durations, fade-in, and fade-out.
- Eight volume buses with voice limits and protection policies.
- Spatial and non-spatial source-state handling.
- Lua bindings and an interactive audio test layer.

Listener and distance-control commands exist but are not complete yet; 3D audio should be treated as unfinished.

### Runtime and platform

- SDL3 window creation and event handling.
- Keyboard and mouse input with prioritized listeners.
- Text-input routing and focus-aware key handling.
- Resize and close events.
- Layer-based client loop with game and debug-layer composition.
- LuaJIT runtime with sol2 bindings for engine, math, UI, input, and audio data.
- C++23 core with exceptions and RTTI disabled.
- <code>Result</code>/<code>Expected</code>-based error handling.
- Logs in the terminal and in files, crash reports with a stack trace, and assertions.
- Settings and console commands, from the settings file, the command line or the in-game terminal.
- Save files with a checksum and a backup.
- Services that start and stop in a fixed order, so a program can start the engine more than once.
- A job system for all processor cores, and queues between threads.
- A profiler: F3 shows it, and <code>perf.capture 300</code> records the next frames for [ui.perfetto.dev](https://ui.perfetto.dev).
- GLM-backed 2D/3D math, rectangles, ray tests, and Lua conversion.
- UTF-8/UTF-32 conversion.
- General utilities for colors, RNG, file access, flags, events, ECS helpers, and rectangle packing.

### Tests, tools, and documentation

- <code>Unit</code> tests for the logic, which need no window or graphics card, and <code>Engine</code> tests that start the whole engine.
- Interactive Client with Model, UI, and Audio test layers.
- Shaders, LuaJIT and resources are handled by the CMake build.
- Doxygen generation support.
- <code>MLECubes</code>, an early voxel-asset tool under <code>tools/</code>.

## Building

You need Git, CMake 3.25 or newer, Ninja, Clang 19 or newer, the Vulkan SDK (with <code>glslangValidator</code> and VMA) and OpenAL. Linux also needs GNU Make for LuaJIT and the [development packages for SDL](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md#build-dependencies); Windows needs Visual Studio with the C++ workload.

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
| <code>tsan</code> | Data races, for the <code>Unit</code> tests |

## Running

The Client opens a menu for Model Test, UI Test and Audio Test:

~~~bash
mle_ber -n Client -t dev
~~~

Arguments after <code>--</code> go to the program:

~~~bash
mle_run -n Unit -- '--gtest_filter=Justify*'
~~~

Settings are given the same way. <code>help</code> in the terminal lists them:

~~~bash
mle_run -- --log.level.stdout debug --renderer.target_fps 144
~~~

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

<code>mle_add_game</code> links the engine, compiles the shaders in <code>res/shaders</code> and places the resources next to the executable, which is <code>build/&lt;preset&gt;/bin/MyGame/MyGame</code>. The commands above work there too, after <code>source external/MLE/scripts/envsetup.sh</code>. The whole <code>main</code> is:

~~~cpp
#include "mle/Engine.h"

int main(int argc, char** argv) {
    return mle::run({.argc = argc, .argv = argv, .org = "Me", .name = "MyGame"}, [] { return std::make_unique<MyLayer>(); });
}
~~~

## Repository map

~~~text
src/mle/
  audio/      OpenAL playback, streaming, buses, and voice allocation
  client/     Application loop and composited layers
  core/       Startup, folders, logging, crash reports, settings, saves, jobs, and profiler
  lua/        LuaJIT state and C++/Lua bindings
  math/       GLM-backed math and shapes
  renderer/   Vulkan resources, pipelines, caches, models, and frames
  ui/         EnTT-backed Lua UI
  utils/      Shared containers and utilities
  window/     SDL3 window, input, and text handling

res/          Engine shaders, Lua, models, fonts, textures, and sounds
tests/Unit/   Logic tests, no window needed
tests/Engine/ Tests that start the engine
tests/Client/ Interactive engine test application
tools/        Engine-based tools
cmake/        Build functions: shaders, resources, LuaJIT, games
scripts/      Short commands around the CMake presets
~~~

<hr>

<p align="center">
  <img src="docs/media/gameplay.png" alt="In-game scene built alongside MLE" width="100%">
</p>

<p align="center">
  <em>Scene from the game being developed alongside MLE. Engine integration is ongoing. A Steam page is coming soon; more of the game will be shown once it is public.</em>
</p>

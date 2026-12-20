<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="res/mle/textures/mle.png">
    <img src="docs/media/logo_light.png" alt="MLE" width="320">
  </picture>
</p>

<p align="center">
  <b>A game engine for top-down 3D games with hundreds of enemies, real-time global illumination and modding built in.</b><br>
  C++23 · Vulkan · Lua · EnTT
</p>

<img src="docs/media/swarm.jpg" alt="A small hero seen from above, throwing fireballs and a ring of colored bolts at skeletons, spiders and brutes on all sides" width="100%">

## Crowds

This is Swarm, a small survival game that comes with the engine. Hundreds of enemies find their way to you and push past each other. Enemies, fireballs and gems are all [EnTT](https://github.com/skypjack/entt) entities. EnTT is included, so your game can use it too.

## Light

Nothing is baked. Anything that glows lights the world around it in real time, thanks to [Radiance Cascades](https://github.com/Raikiri/RadianceCascadesPaper). There isn't a single lamp in this cave, only glowing crystals, mushrooms and fireflies:

<img src="docs/media/cave.jpg" alt="A dark cave, where glowing crystals and mushrooms are mirrored in a lake" width="100%">

## Lua

Put enemies, levels and UI in Lua files. Save one and the running game reloads it. This menu is written in Lua:

<img src="docs/media/menu.jpg" alt="The menu of the showcase, with a picture for each of its five scenes and the throne hall behind it" width="100%">

## Mods

Mods can change stats, models, sounds, menus and shaders. A mod contains only what it changes, so two mods can edit the same enemy. This one makes wolves tougher:

```lua
-- enemies/wolf.patch.lua
Data.enemy.wolf.health = 80
```

## Try it

You need Clang 19 or newer, CMake, Ninja, the Vulkan SDK and [a few Linux packages](docs/guide.md#building). This builds and runs the showcase, with every scene on this page. Pick Swarm in the menu to play it.

```bash
git clone --recursive https://github.com/MaxMFonseca/MLE.git
cd MLE
source scripts/envsetup.sh
mle_ber -t dev -n Showcase
```

<p>
  <img src="docs/media/graveyard.jpg" alt="Skeletons with lanterns dancing around a tree in a foggy graveyard" width="49%">
  <img src="docs/media/island.jpg" alt="A village on an island at dusk, with lit windows and street lamps" width="49%">
</p>

[samples/Arena](samples/Arena) is a small game to learn from. The [guide](docs/guide.md) covers Windows and starting a game of your own, and [ui.md](docs/ui.md) is about menus and HUDs.

## Status

I'm building MLE alongside my own game, so expect breaking changes.

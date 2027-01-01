# Luxora Engine

A real-time 3D game engine written in **C11**, rendering with **Vulkan 1.3**, with a editor built on its own retained-mode UI toolkit. Luxora builds games for **Windows, Linux and Android** from one codebase.

| | |
|---|---|
| **Rendering** | Physically based (GGX/Smith/Schlick), cascaded shadow maps with PCF, transparency (cutout, fade, glass, additive; double-sided), HDR + ACES tonemapping, screen-space ambient occlusion, bloom, sun shafts, lens and colour grading, film grain (black and white, coloured or horror), fog, and a gradient sky or a **day-night sky**: a physically based atmosphere (blue noon, red sunsets, twilight), sun, moon with phases and stars that follow the clock, latitude and season, ray-marched volumetric clouds that cast moving shadows |
| **Weather** | Presets (clear, cloudy, rain, storm, snow, fog) that blend over time: rain and snow that stay out from under roofs, wet ground with rippling puddles, settling snow, mist, wind, lightning with thunder that arrives as late as sound would. Driven from the Rendering panel or State Graph actions and events |
| **Terrain** | Endless terrain made of squares of land you add wherever you like; each new square blends into the land beside it. A terrain workshop with five modes: **Shape** (raise, lower, smooth, level, roughen, erode, steps, paths, landforms, holes, sculpt layers you can hide, fade or rub out), **Paint** (up to six ground textures from any image, blended by their height, that can cover slopes and high ground by themselves), **Plants** (swaying grass and scattered trees, rocks or any prefab), **Expand** and **Settings**. Land near the player streams in with collision; distant land is drawn simpler. Each square is its own file |
| **Lux Forge** | Box modelling right in the Scene view, for level design: **Forge Meshes** start as a shape (the **Forge Cube**, plane, stairs, curved stairs, arch, door, pipe, cylinder, cone, prism, sphere, torus) and are modelled in Object, Vertex, Edge and Face modes. Pick with clicks or a box, move / turn / scale with the usual gizmo, Shift-drag to extrude; extrude, bevel (kept editable: change the width or take it off any time), edge loops, subdivide, connect, merge, delete, detach, bridge, fill holes, weld, collapse, triangulate, flip, mirror, centre the pivot, freeze. The last tool's setting can be changed afterwards. Grid snapping is exact: moved points land on the grid lines themselves, and Snap to Grid puts picked points on them. Up to eight materials per mesh, picked per face, with box-projected textures in metres and smoothing groups. They draw, collide, lightmap and save like any mesh, and scripts can model them too |
| **Buildings** | A Lux Forge shape for whole buildings, inside and out, that stays editable: draw walls and rooms in Build mode and they join by themselves; drag them to extend; click walls for doorways, archways, grand doorways, windows and wide openings, which slide and resize but keep clear of corners; storeys, stairs with rails, skirting, cornices and window trims that turn corners cleanly, floors, and flat, parapet or gable roofs. Look inside any storey while you work |
| **Baked lighting** | A GPU lightmapper in the spirit of Bakery for Unity: static objects are path traced into lightmap atlases (direct light with soft shadows, sky, multi-bounce) in plain Vulkan compute - no ray-tracing hardware - or on all CPU cores. Automatic lightmap UVs, Mixed / Realtime / Baked light modes, a direction map so normal maps respond to baked light, denoising and leak-free filling |
| **Global illumination** | **Live GI**: fully real-time bounce light, sky light and glow with no baking and no ray-tracing hardware. Rays are traced through nested distance-field levels that follow the camera into a lit surface cache (direct light with soft shadows, plus infinite bounces), feeding irradiance probes, with distance-field contact occlusion in the shader. A fixed ray budget on all CPU cores goes only where the light is changing, so a still scene costs nothing |
| **Sound** | Ray-traced acoustics: real speed of sound (delay lines, natural Doppler), occlusion and transmission through materials, early reflections, RT60-driven reverb. WinMM / ALSA / AAudio |
| **Scale** | Automatic LOD chains, frustum culling, instanced batching (one draw per mesh/LOD/material), data-oriented multithreaded crowds |
| **Animation** | Skinned meshes on imported skeletons, humanoid avatars that retarget any humanoid clip, and an **Animator graph** (.lxanim): a state machine over animation, with states that play clips or blend trees (1D, 2D directional, 2D cartesian, direct), transitions driven by typed parameters (float/int/bool/trigger) and cross-faded, layers with humanoid bone masks and additive blending, two-bone IK, foot grounding and look-at |
| **Particles** | Fire, smoke, explosions, blood, water, spells and lights, worked out entirely on the graphics card with no picture files. Over 100 ready-made effects from one layer to eight, chosen from a picker of moving pictures; a few big sliders (Size, Amount, Speed, Brightness, Tint), and every layer can be opened, changed, added or removed. Flames melt together, drops of liquid flow into one shiny surface and splat on the floor, sparks bounce, heat bends the view, and effects light the world around them. Create > Particle System; Play Particles, Stop Particles and Spawn Effect in the State Graph; `lx_spawn_effect` in scripts |
| **Cutscenes** | A film editor of its own: the **Cutscene** workspace, with the picture in the middle, a carousel of shots, one timeline and three modes (**Shots**, **Animate**, **Finish**). A **Shot Library** of over 140 film shots with moving thumbnails, which arrange themselves round whoever you choose; your own camera moves with **Auto Key**, keyframes and curves on the timeline, or **recorded** as you fly; real lenses, start-to-end moves, orbits, Look At, handheld and cut / blend / fade transitions; tracks for moving objects, character animation, sound and subtitles; adjustable black bars that keep the film's shape on any screen, previewed on monitor, phone and tablet shapes. Create > Cutscene makes a rig: an object with the Cutscene component and its own camera |
| **Visual scripting** | **State Graph** (.lxgraph): states, events, variables and a library of over 500 built-in actions across 69 categories. Sub States with Exits and history, parallel regions, global transitions that jump straight into nested states. Edited in a graph view with breadcrumbs, quick add (Tab), an Action Browser, a project-wide Finder, bendable links, breakpoints, a history timeline, watched variables, live link pulses and action progress, and undo |
| **Input** | Input Manager: named actions/axes bound to keyboard, mouse, gamepads (XInput, Linux joystick, Android) and on-screen touch controls |
| **Editor** | Project Manager, dockable panels, hierarchy, inspector, content browser, console, audio mixer, scene manager, gizmos, undo/redo, play mode, project/build settings, one-click builds |

## Getting started

```sh
git clone https://github.com/HarlequinXD/Luxora-Engine
cd Luxora-Engine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/luxora_editor            # Windows: build\Release\LuxoraEditor.exe
```

Requirements: a C11 compiler (MSVC 2022, GCC, Clang), CMake 3.20+, and a GPU driver with Vulkan 1.3 (or 1.2 with `VK_KHR_dynamic_rendering`). **No Vulkan SDK is needed to build.** The headers are vendored, the loader is opened at runtime, and shaders ship precompiled as SPIR-V. On Linux you also need the X11 development headers (`libx11-dev`).

The editor opens on the **Project Manager**. Create a project from a template (**3D Empty**, **3D Sample** or **Mobile 3D**), and every new scene starts with a **Main Camera**, a **Directional Light** and a **Cube**.

## Writing game code

Gameplay is written in C as *behaviours*. These are small scripts with `start`/`update` callbacks that you attach to entities in the inspector. Put `.c` files in your project's `Assets/Scripts/` folder; the editor's **Create → Script** gives you a template. Every file registers its behaviours:

```c
#include <luxora/luxora.h>

typedef struct Player { float speed; } Player;

static void player_update(LxBehaviourCtx *ctx, float dt) {
    LxVec2 move = lx_axis2("MoveX", "MoveY");            /* keyboard, gamepad or touch */
    LxVec3 p = lx_entity_position(ctx->scene, ctx->self);
    p.x += move.x * ctx->params[0] * dt;
    p.z -= move.y * ctx->params[0] * dt;
    lx_entity_set_position(ctx->scene, ctx->self, p);

    if (lx_action_pressed("Jump")) lx_audio_play_oneshot("Sounds/jump.wav", p, 1.0f);
}

LX_SCRIPT_REGISTER(player) {
    LxBehaviourDesc d = {0};
    d.name = "Player";
    d.state_size = sizeof(Player);
    d.param_names[0] = "Speed";          /* editable in the inspector */
    d.param_defaults[0] = 5.0f;
    d.on_update = player_update;
    lx_register_behaviour(&d);
}
```

The full API is in [`include/luxora/luxora.h`](include/luxora/luxora.h). It covers scene and entities, components, assets, rendering, GI, audio, crowds, input, projects and the app runtime.

## Input Manager

Open it from **Window → Input Manager**. New projects come with ready-made bindings:

| Name | Keyboard & mouse | Gamepad | Touch |
|---|---|---|---|
| `MoveX` / `MoveY` (axes) | WASD, arrow keys | Left stick | Move Stick |
| `LookX` / `LookY` (axes) | Mouse | Right stick | Look Area (swipe) |
| `Jump` | Space | A | Jump Button |
| `Fire` / `Aim` | Left / right mouse | RT / LT | Fire Button |
| `Interact`, `Sprint`, `Pause` | E, Shift, Esc | X, L-stick, Start | — |

You can add actions and axes, rebind them by pressing the input you want, set dead zones and sensitivity, and drag the touch controls around a phone-shaped preview. Bindings are saved to `input.lxinput` in the project folder.

## Building games

Use **Build → Build Settings** and choose a platform, then click **Build** or **Build and Run**:

- **Scripts**: the editor has a C compiler built in ([TinyCC](https://github.com/TinyCC/tinycc), linked in as a library). Every `.c` file under `Assets` is compiled whenever you save it (usually in a few milliseconds); errors appear in the Console with file and line, and script behaviours show up in Add Component and run in Play mode. Scripts can use the whole `luxora.h` API plus a small C library (`string.h`, `stdio.h` - `printf` writes to the Console - `stdlib.h`, `math.h`, `stdint.h`, ...). Nothing needs to be installed, and the editor download contains no engine source.
- **Windows / Linux**: the editor packages the game player that ships with it (`Runtime/<Platform>/`), stamps your game's name, version and icon into it, and adds your data plus `Data/scripts.lxo` - your scripts, compiled. Script sources are not shipped. You get `Builds/<Platform>/<Game>/` with the executable and a `Data/` folder. Each editor download builds games for its own platform (Windows games from the Windows editor).
- **Android**: for now this still compiles the engine, so it needs a Luxora engine source checkout (Build Settings → Engine Source) plus `ANDROID_HOME` (SDK with the NDK and CMake), JDK 17 and Gradle 8.7+. Luxora produces an APK and can install it over `adb`. Vulkan and AAudio require API 26+.

## Repository layout

```
include/luxora/   public API (luxora.h) + math library
src/core/         memory, files, logging, job system
src/platform/     Win32, X11, Android windowing + Vulkan surfaces
src/gfx/          Vulkan renderer, meshes/LODs, images (PNG/TGA/BMP), assets
src/gi/           BVH, Live GI, lightmapper
src/audio/        mixer, acoustics, device backends
src/input/        Input Manager + gamepads + touch controls
src/crowd/        crowd simulation
src/scene/        entities, serialization, behaviours, sky and weather
src/terrain/      chunked terrain: sculpting, paint layers, streaming, grass and scatter
src/cutscene/     cutscenes: shots, camera keyframes, the shot library, tracks, black bars
src/forge/        Lux Forge: meshes modelled in the scene (shapes, extrude, bevel, loops...)
src/model/        FBX import, skinning, animation, animator graphs, IK
src/fsm/          State Graph assets, runtime and the built-in action library
src/project/      projects and settings
editor/           editor + Luxora UI toolkit
player/           runtime that ships with games
shaders/          GLSL sources (compiled with tools/compile_shaders.py)
android/          Gradle project for the Android player
tests/            headless test suite + GPU-less editor build
```

## Testing

- `luxora_tests` runs the headless checks: math, jobs, scenes and serialization, LODs, PNG decoding, the BVH (cross-checked against brute force), GI colour bleeding, acoustics (speed of sound, occlusion, reflections), crowds, projects, WAV, input, the State Graph and its whole action library, and animation (pose blending, blend tree weights, two-bone IK, animator graph assets and their runtime).
- `luxora_editor_nogpu --new <dir> <name> --smoke` runs a scripted tour of every editor window and tool without a GPU.
- CI (`.github/workflows/build.yml`) builds on Linux, Windows and Android. It also runs the real Vulkan editor and a packaged game on Mesa's software renderer with validation layers enabled, and uploads screenshots.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for how the systems work and what's next.

## Licence notes

The UI uses the Inter font (SIL Open Font License 1.1) and DejaVu Sans Mono. Vulkan headers are © The Khronos Group (Apache 2.0 / MIT). Licence texts are in `third_party/`.

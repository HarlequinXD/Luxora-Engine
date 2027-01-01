# Luxora architecture and roadmap

This document explains how each system works today, its real limits, and what comes next. It is deliberately candid about where the current implementation stands against the long-term goals.

## Rotation degrees

Every angle people see or type - the Inspector, the rotate gizmo's readout, State Graph actions, scripts (`lx_entity_set_euler`, `lx_quat_euler_deg`), saved scenes and prefabs - is **clockwise positive**: looking down an axis from its positive end towards the origin (from above for Y), a positive angle turns clockwise, so +90 about Y turns a character to its right. The maths underneath is right-handed; `lx_quat_euler_deg_ccw` / `lx_quat_to_euler_deg_ccw` are that convention (each is the other with every angle negated), for code that works out angles itself. Scenes and prefabs write `turns = cw` in their header; files without it are read with their angles negated, so every object keeps the turn it had.

## Frame flow

```
platform pump → input update → scene simulate (behaviours, crowds) → audio update
→ renderer.begin_frame → render_scene (GI update, cull, shadows, PBR, AO, bloom, sun shafts, final image) → UI → end_frame
```

Two frames are in flight. Per-frame resources (UBO slices, the instance stream, UI buffers and GI staging) are ring-buffered, so the CPU never writes data the GPU is still reading.

## Rendering (Vulkan 1.3)

- **Dynamic rendering** with no render-pass objects, and explicit image barriers.
- **Batching**: each visible mesh instance (entities and crowd agents) is culled against the frustum. Its LOD is picked from projected size, and it is appended to a batch keyed by (mesh, LOD, material). Each batch is a single `vkCmdDrawIndexed` with instancing.
- **Lightmap UVs** (`src/gfx/lightmap_uv.c`): every static mesh carries a second UV set (`u2, v2`) for baked lighting. Models use their own second UV set when they have one (import setting *Lightmap UVs*: Auto / Generate / Model's Own); otherwise the mesh is unwrapped automatically. Charts are grown across shared edges within 45° of their first triangle, small charts are merged into neighbours, and any chart that folds over itself when flattened is grown again with a tighter angle. Charts are turned to their tightest box and shelf-packed with 2 texels of padding at one scale for the whole mesh, so texel density is even. Vertices are split on chart borders. The unwrap is deterministic; 1M triangles take about 1.6 s.
- **Lightmapper** (`src/gi/lightmapper.c`, `shaders/lm_bake.comp`): each Static object with lightmap UVs gets a square tile in a lightmap atlas, sized by its surface area and the scene's texels per unit. Every texel is placed on its mesh (closest point of the nearest triangle, so edge texels are covered) and path traced through the static-geometry BVH: Baked lights straight onto the texel (with soft shadows from the light's radius or the sun's size), then a path collecting sky light, glow and the light of Mixed and Baked lights at every bounce. Texels that mostly see the back of geometry are inside something; they are thrown away and filled from their neighbours. Results are irradiance plus the main light direction (a Unity-style directional map); a joint bilateral filter guided by normals, positions and luminance denoises. Atlases are saved as half-float `.lxlm` files under `Assets/Lightmaps/<scene>/`, and each object stores its tile. One sample per texel per pass, on the GPU (compute, one thread per texel) or on all CPU cores with the same code; the editor bakes a slice per frame. In shading, lightmapped surfaces take their diffuse indirect (and all of a Baked light's light) from the lightmap; Mixed lights still light them in real time.
- **Shadows**: up to four cascades, practical split scheme, bounding spheres, texel snapping to remove shimmer, 3×3 PCF on a `sampler2DArrayShadow`.
- **Shading**: GGX + Smith + Schlick Cook-Torrance. Normal maps use per-vertex tangents. Indirect diffuse comes from the GI volume; indirect specular is an analytic env-BRDF on the sky, attenuated by GI occlusion.
- **Transparency**: each material has a Transparency mode (Opaque, Cutout, Fade, Glass, Additive) and Double Sided. Alpha is the colour's alpha × the colour map's alpha (× a crowd tint's). Cutout draws with the solid world in a variant shader that discards pixels under the cutoff (alpha is lifted on smaller mips so thin cut-outs don't vanish in the distance). Fade, Glass and Additive are see-through: collected in their own list one object per draw, sorted furthest first, and drawn in the overlay pass over the finished solid world (after SSR and AO), depth-tested but not written, with premultiplied blending: Fade scales everything by alpha, Glass scales only the body and keeps its reflections (hiding more of the view at grazing angles), Additive writes alpha 0 so it only adds light. Shadows: Cutout casts the cut shape, Fade and Glass a dithered shadow that the shadow filter softens, Additive none (`shadow_cut.vert/frag`). Reflection probes skip see-through objects; Live GI and the lightmapper let light through them, sound still bounces off them. Imported models pick the mode from the colour map's alpha (a mask → Cutout, soft alpha → Fade) or an opacity below 1 (Glass), and the material editor does the same when a picture with transparency is put on an Opaque material.
- **The automatic reflection probe** (slot 0) is captured around the camera, snapped to a 4 m grid. Being one picture from one spot, it is dimmed away from that spot where it doesn't belong: the Live GI arriving along the reflection direction at the surface is compared with the GI at the capture spot (its L1 SH, read on the CPU into the scene uniforms), and the probe is scaled down to match, never up (`lx_probe0_use`, from 1.5 m out, fully at 6 m). Further out it gives way to the sky reflection (6 to 20 m without GI to compare with, 10 to 30 m inside it). So a lamp the probe was captured beside doesn't shine in a dark field or distant terrain outside the window.
- **Reflection cards** (`src/gfx/cards.c`, `shaders/ssr_trace.frag`): every solid mesh + material near the camera is drawn once, on the CPU, from its six sides into 32 × 32 snapshots (colour and depth) in a 2048² atlas; a few objects a frame, redrawn when the material changes, given up when unseen for a while. The screen-space trace runs first; where it finds nothing (the reflected thing is off screen, behind the camera or hidden) the ray walks a grid of 4 m cells around the camera listing the objects in each, and marches each object's box: a point is inside where all three axes' front and back depths agree (the object's visual hull). The hit takes the colour of the card facing it most, with that side's normal, lit by the sun (cascade shadows, cloud shadows) and Live GI. Probes stay the fallback for the sky, terrain and anything further than the grid. Skinned, see-through and terrain objects have no cards. Setting: Reflection Cards (Rendering; off on Low, needs Screen-Space Reflections).
- **Ambient occlusion** (`shaders/ao.frag`, `ao_apply.frag`): when on, the main pass also writes the ambient light (diffuse bounce and sky light plus half of the probe reflections) to a fourth target. A half-resolution pass samples 12 points in the hemisphere above each pixel against the depth buffer; a full-resolution pass blurs it with depth-aware weights and subtracts `ambient × occlusion` from the picture, so direct light from the sun and lamps is never darkened.
- **Bloom** (`bloom_down.frag`, `bloom_up.frag`): up to six half-size levels made with a 13-tap filter (the first averages by brightness so lone hot pixels don't flicker), then added back up level by level with a 3×3 tent. The final image mixes in the average of the levels, with no threshold, as a lens would.
- **Sun shafts** (`godrays.frag`): the sun's position on screen is worked out on the CPU, faded as it leaves the screen, turns away or sets. At half resolution each pixel marches 40 steps towards it and gathers the open sky near the sun (depth at the far plane), so leaves, clouds and window frames leave streaks.
- **Final image** (`tonemap.frag`): shafts and bloom, exposure, white balance, vignette and colour fringes, ACES, contrast and saturation, then film grain (black and white, coloured, or horror: red-heavy clumps in the shadows; the coloured ones change 24 times a second). Asset thumbnails skip the lens effects. All of these are project graphics settings (Camera & Lens).
- **The sun's disc** is drawn four times its real angular size (0.0372 rad radius), at a brightness that blooms without swamping the picture.
- **Shaders** are GLSL 450 compiled to SPIR-V by `tools/compile_shaders.py`. The result is committed, so builds need no shader compiler.

## Day-night sky and weather

`src/scene/sky.c` with its shader half in `shaders/scene_common.glsl` and `shaders/sky_body.glsl`. A scene uses it when its Sky Mode is Day-night.

- **The clock** places the sun and moon from the hour, latitude, day of the year and a heading (east is +X at heading 0). The moon trails the sun by its phase, so a full moon is up at midnight. The scene's first directional light is driven: the sun by day, the moon by night, at zero brightness in the dusk gap between them so the switch is never seen. It is forced to Realtime because a moving sun can't be baked.
- **The atmosphere** is single scattering ray-marched through a spherical shell: Rayleigh (blue sky, red sunsets), Mie haze (the glow around the sun, scaled by Haze) and ozone (blue twilight). The light's path out of the air uses Schüler's approximation of the Chapman function, so there is no inner march. Multiple scattering is folded into the phase functions, and a 1.8× gain brings the sky up to what a camera sees. The same model runs per pixel in the sky shader (sun and moon in one march) and on the CPU, which gives the sun light's colour and the sky's colour overhead, at the horizon and from the ground (`LxSkyEval`). Everything that read the Gradient sky reads those colours through `lx_env_effective`: ambient light, reflections, fog, GI and lighting volumes.
- **Drawing the sky**: it is drawn last, at the far plane with a depth test, so only uncovered pixels pay for it. On top of the air come stars (one per cell of a cube around the sky, turning about the celestial pole), the moon's disc lit from the sun's side (so it shows its phase), the sun's disc with limb darkening, and the clouds.
- **Clouds**: a slab between Height and Height + Thickness, ray-marched per pixel (10 to 44 steps by quality, jittered) with a short march towards the light for self-shadowing. Shapes come from a 2D coverage map (fbm, drifting with the wind) times a height profile per type (cumulus, stratus, storm), eroded by 3D noise. Lighting is dual-lobe Henyey-Greenstein with a multiple-scattering floor and sky ambient; far clouds fade into the horizon haze. The same coverage map projected along the sun gives moving cloud shadows on the ground, normalised by the average shade already taken off the sun light.
- **Weather**: the scene's settings are targets. While playing, the live weather moves to them linearly over the Blend Time; wetness follows rain (about 30 s to wet, 2 min to dry) and snow cover follows snow. Presets set coverage, density, type, rain, snow, lightning, mist, wind and haze together.
- **Rain sound** (scene setting *Rain Sound*): Procedural, Your Own Sounds, or Off, with a volume. Two ambient loops, light and heavy, are mixed by how hard it rains. The procedural loops (`make_rain` in `src/scene/sky.c`, 30 s, made once) are noise only, with no pitched resonators that read as dripping or trickling water: a band-limited hiss that swells slowly, a patter of thousands of millisecond noise bursts a second (high-passed), and in heavy rain a soft low wash; levelled by loudness. With your own sounds, an empty heavy (or light) slot uses the other file, played as one loop that gets louder.
- **Thunder** (scene settings *Thunder Sound*, *Thunder Volume*, *Closest / Farthest Strike*): each strike lands at a random bearing between the two distances and its thunder plays as late as sound would (343 m/s). The storm strength (`lx_sky_storm_strength`: the live Lightning, made stronger by heavy rain) draws strikes closer, makes them louder and more frequent (mean gap 2.5 s in a full storm to about 50 s in a light one). Close strikes (under 2.5 km) crack, far ones rumble: eight procedural variants, or up to four Close and four Far audio files of your own (one group is enough), never the same twice running.
- **Rain and snow** are instanced quads drawn in the post pass: streaks and flakes placed by hash in a box that travels with the camera but is anchored in the world. A *precipitation map* (one extra layer of the sun's shadow-map array, rendered from straight above over 80 m around the camera) keeps them off anything with a roof. Surfaces use the same map: open ones get wet (darker, glossier, puddles in noise hollows with raindrop rings), and snow settles on what faces up.
- **Lightning** strikes at random under thick cloud: a flash (sky, clouds lit from inside towards the bolt, ambient), a bolt drawn under the cloud base, and thunder (made in code, `builtin:thunder`) played from the bolt's direction after distance ÷ 343 seconds.
- **Lightmaps** in Day-night keep the sky apart. A bake records how much sky each texel sees (alpha below zero; old bakes keep alpha 1), and the shader lights it with the sky of the moment. So baked scenes still go dark at night. Lighting volumes take the sky as it was when baked.
- **GI and probes**: the sun creeping across the sky counts as a small lighting change (like a flickering light), so GI stays smooth. Only a jump of the clock restarts it. Reflection probes recapture after the sun moves a couple of degrees or the sky's colour changes by a few percent.
- **State graphs** get SUNRISE, SUNSET, NOON, MIDNIGHT and LIGHTNING events. The *Sky* actions are Set/Get Time of Day, At Time of Day, Set Weather, Set Clouds, Set Rain and Snow, and Strike Lightning.

## Terrain

`src/terrain/terrain.c`, with its shading in `terrain_surface()` (`shaders/pbr_body.glsl`) and the editor half in `editor/terrain_tools.c`. A Terrain component is one object made of square chunks on a grid. The editor shows it as a workshop with five modes (Shape, Paint, Plants, Expand, Settings), each with picture tiles for its tools.

- **Data** lives per folder (`Assets/Terrains/<name>/`), shared by every scene that shows it: `terrain.lxterrain` lists the chunks with a 17×17 simplified copy of each one's heights and paint, and each chunk has its own `c_<x>_<z>.lxchunk` (heights per edit layer, paint weights, holes). Chunks share their edge points, so a brush that crosses a border writes both sides and seams can't open. A new chunk's heights are blended in from the edges of its neighbours.
- **Objects**: each chunk is drawn by a child object the terrain makes itself (`terrain:<id>/<x>_<z>` mesh, a mesh collider, static). These are never saved, don't show in the Hierarchy, and clicking one selects the terrain.
- **Streaming and LOD**: chunks within the load radius of the listener (or the camera; the editor camera while editing) are loaded in full detail with collision, a few per frame while playing. Further chunks are drawn from the simplified copy, and the mesh LOD chain does the rest; skirts hide the cracks between levels. There is no geomorphing, so a chunk switches detail in one step.
- **Edit layers** ("Sculpt Layers" in the editor): each chunk keeps one height field per layer on top of the Base; what shows is the Base plus each visible layer times its strength. Brushes write to the active layer; Collapse merges them.
- **Undo**: a stroke (begin … end) stores the chunks it touched. The component's `revision` is saved with the scene, so the editor's text-snapshot undo restores it, and the terrain seeks its history to match.
- **Paint**: six layers, each from a plain image (plus an optional normal map) or a material. Weights ride in the vertex (uv: 0-1, uv2: 2-3, tangent.w: 4; layer 5 is the remainder) and slope or height rules are applied as meshes are built. The shader (`MF_TERRAIN`) samples each layer's maps from texture arrays (set bindings 6 and 7) triplanar and blends by height.
- **Relief (parallax)**: seen from above, the ground is ray-marched through the height of the layers that show at that point (each layer's height map, or its brightness when it has none), up to the terrain's relief depth in metres, then marched towards the sun for its own small shadows. It fades out past 25-45 m and on steep slopes.
- **Grass and scatter** are made per loaded chunk from the paint: grass as instanced tufts that sway (instance `lm.w = -2`), scatter as prefab instances. Both are generated objects like the chunks.
- Live GI builds its distance fields from LOD2 of each chunk.

## Particles (src/fx, src/gfx/fx_gpu.h, shaders/fx*, editor/particles_editor.c)

- **Nothing is simulated or stored per particle.** A particle's birth, place, speed and looks follow from its number and the effect's time, and `shaders/fx_motion.glsl` works them out in the vertex shader: closed-form flight with drag, wind and gravity, bounces solved one by one, swirls from a small tiling curl-noise volume. No particle buffers, no compute pass, no sorting (streams are drawn oldest first, so the order never jumps), and an effect can be paused, sped up or shown at any moment.
- **Component**: `LxParticles` holds up to 8 `LxParticleLayer`s. Every setting is a row in `LX_PARTICLE_FIELDS` (particles.c): saving (`fx.` lines, only what differs from a plain layer), loading with limits, and the Inspector all go through that table. To add a setting: the struct, the table, `fx_gpu.h`'s rows, the shader. `lx_particle_field_off` says when a setting does nothing and why; the Inspector fades it and shows the reason.
- **Layers can come from each other** (a trail, or a burst where the other's particles die), up to two deep: the shader works out the partner's particle at the moment this one left it.
- **Moving effects**: the last places are kept (`LxParticlesRun`) and sent along, so what was left behind stays put. The floor is one ray straight down from the effect: particles bounce and splat at that height, not on walls or steps.
- **Drawing** (`fx_run`, after the see-through objects): fire and smoke go into two small pictures. Fire adds *heat*, and only the sum becomes colour (`fx_soft_comp`), so flames merge. Liquid adds roundness and thickness, and `fx_liquid_comp` turns the sum into a surface with refraction, reflections and highlights. Then, over the picture: haze, the two results (their edges follow the depth buffer), and the crisp ones (sparks, lights, shapes, lightning, debris). A layer is one draw call.
- **Light on smoke** is worked out per particle, not per pixel (sun with shadow, Live GI, up to 16 lamps). An effect's own light joins the scene's 16 lights; it isn't part of the GI bounce.
- **Cost**: Particle Quality sets the size of the small pictures (a third on Low, half on Medium and High, full on Ultra) and thins out particles on Low and Medium; far effects draw fewer, slightly bigger particles; whole effects out of view are skipped.
- **Presets** (particle_presets.c) are only layers and settings. `LUXORA_FX_SHEET="<first>,<columns>,<count>[,<seconds apart>]"` photographs them for checking.

## Cutscenes (src/cutscene, editor/cutscene_editor.c)

- **Component**: a Cutscene lives on an object and is saved in its scene as `cut.` lines, so undo and Play mode cover it like everything else. It holds shots (cameras, one after the other) and tracks (Move keys, Animation / Sound / Subtitle clips). Create > Cutscene makes a rig: that object, with a Film Camera under it that rests at a very low priority until the film plays.
- **A moment is worked out from its time alone** (`lx_cutscene_evaluate`, `apply_tracks`): nothing carries over from the frame before, so scrubbing, thumbnails and the game all show the same thing.
- **Playing**: `lx_cutscene_update` runs at the end of `lx_scene_simulate`, after scripts, animation and physics, so the film has the last word. The rig's camera is raised above every other, so the renderer, sound listener and game UI follow it as "the main camera". Black bars, fades and subtitles are drawn by the game UI (`lx_game_ui_film`).
- **Bars** come from a width-to-height ratio, not a height, so the picture has the same shape on a monitor and a phone.
- **Editor**: each frame poses the scene at the playhead, draws it, and puts every object back (`lx_cutscene_preview_begin` / `_end`): the scene itself is never changed by looking. Thumbnails are keyed by a hash of what is in them (the shot, and the scene without its cutscenes) and drawn one per frame. Inspector fields edit copies, because the cutscene's arrays move as shots are added.
- **Keyframed shots** (`src/cutscene/shot_keys.c`): a shot has three rows - position, rotation, lens - of keys on cubic curves. A key's two slopes are a *kind*, not a number: smooth (from its neighbours), a multiple of the straight line to the neighbour (every curve preset), free (set by hand) or hold, so they stay right when keys move. `lx_shot_fit` finds the fewest keys that follow a path: it turns moves and orbits into keyframes, recordings into a handful of them, and the library's recipes into shots.
- **Editing the camera**: all of it happens in the picture and on the timeline; nothing is drawn in the Scene view. Flying a keyframed shot edits `CS.work`; that becomes a keyframe with Auto Key or on a keyframe, and otherwise waits for K. Keys of one moment are edited together unless Ctrl is down.
- **The shot library** (`src/cutscene/shot_presets.c`, `editor/shot_library.c`): each shot is one line of text, moments of a camera round its subject in units of the subject's height, so it fits a person, a mouse or a tower. `LxShotSetup` remembers the preset, the people and the sliders, and re-films the shot when they change, until it is edited by hand. Thumbnails are the real presets filmed on a small stage of two built-in actors.

## Lux Forge (modelling in the scene)

`src/forge/` (data and operations in `forge.c`, bevels in `forge_bevel.c`, buildings in `forge_plan.c`, shapes in `forge_shapes.c`, the component in `forge_mesh.c`), with the editor half in `editor/forge_tools.c`.

- **Data**: a Forge Mesh is an indexed polygon mesh: shared points, and faces that are loops of point indices wound counter-clockwise from outside, any number of sides. Edges aren't stored; an edge is two points next to each other in a face, and each operation builds the edge lookup it needs (corner edges sorted by their two points). Operations keep the indices of the points and faces they don't remove, so a selection survives them; only deleting renumbers what's left.
- **Operations**: extrude faces (together or each alone, with sides along the group's outline) and open edges, delete, bevel (below), edge loops (walked across a ring of four-sided faces, with the new points put into every face along each cut edge so nothing is left with a gap), subdivide, connect, merge (the group's outline as one face), triangulate (ear clipping), flip, collapse and weld, fill holes, bridge, detach, mirror, offset and transform. The tests check every shape and operation stays watertight and outward-facing by its volume.
- **Bevels aren't cut in**: the mesh keeps its sharp edges and a list of which are bevelled and how wide (`forge.bevel` in the scene file). `lx_forge_bevelled` works out the drawn shape from both, a point at a time with all its bevels together, so the order they're made in never matters and their width can be changed or taken off later. Every modelling operation works on the sharp mesh and carries the list along. Widths that don't fit are narrowed, by group, until no face turns round or crosses itself. `lx_forge_apply_bevels` makes them ordinary faces. The tests bevel thousands of random meshes and check each is watertight and the right way out (`LUXORA_BEVEL_RUNS` sets how many).
- **Buildings collide as their own walls** whatever the Collider says and with or without a Rigidbody (`lx_forge_is_building`), and Play always gets the whole building.
- **Buildings are plans**: per storey, points, walls between them, openings in the walls and stairs (`LxForgePlan`, saved as `forge.node`, `forge.wall`, `forge.opening`, `forge.stairs`; the mesh isn't saved). `lx_forge_build_plan` makes the mesh afresh after every change: each storey's walls as one watertight solid with the openings left out of it, then trims, slabs (with a way through for stairs) and the roof as solids of their own. A corner is worked out once, where the walls' sides cross, and walls, skirting, cornice and roof edges all use that crossing at their own distance out. `lx_forge_plan_join` joins walls that touch or cross; `lx_forge_plan_fit` keeps openings, trims included, off corners and each other; `lx_forge_plan_problem` says why a plan can't be built, and changes that would make one are refused. Build mode (`editor/forge_build.c`) tries each frame of a drag from the plan as it was when the drag began. The tests make thousands of random buildings and check every one is watertight with walls of exactly the right volume (`LUXORA_BUILDING_RUNS`).
- **Saving**: points and faces are written into the scene file (`forge.p`, `forge.f` lines, a long face continued on `forge.f+`), so the editor's text-snapshot undo, prefabs, duplicates and builds all carry them with nothing else to manage.
- **Drawing**: faces are drawn by material slot. Slot 0 is the object's own Mesh Renderer (mesh `forge:<uid>/0`), so its material, Static flag, mesh collider and baked lightmap work like any mesh. Other slots in use are generated child objects (`LX_GEN_FORGE_PART`), never saved, that take the parent's settings. Texture coordinates are box-projected per face in metres; smoothing groups share normals between faces. A changed mesh is rebuilt quickly while it's being dragged and properly (lightmap UVs, levels of detail, GI) once it has been still for a moment.
- **Editor**: the Lux Forge section of the Inspector has the mode bar, the tools for the mode (faded with the reason when what's picked doesn't suit them), the last tool's setting to adjust (it reruns from a copy of the mesh as it was), materials per face, texture placement and the shape's settings. In the Scene view, picking uses the mesh's own faces for occlusion, and the gizmo is the viewport's own, shared.

**Next:** edge loop and ring selection, inset, UV editor window, poly shape drawing, boolean operations.

## Live GI (global illumination)

`src/gi/gi.c`, read by `gi_gather()` / `gi_dfao()` in `shaders/pbr_body.glsl`. Fully dynamic, nothing baked, no ray-tracing hardware.

1. **Levels.** Three nested clipmap levels follow the camera: the finest covers about 12 m, the next twice that, the far one four times the spacing and 1.5× wider. Each moves in steps of two probes; a move copies what is still inside and only builds the slab that came into view.
2. **Distance fields.** Each level has a signed distance field at half the probe spacing, truncated three voxels from surfaces, built from the static-geometry BVH (closest triangle); terrain is measured from its own height data (exact). Moving objects (characters, Rigidbodies) are lit by the GI but don't block or bounce it: at this probe spacing they only made dark halos around themselves; their shadows come from the shadow maps. 4³-voxel empty-space bricks store their Chebyshev distance to the nearest surface brick, so rays cross open space in long strides.
3. **Surface cache.** The voxels the surfaces pass through, with the surface's albedo and glow. The albedo is the triangle's own: GI builds sample each triangle's part of the colour map (a shrunk copy, four points), so a model with one texture for all its parts bounces each part's colour; triangles spanning much of the texture (tiled floors) take its average. They are lit by every GI-casting light (the shader's falloff and spot cone) with soft shadows traced through the field, plus the bounce light the probes see in front of them: each update adds another bounce (`gi_max_bounces` 1 turns that off).
4. **Probes.** Each level has an irradiance probe per cell. A probe update traces `gi_rays_per_probe` rays (a spherical Fibonacci set, randomly rotated) through the levels, finest first; a hit returns the cache's light there, a miss the sky gradient (ground colour below the horizon). The result is L1 spherical harmonics, blended over updates. No ray brings more than 12× the update's average (no fireflies from a small hot spot). The blend tells noise from change: each probe keeps how much its brightness usually jumps between updates; an update within twice that blends in gently (`0.7 × gi_responsiveness`, so settled light stays still), one well beyond it blends in quickly (up to 0.65, so a lamp switched on shows at once). Probes are classified as buried (skipped; filled from their neighbours), near a surface (8 updates after a change) or in the open (3 updates, half the rays).
5. **Budget.** `gi_rays_per_frame` rays a frame, 45/30/25 % over the levels, go to the probes that still want updates, never-traced ones first. A light that moves, appears or changes a lot resets the probes' history; a drift (the Day-night sun, a flickering lamp, dusk colours) only asks for a couple more updates. A geometry change re-gathers the probes around it. Once nothing wants updates, nothing is traced.
6. **Shading.** The renderer uploads only levels that changed: the far level into the scene GI textures, the two camera levels stacked in the cascade textures, with the walls between probes (distance to the first surface along ±x ±y ±z) so light doesn't leak through thin walls, and the camera levels' distance fields. The shader blends the levels as before and multiplies the bounce light by distance-field occlusion: four taps out along the normal darken contact areas the probes are too coarse to see (the foot of a wall, under a character).

7. **On the GPU.** When the device has compute (always, in practice) the rays run there; `LUXORA_GI_CPU=1` keeps them on the CPU. `gi.c` still builds the levels (distance fields, bricks, surface list with each voxel's normal, colour and glow packed in 16 bytes, probe walls), picks the probes to update and owns their history. The renderer uploads what changed into one buffer per kind, all levels concatenated (distance field, bricks, surface list, probe SH as halves, buried flags), then `gi_light.comp` lights this frame's share of the surface cache into a light volume that stays on the GPU (all of it from a cleared volume when the surface list changed), and `gi_probe.comp` traces the picked probes, one workgroup each (firefly cap, L1 SH). Their estimates come back when that frame slot comes round again and are blended into the history on the CPU exactly as before (noise-versus-change blend); results for a level that moved since are dropped. On the GPU the frame's ray budget is four times the setting. Bounce light keeps building for `gi_max_bounces` more gathering rounds after the probes settle.

Tests: colour bleeding from a red wall, convergence and following a moved light, no leaks through a thin wall, moving objects' bounce light following them, sky calibration against the L1 reconstruction of an open hemisphere.

## Acoustics

- Every voice keeps a 1.36 s history ring. The direct path is read back with a delay of distance ÷ speed of sound, interpolated smoothly, which produces Doppler naturally.
- **Occlusion**: each blocking surface on the straight path multiplies by its material's `acoustic_transmission` and closes a low-pass filter.
- **Reflections**: Fibonacci-sphere rays bounce through the BVH, losing `acoustic_absorption` and air absorption at each hit. Wherever the listener is visible, a tap is added with the full path delay and direction. The strongest 24 taps feed a tapped delay line.
- **Reverb**: the ray energy histogram gives an RT60 (Schroeder-style fit), which drives a 4-line feedback delay network.

**Next:** diffraction around edges, frequency-dependent absorption, HRTF binaural output, and a convolution path for important sources.

## "Billions of polygons"

Here is how that goal maps onto the engine:

- **Today:** automatic LOD chains (vertex clustering, up to 4 levels), frustum culling, and instanced batching. One mesh drawn 100,000 times costs one draw call per LOD, and distant copies use reduced LODs. That lets scenes *represent* very high polygon counts while drawing far fewer.
- **Next (planned):** GPU-driven rendering.
  1. Split meshes into ~128-triangle meshlets with bounding cones and spheres.
  2. Cull meshlets in a compute shader (frustum + Hi-Z occlusion), writing `vkCmdDrawIndexedIndirectCount` arguments.
  3. Use a cluster LOD DAG for continuous, crack-free detail (virtualised geometry), with mesh shaders where supported (`VK_EXT_mesh_shader`).
  4. Stream geometry pages asynchronously.

No engine can rasterise billions of unique triangles per frame on a phone. Virtualised geometry works by drawing only what covers pixels, and that is where this roadmap leads.

## Animation

Animation is posed in one direction: something produces a pose, poses are mixed, and the result is written
to the bones. An `LxPose` is one local transform per node of a skeleton, and everything that animates -
a clip, a blend tree, a layer - produces one, so anything can be mixed with anything by the same call.
Positions and scales are a weighted mean; rotations accumulate with their signs aligned and are
normalised at the end, which is what keeps a blend continuous as its weights move and what makes a blend
across the 180 degree wrap take the short way round.

- **Clips** come from the model file. A generic rig plays clips whose bone names match; a humanoid rig
  retargets any humanoid clip through its avatar (source pose -> canonical deltas from its T-pose ->
  applied to the target's T-pose, with the hips scaled by leg length).
- **Animator graphs** (`.lxanim`) are a state machine over animation rather than over game logic. Their
  clock is the cycle, not the second: a state's progress runs 0..1 over its motion whatever that motion's
  length is, which is what lets a blend tree hold a walk and a run of different lengths and still keep
  their feet together, and what makes an exit time of 0.75 mean the same thing everywhere.
- **Transitions** are conditions on typed parameters (float, int, bool, and triggers that one transition
  consumes), optionally waiting for an exit time, and they cross-fade over a duration given in seconds or
  in cycles. Any State transitions are taken from whichever state is playing; interruption rules say what
  may cut a running transition short, and a transition that interrupts a cross-fade fades from what is
  actually on screen rather than from a state.
- **Blend trees** mix several motions by one parameter (1D thresholds), by two (2D cartesian, or
  directional for a locomotion rose where direction matters more than speed), or by a parameter each
  (direct). The 2D kinds use gradient bands: every other child carves away part of a child's influence,
  so the weights are local to where the input is and move continuously. A tree's length is its children's
  lengths weighted by how much of each shows, which is how the children stay in step.
- **Layers** each run their own state machine and blend over the base by weight, through a humanoid bone
  mask (a masked bone brings its descendants with it) and either overriding what is underneath or adding
  the layer's departure from the rest pose to it.
- **IK** is closed form: a limb is two bones and a triangle, so the law of cosines fixes both angles and
  the pole vector decides which way the knee points - no iteration, nothing to tune. Foot grounding
  raycasts under each foot, aligns it to the slope, and eases the hips down far enough that neither leg
  has to stretch.

A State Graph drives all of this by setting parameters (**Animator Graph** actions) and leaves the
choosing and the blending to the animator. The editor's **Animator** tab edits the graph as a graph, and
every edit is saved and picked up by running animators on the next frame, so a transition's duration can
be tuned while the game plays.

**Next:** root motion from the graph rather than from the clip, animation events on a state's timeline,
and sub-state machines.

## State Graph (visual scripting)

A graph (`.lxgraph`, `src/fsm/graph.c`) is a flat list of states. Nesting is a property of each state:
its `parent` (the Sub State it is inside, empty at the top) and its `region` within that parent. Exits
are states of kind `exit`; region names and start states live in `[region]` entries. Any number of
objects can run one graph; variables ticked *Inspector* are its inputs, overridden per object.

At run time (`src/fsm/fsm.c`) each object holds one root `LxFsmRun` per graph slot. Every region that is
playing - each region of an active Sub State, and the graph's own second region onwards - is a nested
run under the run that started it. Nested runs share the root's variables and bound actions (an action
is bound once per state, and a state only ever plays in one region) and keep only their place. Events
go to the innermost runs first, then their Sub States, then the graph's global transitions; a global
transition into a nested state walks down the playing Sub States and enters the rest of the path.
Transitions asked for while an action is running are queued on the root and taken when it returns, and
runs that leave are moved to the root's graveyard and freed once nothing of theirs is on the stack.

The editor (`editor/graph_editor.c`) shows one level at a time (`GE.scope`), with breadcrumbs; the
inspector, Action Browser and Finder are `graph_inspector.c` and `graph_finder.c`.

## Editor and UI toolkit

The editor UI is Luxora's own retained-mode toolkit (`editor/ui.c`); no third-party UI library is used.

- Widgets are persistent nodes with flex-style layout, scroll and wrap containers, splitters, tabs, popups, modals, tooltips, toasts, drag-and-drop and text editing.
- Values bind by pointer, so panels always show live data.
- Panels rebuild only when their inputs change: hierarchy hash, selected entity, component mask, or scene storage.
- Undo and redo snapshot the whole scene in its text format. This is simple and always correct, and an edit gesture (such as a drag) is one undo step.
- Play mode snapshots the scene and restores it on Stop.

**Next:**
- Free docking with drag-to-split tabs and saved layouts
- Prefabs
- Material graph
- Hot-reloading scripts in the editor (scripts currently run in builds and through built-in behaviours in the editor)
- Animation and physics

## Platforms

| | Window | Graphics | Audio | Gamepad |
|---|---|---|---|---|
| Windows | Win32 | Vulkan (`vulkan-1.dll`) | WinMM | XInput |
| Linux | X11 | Vulkan (`libvulkan.so.1`) | ALSA (dlopen) | `/dev/input/js*` |
| Android | NativeActivity | Vulkan | AAudio | Android input events |

**Next:** Wayland, WASAPI, PipeWire, swapchain pre-rotation on Android, and ASTC texture compression.

## Tags and layers

One editor for both (`editor/tags_layers.c`): a list each on Project Settings > Tags & Layers, a drop-down each in the Inspector, and a pick button beside graph text fields named Tag... or Layer(s). The project file keeps the lists (`[tags]`, `layer.N`); an object still carries its tag as text and its layer as a number, so scripts and older scenes are unaffected. Tags a scene brings that the list hasn't got join it when the scene opens.

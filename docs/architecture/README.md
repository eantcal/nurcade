# nuRCADE architecture

How the engine is put together: the OpenGL renderer, the game rules and the code that connects them. It is written for people who want to change the engine or build on it.

Two companion documents cover the rest. The [README](../../README.md) explains how to build, play and author worlds. [Making the nuRCADE 3D Engine](../engine-making/README.md) explains the original ray caster and the world format step by step.

## Contents

1. [The main ideas](#1-the-main-ideas)
2. [Modules](#2-modules)
3. [The main loop](#3-the-main-loop)
4. [Loading a level](#4-loading-a-level)
5. [The world model](#5-the-world-model)
6. [The OpenGL renderer](#6-the-opengl-renderer)
7. [Light, shadows and materials](#7-light-shadows-and-materials)
8. [Sprites and 3D models](#8-sprites-and-3d-models)
9. [Game rules](#9-game-rules)
10. [HUD, sound and capture](#10-hud-sound-and-capture)
11. [Tests](#11-tests)
12. [Limits and trade-offs](#12-limits-and-trade-offs)
13. [Where to change things](#13-where-to-change-things)

## 1. The main ideas

- **The level is a grid.** Every cell refers to a block, and the block describes its floor, ceiling and walls. Collision, sight, doors, the minimap and both renderers read the same [`WorldMap`](../../src/engine/WorldMap.h).
- **The rules do not know who draws.** A renderer receives a [`RenderSceneView`](../../src/engine/RenderSceneView.h), a read-only view of the scene, and returns a [`FrameBuffer`](../../src/engine/FrameBuffer.h).
- **Time advances in fixed steps.** The rules run 60 times per second of play at any frame rate.
- **Platform code stays at the edges.** The engine library opens no window, calls no graphics API and plays no sound. Each player supplies those parts.

## 2. Modules

![Two players sit on platform libraries, which share the OpenGL renderer and the engine library](figures/01-modules.svg)

| Folder | Library or program | Role |
|---|---|---|
| [`src/engine`](../../src/engine) | `nuRCADEEngine` | World, rules, software renderer, HUD layout |
| [`src/render`](../../src/render) | part of both support libraries | OpenGL renderer and the interfaces it needs |
| [`src/win`](../../src/win) | `nuRCADEWinSupport` | Windows graphics, images, audio, speech, capture |
| [`src/sdl`](../../src/sdl) | `nuRCADESdlSupport` and the Linux player | SDL 3 graphics, images, audio and window |
| [`src/app`](../../src/app) | Windows player | Window, menus and main loop |
| [`tools/NuRcade.Editor`](../../tools/NuRcade.Editor) | WPF editor | Edits the same world files in C# |

Four small interfaces separate shared code from the platform:

| Interface | Windows | Linux |
|---|---|---|
| [`OpenGLSurface`](../../src/render/OpenGLSurface.h), the OpenGL context | `WglSurface` | `SdlSurface` |
| [`loadTextureFromFile`](../../src/render/TextureLoader.h), image files | Windows Imaging Component | stb |
| [`HudCanvas`](../../src/engine/HudCanvas.h), 2D drawing | `GdiHudCanvas` | `SdlHudCanvas` |
| [`ActorSounds`](../../src/engine/ActorSounds.h), enemy sounds | Callback to `SoundEffectPlayer` | Callback to `SdlAudio` |

The editor shares the file format with the engine, not its code.

## 3. The main loop

![Events, fixed simulation steps, drawing and presentation, then the next iteration](figures/02-main-loop.svg)

[`SimulationClock`](../../src/app/SimulationClock.h) turns the time since the previous frame into whole steps of 1/60 s and keeps the remainder. After a stall it runs six steps at most, so a slow frame cannot cause an ever longer catch-up.

A fast display may draw several frames between two steps. A slow one runs several steps per frame. Positions are not interpolated between steps.

[`VirtualClock`](../../src/app/VirtualClock.h) advances in the same steps and keeps the time of day. It starts at 19:30, at dusk, and one game minute lasts five seconds.

Each step follows this order:

![Player, world motion, places, pickups, guide, life, combat, animation and mission](figures/03-simulation-step.svg)

The order matters. Doors move before the enemies, so an enemy tests the door as it is now. The shot comes before the enemies act, so a defeated enemy does not attack in the same step.

On Windows the steps are `MovePlayer` and `UpdateActors` in [`nuRCADE.cpp`](../../src/app/nuRCADE.cpp). On Linux they are `Game::advance` in [`Game.cpp`](../../src/sdl/Game.cpp). Both call the same engine classes.

## 4. Loading a level

![The world file feeds two loaders, which fill the map, sprites, combat state and weapons](figures/04-loading.svg)

A world is one JSON file with one or more levels, called layers. The player parses it once and builds only the current level.

- [`WorldJsonLoader`](../../src/engine/WorldJsonLoader.h) validates the document and fills the `WorldMap`.
- [`SceneLoader`](../../src/engine/SceneLoader.h) reads what is placed in the level: player start, sprites, weapons, music and lighting.
- [`loadSpriteLooks`](../../src/engine/SpriteLooks.h) reads the images and clips of each sprite set.
- `Combat::spawn` creates one sprite per placement. It also applies the [ledger](#lives-and-checkpoints), so a level looks the way the player left it.

Wall and floor images are scaled to 512 × 512 pixels. Panoramas, model textures and scanned materials keep their own size. Linux decodes the images on several threads. Windows decodes them one after another behind a progress bar.

After a level change the player calls `OpenGLRenderer::invalidateWorld`. The next frame uploads the new level.

## 5. The world model

![Cells point to blocks, and a block becomes quads](figures/05-cell-to-mesh.svg)

A block has a floor, a ceiling and a list of wall spans. A span is a piece of wall between two heights, so a window is two spans with a gap. Spans may be solid or transparent, may have a texture per face, and may cover only part of the cell.

| Element | World version | Drawn by |
|---|---|---|
| Blocks, wall spans, doors, flat sprites | 2 and 3 | Both renderers |
| Ramps, stairs, diagonal walls, thin walls, columns | 3 | OpenGL |
| Placed glTF models and their lights | 3 | OpenGL |
| 360° panorama with sun, wall finishes | 3 | OpenGL |

**Coordinates.** X points east and Y points south on the map. A cell of the demo measures 512 units. In the 3D mesh the same axes are called X and Z, and Y points up.

**Textures.** Walls and floors use 8-bit keys written in the world file. Sprite images use keys from `0x100` upward. Key `ff` is the sky: a surface with that key is not drawn, and the background shows through.

`WorldMap` also answers the questions of the rules:

| Question | Function |
|---|---|
| Can this body move from here to there? | `blocksMovement` |
| Can this shot or attack reach the target? | `blocksAttack` |
| How high is the ground here, ramps and walkways included? | `groundHeightAt` |
| How loud is a sound from there? | `actorSoundGain` |

`blocksMovement` tests the whole path and not just its end, so a fast move cannot jump over a thin wall.

## 6. The OpenGL renderer

[`OpenGLRenderer`](../../src/render/OpenGLRenderer.h) uses OpenGL 3.3 core. Its public interface has one main function:

```cpp
const FrameBuffer& render(const RenderSceneView& scene, int width, int height,
    OpenGLLighting lighting = {}, OpenGLProjection projection = OpenGLProjection::Legacy);
```

Everything is drawn offscreen. The context belongs to a hidden window, and the result is read back into memory.

![Cached shadow maps, the world pass, resolve, composition and readback](figures/06-opengl-frame.svg)

### The mesh

[`WorldMeshBuilder`](../../src/engine/WorldMeshBuilder.h) converts the level into one vertex buffer and one index buffer. It also returns a list of surfaces. Each surface is a range of indices with one texture.

A surface that can change its picture, such as a door, remembers its cell and wall span. The renderer asks the map for the current texture at every frame. The geometry never changes after the upload.

The builder belongs to the engine library and needs no graphics card, so its output can be tested directly.

### The camera

The projection reproduces the ray caster: the same eye height, wall height and field of view. Looking up and down moves the horizon instead of tilting the camera, so vertical edges stay vertical.

| Mode | Used for | Columns |
|---|---|---|
| `Legacy` | The Windows player in a window | Equal angles, like the ray caster |
| `Panoramic` | Fullscreen on Windows, always on Linux | Flat perspective. A wider screen shows more on both sides |

In `Legacy` mode the composite pass rearranges the columns of a flat image to match the ray caster.

### Draw order

1. **Level surfaces.** Opaque walls come first, then walls with holes. The depth buffer sorts them.
2. **Sprite models.** Enemies, props and debris that have a 3D model.
3. **Billboards.** Flat sprites turned toward the camera. Only their opaque texels are drawn here.
4. **Translucent surfaces.** Glass and soft sprite edges, sorted from far to near. They test depth but do not write it.
5. **Hologram.** The floor map projected by the guide.

Steps 1 and 4 may draw the same pane twice: first its opaque texels, then the translucent ones.

### Composition

The world pass leaves transparent pixels where nothing was drawn. The composite pass fills them with the sky, then adds the weapon in hand. It draws one large triangle that covers the screen.

It also flips the image. OpenGL reads the bottom row first, and the presenters expect the top row first.

### Texture units

| Unit | World pass | Composite pass |
|---|---|---|
| 0 | Base color | Finished world image |
| 1 | Door or animation overlay | Sky or panorama |
| 2 | | Weapon |
| 3 | Point light shadow maps, six layers per light | |
| 4 | Occlusion, roughness, metallic | |
| 5 | Normal map or wall detail | Ambient occlusion |
| 6 | Panorama for reflections | |
| 7 | Sky mask | Sky mask |
| 8 | Sun shadow map | |
| 9 | Emission | |
| 10 | Shadows of floating machines | |

In panoramic mode, opaque surfaces use mipmaps and anisotropic filtering of up to 8×. Cutouts and sprites keep hard texels, because their transparency depends on exact colors.

## 7. Light, shadows and materials

![Base color, normal and finish feed five kinds of light, which add up to the final color](figures/07-surface-shading.svg)

One shader draws every surface of the world. Uniforms select the features that a surface needs.

- **Ambient light** comes from the level's brightness, the color of the sky and the distance from the camera.
- **Sun.** [`OpenGLDaylight.h`](../../src/render/OpenGLDaylight.h) interpolates direction and color between fixed hours of the day. The same code paints the sky, so the sun disc, the reflections and the shadows agree. It needs a world with a sky mask.
- **Point lights** belong to placed models. The renderer uses up to 16 and prefers those whose range is closest to the player.
- **Reflection** samples the panorama. Models opt in.
- **Emission** makes eyes and screens shine. It does not light other objects.

### Shadows

| | Sun | Point lights |
|---|---|---|
| Map | 2048 × 2048 depth texture | Six layers of 384 × 384 per light |
| Covers | The whole level | The range of each light |
| Updated | When the game minute changes, or every frame while a placed model moves | When a light comes among the 16 of the picture, when a placed model starts or stops moving, or when a door opens or closes near it |
| Edges | Softened over 9 filtered samples | Softened over 9 filtered samples |

Walls with holes, sprites and sprite models cast no shadow. A door of solid panels stops the light of lamps while it is closed, and never that of the sun. Rigged models darken the floor under the body and feet with soft patches instead. Machines that float, those with `hover` and a rig, do cast a real shadow: each frame draws them into small depth maps of 256 × 256, one for the sun and for each of the three nearest lamps, up to six in all. Their jets also give a blue light, stronger the faster they go. Their muzzle flashes add a short-lived light, without shadows.

### Corners and contacts

With High quality, the panoramic mode measures how much of the space around each pixel is closed by other surfaces. A pass at half size reads the depth of the frame, and the final pass darkens the corners, the feet of the furniture and the undersides of the shelves. Lamps then add a small, soft share of light that ignores walls, as if it came back from the room.

### Instruments

[`Instruments.h`](../../src/engine/Instruments.h) animates displays, gauges and signal lights. A model material may describe a panel: windows of its emissive image, and pieces of a second image that move, turn, repeat or change with a reading. `LandingIntro` and `Lifts` measure the flight and the train ride, and `RenderSceneView` carries the readings. The renderer draws only the windows that changed, at most 20 times per second and near the player, and uploads those parts of the texture. The city uses the same mechanism for traffic, signs and warning lights.

### Surface materials

A wall texture without extra data uses the simple light path: color times light. Version 3 worlds can give a texture one of two finishes. The editor offers both under **Library → Material**.

**`wallMaterial`** derives relief from the picture itself:

```json
"wallMaterial": { "roughness": 0.48, "relief": 0.65, "panels": 4 }
```

| Field | Range | Meaning |
|---|---|---|
| `roughness` | 0.07 to 1 | Lower values shine more |
| `relief` | 0 to 2 | Depth of the relief |
| `panels` | 0 to 32 | Vertical panels with seams between them. 0 means none |

Painted graphics also gain a little relief, because the engine reads contrast as depth. The finish applies to walls.

**`surfaceMaterial`** uses scanned maps:

```json
"surfaceMaterial": { "normalTexture": "ca", "armTexture": "cb", "repeat": 2 }
```

The texture itself is the base color. The normal map follows the OpenGL orientation. The ARM map packs occlusion, roughness and metallic in red, green and blue. `repeat`, from 1 to 8, tiles the images inside a cell. Frames of a door can use this finish too, so that they match the walls beside them. A texture can have only one of the two finishes.

## 8. Sprites and 3D models

A [`Sprite`](../../src/engine/Sprite.h) holds the position, heading, size, animation and visibility of an enemy or object. Its appearance is separate:

| Appearance | How it moves | Vertices |
|---|---|---|
| Flat images | Picks the view that faces the camera and the frame of the clip | Four, sent at every frame |
| Model with poses | One mesh per frame of the clip | Uploaded with the level |
| Rigged model | Up to 48 bones. The vertex shader bends one mesh | Uploaded with the level |
| Debris | Pieces that fly from the object to fixed resting places | Uploaded with the level |

Replacing the images of an enemy with a [`SpriteModel`](../../src/engine/SpriteModel.h) does not change its energy, speed or behavior.

Debris depends only on the time since the object broke. When a level is loaded again, the pieces are already where they came to rest.

Models placed in the level are different from sprites. They are part of the level mesh, they can block movement, and they cast shadows. The landing sequence moves the dropship and its ramp by passing a `ModelPose` with the scene. First the ship circles the building along the curve in `landingIntroApproach`, seen from the cabin, while the pilot and the player talk; then it comes down, seen from the roof. A car uses the same code to follow a road, its steering wheel turns in the bends, and its scene ends when it arrives. The models in `landingIntroFittings`, such as the cockpit, move with the ship, and so do the sprites inside it. With `landingIntroDeparture` the ship does not stay: it closes its ramp and flies away, and its passengers with it. Its `walker` is the player, seen from outside, who comes down the ramp first and watches the ship leave. The level keeps such a ship and its passengers under the floor, where nobody meets them. The flight may instead end in a crash, followed by the scene in `landingIntroAftermath`. For it, `RenderSceneView` carries the roll of the camera, and the players draw the flash and the darkness of `LandingIntro::veil()` over the picture.

## 9. Game rules

| Class | Responsibility |
|---|---|
| [`Player`](../../src/engine/Player.h) | Position, heading and movement of the camera |
| [`Arsenal`](../../src/engine/Arsenal.h) | Weapons, ammunition, reloading |
| [`Combat`](../../src/engine/Combat.h) | Shots, damage, explosions, enemies and breakable props |
| [`ActorSystem`](../../src/engine/ActorSystem.h) | States and movement of the enemies |
| [`ActorTactics`](../../src/engine/ActorTactics.h) | What an enemy knows about the player and where it goes to fight |
| [`PlayerLife`](../../src/engine/PlayerLife.h) | Energy, death, recovery attempts |
| [`Portals`](../../src/engine/Portals.h) | Passages that a node keeps open, and the enemies that come through |
| [`Pickups`](../../src/engine/Pickups.h) | Keys, first aid, ammunition, map computers, weapons on the floor or on dead enemies |
| [`Lifts`](../../src/engine/Lifts.h) | Floor choice, ride and arrival |
| [`Mission`](../../src/engine/Mission.h) | Goal, objective text and statistics |
| [`MissionPanel`](../../src/engine/MissionPanel.h) | Briefing and mission status |
| [`MissionSummary`](../../src/engine/MissionSummary.h) | Score, best five and the player's name after the goal |
| [`Guide`](../../src/engine/Guide.h) | The guide robot: where it goes, how it gathers speed and turns, what it says, the map it projects |
| [`Companion`](../../src/engine/Companion.h) | The rescued prisoner: waits in the cell, then follows the player through doors and lifts |
| [`Voice`](../../src/engine/Voice.h) | Who speaks, and which speech model reads for them, and how one model becomes several voices |
| [`LandingIntro`](../../src/engine/LandingIntro.h) | The arrival of the dropship, or its crash: camera, poses and sounds |
| [`Footsteps`](../../src/engine/Footsteps.h) | When the player steps and on which material |
| [`Checkpoint`](../../src/engine/Checkpoint.h) | Recovery stations and the progress they keep |
| [`SavedGame`](../../src/engine/SavedGame.h) | The game in progress as a JSON file |
| [`PauseMenu`](../../src/engine/PauseMenu.h) | The panel of a paused game |
| [`GameInfo`](../../src/engine/GameInfo.h) | Reads `game.json`, which turns the player into a finished game |
| [`TitleScreen`](../../src/engine/TitleScreen.h) | The menu of a finished game: continue, new game, difficulty, options |
| [`CampaignMap`](../../src/engine/CampaignMap.h) | The animated map between the missions of a finished game |
| [`Difficulty`](../../src/engine/Difficulty.h) | The five levels and what each one changes |

### Enemies

![Idle, patrolling, chasing, attacking and returning](figures/09-enemy-states.svg)

An enemy notices the player by sight or by noise. A gunshot alerts the enemies around the player for six seconds, even through walls. How far it carries depends on the weapon and on the enemy.

Melee enemies attack while they chase. Ranged enemies stop, fire a burst and pause. Damage falls with the square of the distance. The first body on the line of fire takes the shot, so enemies can hit each other or a barrel.

[`ActorTactics`](../../src/engine/ActorTactics.h) decides how an enemy that chases the player fights:

- **Noticing.** Seeing the player takes a moment, and less is noticed behind the back. The first to notice warns companions within five cells.
- **Searching.** An enemy that loses sight goes to the last place where it saw or heard the player, looks around, and returns to its post.
- **Melee.** Enemies come from different sides instead of queuing.
- **Shooting.** Enemies pick a spot with a clear line of fire, move between bursts and take cover. At most two fire at the same time, and none through a companion.

When a wall is in the way, they follow a route from the A* search that the guide robot also uses, in [`GuideRoute.h`](../../src/engine/GuideRoute.h). Only one search runs per step.

### The player's shot

A bullet has no travel time. `Combat::firePlayerWeapon` looks for targets within range and close to the line of sight, discards those behind an obstacle and hits the nearest one. A world can name an `unarmedWeapon`, such as the combat knife of the demo. `Arsenal` hands it out while the player has no weapon, and when the last round is gone. It takes no weapon slot, and its `silent` flag means that using it alerts nobody. A weapon or an enemy with a `projectileSpeedCells` shoots plasma instead. [`Plasma`](../../src/engine/Plasma.h) holds its bolts, and `Combat::updatePlasma` moves them at every step until one meets a wall, the floor, a model or a body. A surface keeps a burn, a rectangle cut where the surface ends, and the OpenGL renderer draws the latest 64 of the level. An enemy with `missileDamage` also launches a missile every `missileIntervalSeconds`. It is a bolt with a `blastCells` radius: `Combat::steerMissile` turns it slowly toward the player, and it leaves `smoke` behind. An enemy with a `launcher` shoots plasma besides its own attack, for example while it runs up to bite. The object has `damage`, `speedCells`, `rangeCells`, `intervalSeconds`, a `color` and the `muzzles`, which shoot in turn: how far aside, up and ahead each one is, as shares of the height of the enemy. Explosions damage everything in their radius, the player included, and can set off other barrels. An enemy whose model names a `debris` model leaves those pieces where it falls, instead of a body.

**Marks.** `Plasma` keeps what the weapons leave on the level: burns, bullet holes, soot, cracks, and the pieces of glass that fall. `Combat::markShot` follows a bullet that hits nobody to the wall where it ends, also beyond the range where the weapon hurts. A weapon file can set `pellets`, the number of holes of each shot. `Combat::blacken` looks around an explosion. Only 160 marks stay, and the oldest go first.

**Glass.** A transparent wall span with `"glass": true` is a pane. `WorldMap::breakGlass` breaks it only when a solid span stands below it, because without a sill the opening would become a way through. Other panes crack. Through a broken pane bullets, plasma and enemies' eyes pass, at the height of the opening, but nobody walks. `SpriteLedger::brokenGlass` remembers the broken panes of every level.

A sprite with a `portal` waits out of sight. The field names another sprite of the level, usually a node. `Portals` opens the passage when the player comes within six cells in plain view of the node, or damages it. Enemies then come through one at a time, already aware of the player, and other sprites with the same `portal` show the passage itself. It closes when the node is destroyed. The ledger remembers the open passages, and `Mission` counts the enemies left behind a closed one as stopped.

**Bodies.** On a level with raised floors, `BodyFall` looks at the shape of a dead enemy on the floor. A body that would lie across a parapet or an edge goes over it and lands below, and one that would end inside a wall slides beside it. The ledger saves where it lands.

**Scope.** A weapon file with `scope.zoom` lets `Arsenal` switch the sight on and off. While it is on, both renderers narrow the view, `ScopeView` draws the tube and the reticle in place of the weapon, turning slows down by the same factor, and the shot hits only what is exactly in the middle. Its path is checked at the height of the shot against walls and the triangles of the models, so it passes above a low wall. Reloading and changing weapon put the sight away.

**Rounds on the weapon.** `counter` in a weapon file gives the colors of a display, and `counters` in each animation gives its four corners in every image. `AmmoCounter` draws the rounds of the magazine there.

**Water.** A `liquid` on the floor of a block has a current in cells per second and a `damagePerSecond`. `Combat::updateWading` takes a point of health at a time while the player stands in it. A model with a `walkway` keeps the feet dry. `falls` in a model asset are water that falls.

### Lives and checkpoints

![Alive, dying, respawning and game over, with the checkpoint](figures/08-life-and-checkpoint.svg)

The player has three recovery attempts. Energy also falls by one point every five minutes.

`SpriteLedger` remembers what happened on every level: items taken, objects broken, and the position and energy of each enemy. It keeps the world consistent when the player takes a lift back to an earlier floor.

`GameCheckpoint` adds the player's position, keys and weapons to a copy of the ledger. It is taken at the start and at recovery stations.

`SavedGame` writes the game in progress to a JSON file. It holds two checkpoints: one of the present moment, and the one to return to after losing a life. The score of the previous worlds, the lives and the time of day go with them. The file leaves the path of the world out of the ledger keys, so a world that has moved still finds its enemies and items. Shots in flight, burns, open doors and what the enemies are thinking are not saved. Both players write to a temporary file first, so a failed save keeps the previous one.

### Stories in several worlds

A world can carry a `mission` object, which `Mission` reads as a [`MissionPlan`](../../src/engine/Mission.h). It changes these rules:

- The goal stays locked while a node is left. Nodes are breakable props of one sprite set, counted from the world file and the ledger like everything else.
- A sprite with a needed `recording` locks the goal too, until the player has heard it. The recording can hand out a key and reveal the nodes.
- With a `purge`, reaching the goal starts `Combat::startPurge`, and the count follows when the wave has crossed the level.
- With an `ending`, reaching the goal starts `Combat::startTruce` for the time of its message, and then the count follows.
- With `restartOnDeath` there are no lives and no recovery stations. The only checkpoint is the one at the entrance, so a death resets the whole building.
- After the count, `nextWorld` replaces the ending. The player loads that file and hands over a [`CampaignProgress`](../../src/engine/Campaign.h): score, time, weapons and the flashlight. Keys, maps and the ledger belong to the world and start empty. Only the last world writes to the best scores.

The train between two buildings is an ordinary level with animated walls. `Lifts` ends the ride after `automaticSeconds` and keeps the player's position, because the carriage stands on the same cells in both levels.

The school has no lifts. A `Passage` of `Lifts` is a corridor that two levels share: once the player is inside, `Lifts` closes the door behind them and moves them by the distance between the two corridors, so nothing seems to change. The players of both platforms then take a checkpoint with `GameCheckpoint::takeAfterPassage`, and the guide leads to the corridor.

## 10. HUD, sound and capture

**HUD.** [`Hud.cpp`](../../src/engine/Hud.cpp) decides what appears and where. It draws through `HudCanvas`, so both players show the same overlays. The HUD is drawn after the 3D image, at the resolution of the window. The classic side panel of the Windows player in a window is still drawn in `nuRCADE.cpp`.

**Language.** Everything inside the game is in English, such as messages and saved games.
[`translated()`](../../src/engine/Language.h) replaces a text only when it is shown, so the language can change at any
moment. `HudCanvas` calls it for everything it draws; native menus and dialogs call it on their own. It looks for the whole
text, then for its sentences, then for patterns such as `Find the {} key`. The engine itself has
no translation. A game brings one: `languages/it-player.json` for the texts of the player, `languages/it.json` for its own.
Without them `language()` is always English, and the menus do not offer a choice. `translatedSpeech()` does the same for a text to read aloud, but gives up when a
part has no translation, so that a voice never reads the wrong language. `translatedSound()` finds recorded words.

**Menus.** Windows uses its native menus. On Linux, [`MenuBar`](../../src/engine/MenuBar.h) draws the menu bar through `HudCanvas`, and [`SdlPlayer.cpp`](../../src/sdl/SdlPlayer.cpp) fills it at every frame. The game stops while a menu is open.

**Flashlight.** `PlayerKit` remembers whether the player has one and whether it is on. `RenderSceneView` passes the state to the OpenGL renderer, whose world shader adds a cone of light from the hand of the player to the middle of the picture. It casts no shadows. `flashlightBatterySeconds` in a world limits how long it shines: the light grows weaker near the end, and another flashlight brings a new battery. Without the setting the battery lasts forever. `Combat::lureActors` draws the enemies that the beam meets, up to eight cells away. `darkAreas` in a level are rectangles, eight at most, where the general light drops to their `light`. Lamps and the flashlight still work there.

**What is not drawn.** The renderer skips models outside the view, and those with `visibleCells` beyond that distance. `haze` blends the distance into one color.

**Air.** [`OpenGLAir.h`](../../src/render/OpenGLAir.h) holds what has no surface. Explosions, smoke and steam are particles whose place follows from their age alone, so nothing is stored between two pictures. They fade where they touch a surface. A blast of `Plasma` lives on as smoke for `kBlastSmokeSeconds`, and OpenGL then skips the sprite marked `blast`, which the raycaster still shows. In High quality a pass at half the size walks along each view ray. It adds the sun where its shadow map is clear, and the cones of the eight nearest `beams`. The light of a beam uses the same shadow maps as the other lamps. `air::cloudCover` gives the share of the sky under clouds, and the same pattern in [`OpenGLDaylight.h`](../../src/render/OpenGLDaylight.h) draws them and darkens the ground below.

**Hologram.** [`MapHologram`](../../src/engine/MapHologram.h) paints the floor map into an image. The renderer places that image in the world above the guide. [`Recording`](../../src/engine/Recording.h) paints the pages of a message in the same way. Each player gives it the fonts and pictures through `HologramTools`, and the guide chooses a free place in front of the player.

**Sound.** `ActorSounds` decides which enemy speaks, when and how loudly. Walls silence them. Each player mixes and plays the result together with the music. On Windows, [`AudioMixer`](../../src/win/AudioMixer.h) keeps one XAudio2 output open and gives every sound its own track and volume. Decoding and speech synthesis run outside the game thread. Both play WAV and Ogg Vorbis files, the only formats used by the demo. Only Windows speaks and plays MP3 files.

**Capture.** [`PlayerCapture`](../../src/win/PlayerCapture.h) copies the 3D image before the HUD is added. F2 saves a PNG, and F3 records a GIF through [`GifWriter`](../../src/engine/GifWriter.h).

## 11. Tests

| Program | Checks |
|---|---|
| `nuRCADETests` | Rules, loaders, mesh, HUD and ray caster. Runs on Windows and Linux without a window |
| `nuRCADEOpenGLPreview` | Draws small test rooms with OpenGL and exports them as images. Windows only, started by hand |
| `nuRCADEBenchmark` | Speed of the software renderer |

On Linux, `nuRCADEPlayer --screenshot=file.bmp` draws one frame of any level without opening the game window. `--after=seconds` runs the game first.

## 12. Limits and trade-offs

- **The image travels through memory.** Reading each frame back costs time, and it grows with the resolution. In return, both renderers, the screenshots and the recordings share one path to the window.
- **Every surface of the level is drawn at every frame.** There is no visibility test per room and no batching by texture. This suits the small levels of today. Large levels would need both.
- **Moving characters cast no real shadow.** They only darken the floor beneath them.
- **The Windows player keeps its state in global variables** in one large file. The Linux player puts the same state in a `Game` class. Moving the Windows player to that class would remove most of the duplicated loading and step code.
- **There is a single saved game.** Changing a world may move or rename its sprites, and an older save then forgets what happened to them.
- **Linux has no speech, captures or MP3 sound yet.**

## 13. Where to change things

| To do this | Start here |
|---|---|
| Add a kind of geometry | `WorldBlock.h` or `WorldMap.h`, then `WorldJsonLoader`, `WorldMeshBuilder` and the collision functions of `WorldMap` |
| Change how surfaces look | `linkWorldProgram` in [`OpenGLRenderer.cpp`](../../src/render/OpenGLRenderer.cpp) |
| Change the sky or the hours of the day | `OpenGLDaylight.h` |
| Add a game rule | A class in `src/engine` with its test, then one call in both simulation steps |
| Add something to the HUD | `HudView` and `drawHud` |
| Support another platform | The four interfaces in [section 2](#2-modules) and a main loop like `SdlPlayer.cpp` |

# nuRCADE

<p align="center"><img width="760" alt="nuRCADE - New (nu) Raycasting Classic Arcade Development Engine" src="branding/nurcade-logo.png" /></p>

**nuRCADE** stands for **New (nu) Raycasting Classic Arcade Development Engine**.

The project was originally published as **WinRayCast**; that name is retained
only when discussing its history. Current code, tools, packages, and file
formats use the nuRCADE identity.

nuRCADE is a C++ engine and toolkit for first-person games. It began as a 1990s-style ray caster, and that renderer is still here, readable from end to end. A second renderer now uses **OpenGL 3.3**, with sunlight, shadows, 3D models and full-resolution, antialiased images. It is the default. Start the player with `--renderer=software` to play the classic demo in the ray caster.

The player runs on Windows, with a [Linux version](#linux) that lacks only a few features. A Windows editor builds the worlds.

![The dropship lands on the rooftop in the OpenGL renderer](screenshots/opengl-landing.gif)

## Two renderers, one game

The same spots in the demo, from the same position and heading. On the left, the ray caster draws the classic demo. On the right, OpenGL draws a furnished version of it, with windows, columns and lighting, made for an earlier release.

| Ray caster | OpenGL |
|:---:|:---:|
| ![Courtyard drawn by the ray caster](screenshots/courtyard-raycast.jpg) | ![Courtyard drawn by OpenGL, with sunlight, a street lamp and a column](screenshots/courtyard-opengl.jpg) |
| ![Infirmary drawn by the ray caster](screenshots/infirmary-raycast.jpg) | ![Infirmary drawn by OpenGL, with windows over the sea and 3D plants](screenshots/infirmary-opengl.jpg) |
| ![Library drawn by the ray caster](screenshots/library-raycast.jpg) | ![Library drawn by OpenGL, with columns and 3D furniture](screenshots/library-opengl.jpg) |

| | Ray caster | OpenGL |
|---|---|---|
| **How it draws** | One wall slice per screen column, on the CPU | A textured 3D mesh of the level, on the graphics card |
| **Resolution** | Fixed internal image, scaled to the window | Native display resolution with 4x antialiasing, widescreen in fullscreen |
| **Light** | Brightness and distance shading | Also a sun that follows the time of day, point lights and shadows |
| **Objects and enemies** | Flat sprites | Sprites or textured 3D models, some of them animated |
| **Level geometry** | Grid walls at any height | Also ramps, diagonal walls, round columns and windows over a 360° panorama |
| **World format** | Version 2 | Versions 2 and 3 |

Both renderers share the world, the player, the enemies, the weapons and the rules of the game.

## Project Background

This endeavor is more than a simple codebase; it's a deep dive into the roots of 3D rendering techniques. nuRCADE stands as a testament to the power and versatility of ray-casting in generating 3D environments. The project is directly inspired by and associated with an article originally published in the Computer Programming magazine by Infomedia ("Ray casting, engine 3d e videogame" by A. Calderone, first
published in Computer Programming, issue number 157 in May 2006.). You can delve into the article that started it all [here](https://drive.google.com/file/d/1VdE1RofILJtZBS246gOk02VrHA-Tu_79/view).

What started as a single-frame rendering demo has grown into a first-person playable demo. First came the gameplay around the original column-by-column ray caster: weapons, enemies, pickups, doors, sound and a HUD. Then came the OpenGL renderer, which removes the limits that a ray caster puts on the scenery. The ray caster remains the best place to learn how those early 3D games worked.

## Features

- **OpenGL renderer** (default) — textured level geometry with 4x antialiasing, a day that passes with a moving sun and its shadows, up to 16 nearby point lights, optional PBR materials, 360° panoramas, and widescreen fullscreen. See [OpenGL renderer](#opengl-renderer).
- **Ray-cast renderer** — column-by-column wall casting, per-pixel floor/ceiling projection, depth shading, a scrolling sky/horizon layer, color-key transparency, and variable-height wall *spans*.
- **3D models and scenery** — static glTF models, animated 3D enemies, breakable objects, ramps, diagonal walls, round columns and windows (OpenGL).
- **JSON world format** (`nurcade.world`) — a reusable *block palette* with per-block floor/ceiling surfaces and ordered wall spans, referenced by a cell matrix. Multiple **layers** (levels) can live in one world file. Version 2 works in both renderers. Version 3 adds the OpenGL scenery.
- **Guide robot** — a flying robot leads the way to the next objective, speaks its directions and projects the floor map as a hologram (Windows).
- **Sprites** — Doom-style eight-direction billboards with multi-frame animation clips (idle / walk / attack / death) and per-distance LOD (mip-map) selection.
- **Actor AI** — sprites can patrol, detect, chase, return home, and attack; enemies have health, melee or ranged (burst-fire) attacks, and death animations. Weapon fire makes *noise* that temporarily widens nearby enemies' alert radius.
- **Weapons** — first-person view weapons (pistol, super shotgun, automatic submachine gun, sniper rifle) with magazines, reserve ammo, reloads, automatic/semi-auto fire, weapon bob, and per-weapon range/damage. Switch weapons with the number keys. Until you find a weapon you fight with a combat knife. It needs contact, but no other enemy hears it. When a weapon has no ammunition left, another loaded one replaces it, or the knife if there is none. An ammo box brings the empty weapon back. The bodies of some enemies give up their weapon: the two guards on the first rooftop carry the submachine gun. The strongest weapon is alien: a plasma gun, twice as powerful as a shotgun shell. Its shots fly, so moving targets can dodge them, and they leave a glowing burn on walls, floors and furniture. Take it from the arm of the alien that shoots it at you. The sniper rifle reaches the farthest: press **Z** to look through its scope, and again to stop. The display of the submachine gun counts the rounds in its magazine.
- **Damage to the level** — bullets leave holes, explosions leave soot, and shots break the windows. Broken windows stay broken, also in saved games. The oldest marks disappear after 160. The classic renderer shows the broken windows but not the marks.
- **Pickups** — medikits (health), ammo boxes, key cards (open locked doors), a flashlight, and a computer that unlocks the minimap, plus decorative props.
- **Interactive doors** — door blocks open on approach (optionally gated by a required key), animate through texture frames, play a sound, and auto-close.
- **HUD** — an unlockable minimap with a player marker and compass heading, player status (health / weapon / ammo), and an event log for pickups and events.
- **Photos and recordings** — save the scene as a PNG or record an animated GIF while you play (Windows).
- **Audio** — looping background music (Ogg/Vorbis) and sound effects for weapons, doors, and pickups.
- **WPF editor** — a .NET 8 authoring tool that shares the on-disk schema (see [Editor and unified solution](#editor-and-unified-solution)).

## Controls

| Key | Action |
|-----|--------|
| `↑` / `↓` | Move forward / backward |
| `←` / `→` | Turn left / right (accelerating) |
| `Shift` (held) | Run; `Shift`+`←`/`→` strafes instead of turning |
| `PgUp` / `PgDn` | Look up / down: far with OpenGL, a little with the classic renderer |
| `Home` / `End` | Shift the projection center (look far up / down) |
| `1`–`9` | Select weapon by slot |
| `0` | Draw the knife |
| `Space` | Fire the active weapon, or stab with the knife |
| `M` | Show or hide the map that the guide robot projects |
| `R` | Reload |
| `Z` | Look through the scope of the sniper rifle, or stop |
| `F` | Switch the flashlight on or off, once you have found one (OpenGL renderer) |
| `Tab` | Show or hide the mission status (worlds with a mission) |
| `P` | Pause the game. Then `S` saves it, `L` loads the saved game and `P` continues |
| `F2` | Save the current scene as a PNG (Windows player) |
| `F3` | Start or stop an animated GIF (Windows player) |
| `F4` | Jump to the next of morning, noon, sunset and dusk |
| `F5` | Toggle borderless fullscreen (**View → Fullscreen**) |
| `F6` | Toggle performance diagnostics |
| `F7` | Toggle immortality (with `--dev`) |
| `F8` | Toggle sound effects |
| `F9` | Toggle background music |
| `F10` / `F11` | Background music volume down / up |
| `Esc` | Leave fullscreen or quit from the window |
| `F12` | Quit |

You can save almost anywhere, but not during the landing or a lift ride, or after a death. There is one saved game, and each save replaces the previous one. It keeps the building, the level, your position, energy, keys, weapons, enemies, score and time of day. **File → Pause**, **Save game** and **Load saved game** do the same. Start the player with `--continue` to go straight back to the saved game. The file is `%LOCALAPPDATA%\nuRCADE\savegame.json` on Windows and `~/.local/share/nurcade/savegame.json` on Linux.

Windows captures go to `Pictures\nuRCADE` in your user folder, even when OneDrive redirects Pictures. F2 saves the rendered view at its native resolution without HUD or notifications. F3 records a silent looping GIF at up to 10 fps and 640 pixels wide. Stop with F3 or quit to finish saving. Both actions are also available under View.

The OpenGL demo has a talking robot guide. **Audio → Robot guide voice** controls its spoken directions and tips. The dropship pilot, your own commander and the Doctor have voices of their own. **Audio → Read all event messages** is off by default. Both kinds of messages still appear in the event log.

Walk over a weapon to collect it or a first aid kit to restore missing energy. The first computer unlocks the floor map automatically. A second computer adds enemies and keys. A third adds green crosses for first aid kits and cyan triangles for weapons still on the floor. With the guide robot beside you and the OpenGL renderer, press **M** to make the robot project this map as a hologram, and again to hide it. The hologram also marks your position, the way ahead and the destination. The corner map returns when you hide the hologram, fight or look away from the robot. The robot steps back or aside when you walk toward it and never blocks your way.

### Finished games

With a `game.json`, the player becomes a game of its own: it opens on a title screen, has no menu bar, keeps its saved games in its own folder and asks for a difficulty. Put the file next to the player, or pass its path.

```json
{
  "title": "My game",
  "subtitle": "The first mission",
  "saves": "MyGame",
  "firstWorld": "worlds/first.world.json",
  "background": "art/title.png"
}
```

`background` is optional and should already show the title. Without it, `logo` can be a PNG with transparency that takes the place of the title in letters. Paths are relative to the file, and so is `languages/it.json` with the Italian subtitle. `--difficulty=commander` skips the title screen.

| Difficulty | Damage by enemies | Damage to enemies | Ammunition |
|---|---|---|---|
| `tourist` | x 0.5 | x 1.25 | x 1.5 |
| `recruit` | x 0.75 | x 1.1 | x 1.25 |
| `commander` | x 1 | x 1 | x 1 |
| `veteran` | x 1.4 | x 0.9 | x 1 |
| `no-way-back` | x 1.8 | x 0.8 | x 0.8 |

With a `map`, a map opens between the missions: a shot strikes the one just finished, and a line runs to the next.

```json
"map": {
  "picture": "art/map.jpg",
  "shot": "sounds/shot.wav",
  "places": [
    { "name": "Harbour", "world": "first.world.json", "at": [0.2, 0.7] },
    { "name": "Station", "world": "second.world.json", "at": [0.6, 0.4], "route": [[0.4, 0.6]], "label": [0.6, 0.3] }
  ]
}
```

The places follow the order of the story, and their worlds are found by file name. Points go from 0 to 1 across the picture and down. `route` bends the line that arrives there and `label` moves the name, both optional like `picture` and `shot`.

A game can bring its own TrueType fonts. Each file has the name of its font, as in `Harbour Text.ttf`. `table` is for columns, so its letters must all have the same width. A missing one leaves the font of the system.

```json
"fonts": { "text": "fonts/Harbour Text.ttf", "table": "fonts/Harbour Table.ttf", "title": "fonts/Harbour Title.ttf" }
```

An enemy with `"fromDifficulty": "veteran"` appears only from that level up. Single worlds play as `commander`.

On Windows a game can also have a program of its own. Set `NURCADE_PLAYER_NAME`, `NURCADE_PLAYER_TITLE`, `NURCADE_PLAYER_ICON`, `NURCADE_PLAYER_SMALL_ICON` and `NURCADE_PLAYER_LOADING_LOGO` in CMake, for example from a project that adds this one with `add_subdirectory`.

### The mission

There are two demo worlds, both in English:

- **School** (`school.world.json`), for OpenGL, is one complete chapter. A missile brings down your dropship in the yard of a school. Press **Enter** to skip the scene, and again to begin. You have only a combat knife, and a submachine gun with 14 rounds lies near the wreck. Cross the yard, the classrooms, the gym and the dining hall, an old churchyard and its church, and climb down the hatch in the sacristy. There are no lifts: each corridor locks behind you, and you cannot go back. In the **sewers** under the city, find the ladder that leads out. If you die, you start again from the last door that closed behind you, or load your saved game.
- **Classic** (`demo.world.json`), for the ray caster, is a facility of several floors joined by a lift, with keys, minimap and side panel.

Killing every enemy is not required. Enemies, explored levels and items all add to the final score.

## nuRCADE in Action: Screenshots

### OpenGL

| | |
|:---:|:---:|
| ![Courtyard after a fight, with the guide robot](screenshots/opengl-courtyard.jpg) | ![Rooftop with the dropship and its open ramp](screenshots/opengl-rooftop.jpg) |
| ![Window of the armory over the coast](screenshots/opengl-window.jpg) | ![The guide robot projects the floor map as a hologram](screenshots/opengl-hologram.gif) |

### Ray caster

The classic demo, with the side panel that shows the minimap, the player status and the keys.

| | | |
|:---:|:---:|:---:|
| ![Armed player in the laboratory](screenshots/01.png) | ![Armed player in the library](screenshots/02.png) | ![Armed player in the blue vault](screenshots/03.png) |
| ![HUD with minimap and keys](screenshots/04.png) | ![Library minimap and keys](screenshots/05.png) | ![Open-sky courtyard with minimap and keys](screenshots/06.png) |

## Dive into the Code

Interested in how classic 3D rendering works at the code level? nuRCADE is an open invitation to developers, enthusiasts, and students alike to explore the internals of a ray-casting engine, and to see what changes when a graphics card takes over. Whether you're a seasoned programmer looking to reminisce or a new developer eager to understand the building blocks of 3D graphics, nuRCADE offers an interesting educational experience.

### Architecture

How the OpenGL renderer, the game rules and the two players fit together, with diagrams: [docs/architecture/](docs/architecture/README.md).

### Making the engine

A long-form companion to the original *Ray Casting in 3D Game Engines* article — covering the ray caster, the OpenGL renderer, the JSON world format, multi-frame sprite animations, the actor-system AI, the editor, and the packaging pipeline, with explanatory diagrams — lives in [docs/engine-making/](docs/engine-making/README.md). Figures are under [docs/engine-making/figures/](docs/engine-making/figures/).

## Building with CMake

nuRCADE uses CMake as the source of truth for Visual Studio projects. The generated solution and project files are intentionally not committed; create them locally under `out/`.

The CMake project builds three main targets:

- `nuRCADEEngine`: static library with the reusable ray-casting engine core.
- `nuRCADEWinSupport`: Windows library with the OpenGL renderer, frame presentation, image loading and audio.
- `nuRCADEPlayer`: Windows FPS player executable that loads and runs nuRCADE worlds.

### Requirements

- Windows
- CMake 3.20 or newer
- Visual Studio with the Desktop development with C++ workload
- Windows SDK

### Generate Visual Studio Project Files

From a Developer PowerShell or any shell where CMake can find Visual Studio:

```powershell
cd C:\repo\nurcade
cmake --preset vs2026-x64
```

This creates the generated Visual Studio files in:

```text
C:\repo\nurcade\out\build\vs2026-x64
```

With CMake 4 and Visual Studio 2026 the generated solution file may use the new `.slnx` format:

```text
out\build\vs2026-x64\nuRCADE.slnx
```

### Build Debug and Release

```powershell
cmake --build --preset vs2026-x64-debug
cmake --build --preset vs2026-x64-release
```

The executables are generated here:

```text
out\build\vs2026-x64\Debug\nuRCADEPlayer.exe
out\build\vs2026-x64\Release\nuRCADEPlayer.exe
```

The engine library is generated here:

```text
out\build\vs2026-x64\Debug\nuRCADEEngine.lib
out\build\vs2026-x64\Release\nuRCADEEngine.lib
```

The Windows support helper library is generated here:

```text
out\build\vs2026-x64\Debug\nuRCADEWinSupport.lib
out\build\vs2026-x64\Release\nuRCADEWinSupport.lib
```

Run the executable from the repository root so it can find the self-contained demo world package:

```powershell
cd C:\repo\nurcade
.\out\build\vs2026-x64\Release\nuRCADEPlayer.exe
```

You can also pass a world package directly:

```powershell
.\out\build\vs2026-x64\Release\nuRCADEPlayer.exe .\res\worlds\demo_embedded\demo.world.json
```

### Linux

The Linux player opens an SDL 3 window and renders in OpenGL. It plays the same game as
the Windows player: the landing, the guide robot and its hologram, weapons, pickups, lifts,
recovery stations, the mission ending with its best scores, music and sound effects.
The keys are the same too.

The menu bar has the same **File**, **Audio** and **View** commands as on Windows, apart
from those listed below. Use the mouse, or tap **Alt** and choose with the arrows and
**Enter**. **Alt** with the first letter of a menu opens it. The game waits while a menu is
open. In fullscreen, **Alt** brings up the menu bar. **File → Open project** needs the
`zenity` package or a desktop portal.

Still available only on Windows:

- the spoken messages and the classic software renderer
- pictures and GIF recordings (**F2** and **F3**)
- MP3, WMA and MIDI files. The demo uses only WAV and Ogg Vorbis, which play on both systems.

On Ubuntu 26.04:

```bash
sudo apt install g++ cmake ninja-build libsdl3-dev libopengl-dev libgl-dev libstb-dev fonts-dejavu-core
cmake --preset linux-x64
cmake --build --preset linux-x64
ctest --test-dir out/build/linux-x64
./out/build/linux-x64/nuRCADEPlayer res/worlds/demo_embedded/demo.world.json
```

For the OpenGL demo, pass `res/worlds/demo_embedded/school.world.json`. On WSL, start the player with
`GALLIUM_DRIVER=d3d12` to use the graphics card instead of software rendering.

In a lift, choose the floor with a click, **1-9** or the arrows and **Enter**, or press
**Esc** to stay. At a recovery station press **Enter** to save or **Esc** to refuse.
Use `--continue`, `--layer=`, `--hour=`, `--size=`, `--fullscreen`, `--skip-intro`, `--quality=fast` or `--language=`
to choose how the game starts. As on Windows, `--dev` adds the **Game** and **Level** menus
and enables **F7** and `--immortal`. It also enables **Ctrl+1-9**, which jumps to a level. `--screenshot=file.bmp` saves one image and quits, and `--after=seconds` lets the
game run before it. Best scores and the saved game are kept in `~/.local/share/nurcade`.

### Language

The player, the demo and the editor are in English. A game can bring an Italian translation in its `languages`
folder, beside the world files and beside `game.json`:

- `it.json` has the texts of the world: a JSON object from each English text to its translation.
- `it-player.json` has those of the player, such as `"Find the {} key": "Trova la chiave {}"`. Each `{}` takes a part of the text.
- `it/` has recorded words: `languages/it/effects/line.wav` replaces `effects/line.ogg`.

With a translation, **View → Language** changes the texts at once and the player remembers the choice. The first time
it follows the language of the system. `--language=en` or `--language=it` chooses for one session only. A text without a
translation stays in English, and is read by the English voice. `-DNURCADE_ITALIAN_VOICES=ON` in CMake adds Italian voices.

### OpenGL renderer

The player defaults to the Windows OpenGL 3.3 core renderer. It draws static world geometry,
transparent walls, and billboard sprites with color-key cutouts or texture alpha.
Both renderers select the same directional view for the sprite's current animation frame.
First-person weapons share the same animation, screen placement, and movement bob.
Transparent wall faces show their interior material when viewed from behind.
An open door is as wide as the opening in its last frame: the opaque frame stops bodies,
shots and sight. The player reads the width from the texture alpha.
Animated doors use the same opening state and texture frames as the ray caster.
Locked door overlays follow the shared keyring.
Walls, floors, ceilings, and sprites use the level's brightness and distance shading.
Open areas show the level's horizon texture, which scrolls as the camera turns.
The OpenGL renderer uses the ray caster's wall height scale and horizontal angle
mapping to align the two views.
Use `--renderer=software` to select the classic renderer explicitly.
During play, use **View → Renderer** to switch between the ray caster and
OpenGL in the current session.

OpenGL draws the 3D scene at display resolution with 4x antialiasing. On a slower
computer, choose **View → Quality → Fast** or launch with `--quality=fast` to cap
the scene at 1080 lines without antialiasing and contact shading.

A loading screen with a progress bar covers the window until the world is ready.
The Windows player starts in borderless fullscreen. Press **Esc** to return
to a window or launch with `--windowed`. The pointer reappears when moved and
hides after 2.5 seconds of inactivity over the player.

OpenGL fullscreen uses the whole screen for the 3D view and reveals more of
the world to either side as the viewport gets wider. The minimap, objective,
player status, ammo, keys, and recent messages are overlaid on the scene.
The HUD is drawn at the window's native resolution.

The `nuRCADEOpenGLPreview` target can export the same test room used by the
mesh tests. From a build's executable directory:

```powershell
.\nuRCADEOpenGLPreview.exe --export-room .\room-preview
.\nuRCADEPlayer.exe --renderer=opengl .\room-preview\room.world.json
.\nuRCADEOpenGLPreview.exe --cutout .\cutout-room.png
.\nuRCADEOpenGLPreview.exe --glass .\glass-room.png
.\nuRCADEOpenGLPreview.exe --layers .\layered-room
```

The glass preview uses the cutout room with a semitransparent pane in its
center opening. It checks blending and occlusion with the sprite on either side.
The layered room compares both renderers with two transparent cells in sequence
and with a raised wall behind a lower wall.

### Diagonal wall segments

Select a block in the editor and use **Block → Add diagonal**. The inspector
edits the segment endpoints, bottom and top heights, and texture key. Endpoint
coordinates range from 0 to 1 within the cell, with X increasing east and Y
increasing south. Heights use the same world units as wall spans. OpenGL draws
both sides of the segment. Turn on **Collision** for a segment that should
block movement and line of sight in the map plane. Each endpoint stays finite,
so a character with enough clearance can go around it.

A segment may show a part of its image: `u` gives the horizontal range from the first end to the second, and `v` the
vertical range from the top to the bottom. An image continues along a round wall made of many segments.

The first save with a segment creates a version 3 world through **Save As**.
Open that file with `--renderer=opengl`. To use the same map with the tagged
classic player, choose **File → Export world as version 2**. The editor lists
omitted segments by block and identifies which omissions remove a collision
barrier. Save the export beside the
source world to use the same relative asset paths.

### Ramps

In the editor, select a block with a floor texture and enable **Block → Ramp →
Sloped floor**. Choose the uphill direction and enter the rise in world units.
The ramp occupies one cell and starts at that block's floor height. Match the
neighboring floor to the low end, then set the floor at the high end to the
base height plus the rise. The player can cross edges where the floor heights
match. For a wider ramp, place the same block in parallel cells.

Set **Steps** to draw the ramp as a staircase. A step of about 18 cm looks right,
which is 36 units in the demo, where a cell is 2.6 m. The player and the enemies
climb it as they climb a slope.

On a level with ramps or stairs, heights count for everything: a wall or a raised
floor hides and protects what is behind it, and people on a rampart can shoot over
its parapet. In the world file, `"sideTexture"` of a `floor` gives another image to
its sides, for a rampart paved on top and built of blocks. Each place still has one
floor only, so nobody can walk both over a bridge and under it. A level without
ramps can ask for the same with `"raisedFloors": true`.

Save the ramp world as version 3 and play it with `--renderer=opengl`. **File →
Export world as version 2** lists each ramp it removes. The exported cell keeps
its floor texture and low-edge height as a flat floor.

### Decorative columns

In the editor, select a map cell and choose **Columns → Add at selected cell**.
Edit X and Y in cell coordinates to move the column within the level. Radius
and height are positive world units, and the texture is an opaque ID from
**Library**. The column stands vertically at the floor height under its center.
It appears in the 3D Map View and in OpenGL. Enable **Collision** in the
**Columns** table to block movement within its radius.

Columns are saved in version 3 as a `columns` array inside their level, or at
the root of a single-level world. **File → Export world as version 2** reports
the columns it removes.

### Static glTF models

Open a world and select a map cell. In **Models**, choose **Import GLB at
selected cell**, then edit **X**, **Y**, **Yaw (°)** and **Scale**. X and Y are
cell coordinates, positive yaw is clockwise on the map, and scale is the
height in cells. The model stands on the floor at its center. Enable
**Collision** in the **Models** table to block movement at the model's
horizontal bounds, which follow its yaw and scale.

The importer reads a glTF 2.0 binary with one static triangle primitive and an
embedded opaque base-color texture. It applies the scene node transform and
converts the mesh and base color to nuRCADE assets. Save beside the original
world to keep the relative texture paths. The 3D Map View and OpenGL display the
model. A version 2 export lists and omits the model placements and geometry.

Placed objects default to decorative, and the version 2 export reports any solid objects it removes.

### 3D models for sprites

In an OpenGL world, an imported model can replace a sprite set. Choose the set in
**Sprites** and pick a model under **3D model**, or import a static GLB there.
Set its height relative to the sprite and its yaw. Use -90 degrees for a glTF
model that faces +Z. In JSON, `"hover": {"elevation": 0.1, "amplitude": 0.03, "seconds": 3, "turnSeconds": 6}`
lifts a model, moves it up and down and turns it around itself. The 3D Map View shows the model at rest. Models are made in
other programs; animations, sounds and fragments are authored in JSON under
`spriteModels`, and the editor keeps them. Choosing another model removes the
animations tied to the old one.

### Footsteps

While the player moves, the game chooses a sound from the current floor. In
the block editor, the selector next to **Floor** can use the texture name
(`auto`) or set `stone`, `tile`, `metal`, `wood` or `silent`. The equivalent
JSON field is `floor.footstepMaterial`. An unrecognized texture name uses stone.
Walkways on the dropship use metal.

### Point lights

Select a model in **Models**, open its **Point light** settings and enable the
light. Set its color in RGB hex, range in cells and intensity. Height is
relative to the model, with 0 at the floor and 1 at the top. Disabling the
light preserves its settings. OpenGL draws direct illumination with a soft
falloff from up to 16 nearby lights per view. Each of them
casts soft shadows from opaque, static geometry. A shadow map is built
when its light first comes near. The editor shows the light in the 3D Map View.

### Demo worlds

Launch the OpenGL player without a map to start `school.world.json`. `--renderer=software` starts the classic demo,
`demo.world.json`. Both are in `res/worlds/demo_embedded` with their images, sounds and models, open in the editor and are
part of the installer. [Asset credits](res/worlds/demo_embedded/ASSET_ATTRIBUTIONS.md)

The HUD shows the game's time of day. It advances one game minute every five seconds of play. F4 jumps to the next of
08:00, 12:00, 18:00 and 19:30.

The `panorama360` option of a layer uses a 2:1 equirectangular image. OpenGL samples it in the viewing direction as the
player turns and looks up or down.

#### Stories across worlds

Any world can have an optional `mission` object next to `gameGoal`, and lead to the next one:

| Field | Meaning |
|---|---|
| `title`, `briefing` | Orders shown at the start, one string per line |
| `nodeSpriteSet` | The goal stays locked until every `explosive` sprite of this set is destroyed |
| `remarks` | What the guide says once near a place: `layer`, `xCell`, `yCell`, `radiusCells` and `text` |
| `captive` | Somebody to rescue, with a `name` and the `thanks` they say. The goal stays locked until the player reaches the sprite named `mission_captive`. A sprite named `mission_companion` on every other level shows the same person following the player |
| `captive.voice` | `captive`, a woman, or `captive_man`, a man |
| `purge` | Reaching the goal kills every enemy of the level, in a wave that starts from the player, before the final count. `message` is what the guide says, and `sound` a file relative to the world |
| `ending` | Reaching the goal plays `sound`, a file relative to the world, and the guide says `message`. The enemies stand still for `seconds`, 6 by default, and then comes the final count |
| `exitName`, `exitObjective` | The goal on the status panel, and what to do there |
| `completionTitle` | Title of the final count |
| `nextWorld`, `nextWorldPrompt` | World file to open after the count, in the same folder, and the text after "ENTER:" |
| `firstWorld` | World where a new mission starts |
| `restartOnDeath` | Any number of attempts, from the entrance or the latest passage |
| `losesWeapons` | The weapons of the previous world stay behind |

`gameGoal` is one cell, or a strip of cells when it has `rows`. The whole carriage of a train can be
a goal, so that it leaves as soon as the player is on board.

A layer transition with `automaticSeconds` and no `trigger` moves the player by
itself after that time, to the same position on the other level. A ride
through a tunnel can use it.

A layer transition with a `passage` is a corridor without a way back. Both levels
draw the same corridor: `row`, `column`, `rows` and `columns` are its cells between
the two doors, `entrance` is the door to close, and `arrival` is where the same cells
begin in the next level. When the player is inside, the door behind closes and the next
level takes over. After a lost life the player starts again from there.

An entry of `playerWeapons` may set `initialAmmo`, the rounds found with the weapon.
A model with `backdrop` is scenery around the map, so its middle may be outside it.

A door may have leaves that turn on hinges instead of an animated image. The door has one frame, an image with an
opening, and each leaf is a model placed at its hinge with `swingDegrees`, the angle for a push from the south or
the east. From the other side the leaf turns the other way,
unless the model has `"swingsOneWay": true`, as for the heavy door of a vault. When the hinge is outside the cell of the door,
`"door": {"row", "column"}` names that cell. The classic renderer does not draw models, so it shows only the opening.

A light model, such as a carton, may have `crush`: whoever walks over it flattens it. `asset` is the model that remains, and
the optional `sound` is a file relative to the world. The model must not have `collision`. It stays flat in a saved game.

`"visibleCells": 12` on a model stops drawing it beyond twelve cells. It suits small things such as tufts of grass.
A level with `"haze": {"color": "#C6CFD6", "startCells": 6, "fullCells": 46, "strength": 0.8}` fades in the distance.

Four more fields fill the air of a level in OpenGL:

- `"clouds": {"least": 0.1, "most": 0.9, "minutes": 5}` covers the sky with few clouds, then many, then few again. `minutes` is the time from one clear sky to the next. The level needs a `solarSkyMask`.
- `"sunRays": 1.5` shows the rays of the sun in the dust, from 0 to 5.
- `"vapors": [{"kind": "steam", "xCell": 4.5, "yCell": 3.5, "elevationCells": 0.6, "everySeconds": 5, "toward": [1, 0.3, 0]}]` lists sources of `steam` or `smoke`. Without `everySeconds` they never stop. `riseCells`, `widthCells`, `spreadCells`, `density`, `seconds`, `driftXCells`, `driftYCells` and `color` shape them.
- `"beams": [{"xCell": 4.5, "yCell": 3.5, "elevationCells": 0.95, "yawDegrees": 0, "pitchDegrees": -90, "angleDegrees": 40, "reachCells": 2}]` lists lamps that throw a cone of light. `light` is the light on what they meet and `glow` is the light in the air. `sweepDegrees` and `sweepSeconds` swing a searchlight, and 360 degrees make it turn. `faulty` makes it tremble.

A sprite with a `recording` plays a message for the player. A drive flies into the guide robot, which reads the pages aloud and
projects them. With `"fixed": true` the sprite is a terminal and stays where it is. The messages are in the `recordings`
object of the world:

| Field | Meaning |
|---|---|
| `title`, `subtitle` | The first lines of every page |
| `pages` | One or more, each with a `heading`, a `text` and an optional `picture`, relative to the world |
| `readable` | Below 1 the file is damaged and breaks off in the last page, at that share of the whole |
| `found`, `after` | The message when the player takes it, and what the guide says at the end |
| `objective`, `hint` | With an `objective`, the goal stays locked until the player has heard it. The guide leads there and says the `hint` |
| `key` | A key for whoever listens, such as `green` |
| `revealsNodes` | Nobody knows about the nodes of the mission before |

An enemy may have a `launcher`, plasma that it shoots from its shoulders besides its own attack: `damage`, `intervalSeconds`,
`speedCells`, `rangeCells`, `color` and the `muzzles`, each `[aside, up, ahead]` as fractions of its size.

Models can use OpenGL PBR with highlights, a tangent-space normal map and the glTF roughness (green) and metallic (blue)
channels. The model's optional material stores texture IDs and scalar factors
with the world. Model assets without that material retain their original
shading.

### Optional neural text-to-speech

nuRCADE uses `sherpa-onnx` neural TTS for spoken event messages. One model reads for everybody. nuRCADE changes its pitch and speed, and makes the pilot sound like a machine. Sound effects and background music still use the Windows audio stack. On x64, CMake downloads the official shared SDK and the deep male Piper `en_GB-alan-medium-int8` voice when no local installation is found, then places the DLLs and model beside the player. Downloads are cached inside the build directory. A local installation can still be provided through the `sherpa-onnx` pkg-config package or `SHERPA_ONNX_ROOT`.

The bundled build needs no environment variables. These optional overrides select another compatible model:

```powershell
$env:NURCADE_TTS_MODEL = 'C:\tts\voice\model.onnx'
$env:NURCADE_TTS_TOKENS = 'C:\tts\voice\tokens.txt'
$env:NURCADE_TTS_DATA_DIR = 'C:\tts\voice\espeak-ng-data'
```

Models using a lexicon can set `NURCADE_TTS_LEXICON` instead of `NURCADE_TTS_DATA_DIR`. To force the native Windows backend at build time:

```powershell
cmake --preset vs2026-x64 -DNURCADE_ENABLE_NEURAL_TTS=OFF
```

Use `nuRCADEPlayer.exe --tts-test` to speak a startup test phrase. After the first spoken event, the HUD reports `TTS SHERPA` or `TTS SAPI`, reflecting the backend that actually succeeded. If the player falls back to SAPI, it also emits a debug diagnostic explaining which sherpa asset or initialization step failed.

Sherpa-onnx also publishes static Windows libraries, so static linking is possible, but the default nuRCADE package currently uses the official shared SDK and bundles the required DLLs beside `nuRCADEPlayer.exe`.

Developer controls are hidden during normal play. Start the player with
`nuRCADEPlayer.exe --dev` to expose the **Game** cheat menu and the dynamic
**Level** menu. Options such as `--immortal` take effect only together with
`--dev`.

### Other Presets

Available presets can be listed with:

```powershell
cmake --list-presets
```

Current presets include Visual Studio 2026 and Visual Studio 2022, each with x64 and Win32 variants:

```text
vs2026-x64
vs2026-win32
vs2022-x64
vs2022-win32
```

## Editor and unified solution

The C# WPF editor (`tools/NuRcade.Editor`) is **part of the same generated Visual Studio solution** as the engine. The CMake build adds the editor projects via `include_external_msproject`, so opening `out\build\vs2026-x64\nuRCADE.slnx` shows:

- `Engine/` — `nuRCADEPlayer`, `nuRCADEEngine`, `nuRCADEWinSupport`, `nuRCADETests`
- `Editor/` — `NuRcade.Editor.Core`, `NuRcade.Editor`, `NuRcade.Editor.Tests`
- `PACKAGE` (top-level) — builds the installer via CPack

Building the solution from Visual Studio (or `cmake --build`) compiles the engine in C++ and the editor in .NET 8 in one shot, and also runs `dotnet publish` for the editor into `<build>/editor_publish/` as a self-contained Win-x64 single-file `.exe`.

The **Map** inspector edits each level's panorama and solar sky mask. **Game
opening** selects the starting level and the models for the landing and ramp.
The ramp's JSON fields set its hinge and optional camera position. **Models**
lets you reuse an imported model and edit its material maps, reflection,
walkway and instance lighting. Use texture keys from the palette for masks
and material maps.

In **3D Map View**, click a model to select its instance. Choose **Move** to
drag it along the floor, **Rotate** to turn it by dragging sideways, or
**Scale** to resize it by dragging up or down. **Escape** cancels a drag.
Enable **Frame during orbit** to show the level outline while dragging the
background. The textured view returns on release.

Use **Edit → Edit as JSON** for the world or level's HUD message log
(`messageLog`) and turn-rate overrides (`playerTurn`). **Run Game**
exports a playable package using the configured starting level.

### Requirements for the editor

- .NET 8 SDK in `PATH` (`dotnet --version`).

## Packaging the installer

`include(CPack)` registers a `PACKAGE` target / `cpack` command that produces a redistributable bundle containing:

- `nuRCADEPlayer.exe`
- `res/worlds/demo_embedded/` (the self-contained world package: map/layer JSON, wall and sky textures, sprite metadata and bitmaps, weapon definitions, sound effects, background music, and HUD frames)
- `res/examples/` (legacy/test fixtures kept separate from runnable world packages)
- `editor/NuRcade.Editor.exe` (self-contained, no .NET runtime required on the target machine)
- the Visual C++ runtime, so the player starts on a PC that has never had it
- `LICENSE.txt`, [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md) and `licenses/`

The two configured generators are `NSIS` (Windows installer `.exe`) and `ZIP` (portable archive).

### Requirements for the installer

- .NET 8 SDK on the build machine.
- [NSIS](https://nsis.sourceforge.io) on the build machine (only for the `.exe` installer — the ZIP works without it).

### Build the installer

From the repository root:

```powershell
cmake --preset vs2026-x64
cmake --build --preset vs2026-x64-package
```

The package preset builds the same top-level `PACKAGE` project that appears in
the generated Visual Studio solution. If you prefer to call CPack directly, run:

```powershell
cmake --build --preset vs2026-x64-release
cpack --config out\build\vs2026-x64\CPackConfig.cmake -C Release
```

Equivalently, in Visual Studio: build the `PACKAGE` project under the top-level CMake folder. The resulting artifacts land next to the solution:

```text
out\build\vs2026-x64\nuRCADE-1.2.0-win-x64-setup.exe
out\build\vs2026-x64\nuRCADE-1.2.0-win-x64-setup.zip
```

The NSIS installer registers an uninstaller and three Start-menu shortcuts: **nuRCADE Player**, **nuRCADE Player (demo world)**, and **nuRCADE Editor**.

### Microsoft Store package

[`packaging/msix`](packaging/msix/README.md) builds, tests and describes the MSIX package for the Microsoft Store. nuRCADE is not in the Store yet. The [privacy policy](PRIVACY.md) covers both versions.

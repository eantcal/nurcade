# Microsoft Store texts

Texts for Partner Center. The names of sections and fields are the ones used there. Descriptions must be
plain text, without links.

## Properties

| Field | Value |
|---|---|
| Category | Games > Shooter |
| Privacy policy URL | https://github.com/eantcal/nurcade/blob/main/PRIVACY.md |
| Website | https://github.com/eantcal/nurcade |
| Support contact info | https://github.com/eantcal/nurcade/issues |
| System requirements | Keyboard; the editor also needs a mouse. A graphics card with OpenGL 3.3 |

## Age rating

Answer the questions for a game. The answers that matter:

- Violence against humans, androids and fantasy creatures, seen in first person, with firearms and a knife.
- Blood and gore are shown: some enemies lose an arm and leave pools of blood. Expect a rating for adults
  or older teenagers.
- No sex, drugs, gambling, bad language, purchases, chat, sharing with other players or location.

## Submission options: restricted capabilities

Capability: `runFullTrust`

```text
nuRCADE is a classic Win32 desktop game with a WPF world editor, packaged as MSIX. It is not a UWP app, so it needs runFullTrust to run.

The capability is used to:
- run the game, which draws with OpenGL and Direct2D and plays sound with the Windows audio interfaces;
- open, edit and save world files chosen by the user in any folder;
- start the game from the editor to try a world;
- save screenshots and recordings in the Pictures folder when the user asks for them.

nuRCADE collects and transmits no data and makes no network connections.
```

## Notes for certification

```text
No account is needed. The game opens on a flight: press Enter to skip it, and Enter again to begin. Move with the arrow keys, fire with Space, press Esc to leave.
The package has two Start menu entries: nuRCADE is the game, nuRCADE Editor is the world editor.
```

## Store listing (English)

### Product name

nuRCADE

### Short description

Limit 1000 characters. The first 270 are shown at once.

```text
A first-person shooter in the spirit of the 90s, with the engine and the editor to build your own. Escape from a crash at dusk, cross a school and an old church, and find the way out through the sewers.
```

### Description

Limit 10,000 characters.

```text
nuRCADE is a first-person shooter, the engine that runs it, and an editor to build your own worlds. All of it is free and open source.

THE DEMO
A missile brings down your dropship at dusk, in the yard of a school. You have a knife and a talking robot as your guide, and every door locks behind you.
- One complete chapter: the school, an old churchyard and its church, and the sewers under the city.
- Soldiers, androids and flying sentinels.
- A knife, a submachine gun, a sniper rifle with a scope and a flashlight.
- A second world for the classic ray caster, with keys and lifts.
- Save at almost any point.

TWO RENDERERS
- OpenGL: sunlight, shadows, 3D models and widescreen at the full resolution of your display.
- Classic ray caster: the look of the early 90s, one wall slice at a time.

MAKE YOUR OWN
- Draw maps on a grid, floor by floor, and see them in 3D.
- Place walls, doors, lifts, lights, enemies, weapons and 3D models.
- Start the game from the editor with one click.
- Export a playable copy to share.

nuRCADE needs a keyboard, a mouse for the editor and a graphics card with OpenGL 3.3. It collects no data.
```

### Product features

Up to 20 items of 200 characters.

```text
A complete first-person chapter to play
OpenGL renderer with sunlight, shadows and 3D models
Classic ray caster with the look of the 90s
Talking robot guide with a holographic map
World editor with 3D preview included
Save and continue at almost any point
Screenshots and GIF recordings with one key
Free and open source, no ads, no data collection
```

### Keywords

Up to 7.

```text
FPS
retro shooter
raycasting
first-person
level editor
game engine
open source
```

### Copyright and trademark info

```text
Copyright (c) Antonino Calderone. Released under the MIT License.
```

### Screenshots

PNG, at least 1366 x 768, and four or more. The `screenshots` folder has smaller images for the README, so
take new ones with F2 in fullscreen:

1. The wreck of the dropship in the yard at dusk.
2. A fight in a corridor, with the robot beside you.
3. The church.
4. The sewers with the flashlight on.
5. The editor with a floor plan and its 3D view.

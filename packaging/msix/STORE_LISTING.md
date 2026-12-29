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
A first-person shooter in the spirit of the 90s, with the engine and the editor to build your own. Escape from a crash at dusk, fight through five buildings, close the Breach and bring your partner home.
```

### Description

Limit 10,000 characters.

```text
nuRCADE is a first-person shooter, the engine that runs it, and an editor to build your own worlds. All of it is free and open source.

THE BREACH
A missile brings down your dropship at dusk, in the yard of a school. With a knife and a talking robot as your guide, reach the company on the coast that is about to open a passage to an alien world.
- An escape through a school, an old church, the sewers and a hospital full of strange patients, then a drive to an airfield and a stolen dropship.
- Five buildings linked by a maglev train: headquarters, annex, research building, archives and prison.
- Keys, lifts, secure doors, dark storage floors and a flashlight.
- Soldiers, infected soldiers, androids, flying sentinels and aliens that come through passages in time.
- A knife, firearms, a sniper rifle with a scope and an alien plasma gun taken from its owner.
- Your partner, a scientist, to free from a cell and lead to safety.
- Save at almost any point. No lives to count.

TWO RENDERERS
- OpenGL: sunlight, shadows, 3D models and widescreen at the full resolution of your display.
- Classic ray caster: the look of the early 90s, one wall slice at a time.

MAKE YOUR OWN
- Draw maps on a grid, floor by floor, and see them in 3D.
- Place walls, doors, lifts, lights, enemies, weapons and 3D models.
- Start the game from the editor with one click.
- Export a playable copy to share.

nuRCADE needs a keyboard, a mouse for the editor and a graphics card with OpenGL 3.3. The game is in English and Italian, with English voices. It collects no data.
```

### Product features

Up to 20 items of 200 characters.

```text
A complete first-person story in five buildings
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

1. The dropship on the rooftop at dusk.
2. A fight in a corridor, with the robot beside you.
3. The maglev terminal.
4. Elena behind the bars of the cell.
5. The editor with a floor plan and its 3D view.

## Store listing (Italiano)

Optional: the package only declares English, because the voices and the editor are in English. Add Italian to the listing by
hand to use these texts.

### Short description

```text
Uno sparatutto in prima persona nello spirito degli anni '90, con il motore e l'editor per crearne uno tuo. Scampa a uno schianto al tramonto, attraversa cinque edifici, chiudi la Breccia e porta in salvo la tua compagna.
```

### Description

```text
nuRCADE è uno sparatutto in prima persona, il motore che lo fa girare e un editor per costruire i tuoi mondi. È tutto gratuito e open source.

THE BREACH
Al tramonto un missile abbatte la tua astronave nel cortile di una scuola. Con un coltello e un robot parlante come guida, raggiungi l'azienda sulla costa che sta per aprire un passaggio verso un mondo alieno.
- Una fuga attraverso una scuola, una vecchia chiesa, le fogne e un ospedale pieno di strani pazienti, poi un viaggio in auto fino a un aeroporto e una navetta da rubare.
- Cinque edifici collegati da un treno a levitazione: sede centrale, annesso, centro di ricerca, archivi e prigione.
- Chiavi, ascensori, porte di sicurezza, magazzini al buio e una torcia.
- Soldati, soldati infetti, androidi, sentinelle volanti e alieni che escono da passaggi nel tempo.
- Un coltello, armi da fuoco, un fucile di precisione con cannocchiale e un fucile al plasma alieno da togliere al suo proprietario.
- La tua compagna, una scienziata, da liberare dalla cella e portare in salvo.
- Salvataggio quasi in ogni momento. Nessuna vita da contare.

DUE MODI DI DISEGNARE
- OpenGL: luce del sole, ombre, modelli 3D e formato panoramico alla piena risoluzione dello schermo.
- Ray caster classico: l'aspetto dei primi anni '90, una striscia di muro alla volta.

CREA IL TUO GIOCO
- Disegna le mappe su una griglia, piano per piano, e guardale in 3D.
- Sistema muri, porte, ascensori, luci, nemici, armi e modelli 3D.
- Avvia il gioco dall'editor con un clic.
- Esporta una copia giocabile da condividere.

nuRCADE richiede una tastiera, un mouse per l'editor e una scheda grafica con OpenGL 3.3. Il gioco è in italiano e in inglese, con le voci in inglese. Non raccoglie dati.
```

### Product features

```text
Una storia completa in prima persona, in cinque edifici
Grafica OpenGL con luce del sole, ombre e modelli 3D
Ray caster classico con l'aspetto degli anni '90
Robot guida parlante con mappa olografica
Editor di mondi con anteprima 3D incluso
Salva e riprendi quasi in ogni momento
Schermate e registrazioni GIF con un tasto
Gratuito e open source, senza pubblicità né raccolta di dati
```

### Keywords

```text
FPS
sparatutto retro
raycasting
prima persona
editor di livelli
motore di gioco
open source
```

# Microsoft Store package

This folder builds the MSIX package of nuRCADE for Windows x64. One package holds the player, the editor
and the demo, with two entries in the Start menu.

| Field | Value |
|---|---|
| Package identity name | `AntoninoCalderone.nuRCADE`, **to be reserved** |
| Publisher | `CN=006FC507-ECB1-41CF-9858-405FEB4A81E5`, the account that publishes nuBASIC |
| Publisher display name | `Antonino Calderone` |
| Smallest Windows version | Windows 10 1809 |

The identity is written only in [`AppxManifest.xml.in`](AppxManifest.xml.in). Partner Center refuses the
package unless it matches the one under **Product management > Product identity**.

## Before the first submission

- [ ] Reserve the name nuRCADE in Partner Center and compare the identity with the manifest.
- [ ] **Berserk soldier.** Its [licence note](../../res/worlds/demo_embedded/sprites/soldier/SPRITE_ASSETS_LICENSE.md)
      says to check or replace the images before publishing them. They also look much like the soldiers of Doom.
- [ ] **Super shotgun.** Its [licence note](../../res/worlds/demo_embedded/weapons/super_shotgun/WEAPON_ASSETS_LICENSE.md)
      says the same.
- [ ] **Tusked brute, pistol and submachine gun.** Write down where their images come from. Nothing in the
      repository says it.
- [ ] **Voice.** The licence of `en_GB-alan-medium` is not clear: its source folder says "All Rights
      Reserved", in a repository under CC BY-SA 4.0. Get an answer from the authors, choose another voice, or
      build with `-WithoutNeuralVoice`. The game then uses the voice of Windows.
- [ ] Install the package on a PC without developer tools and play for a while.
- [ ] Run the certification kit, as shown below.

## Build

```powershell
cmake --build --preset vs2026-x64-release
cmake --install out/build/vs2026-x64 --config Release --prefix out/msix/stage
./packaging/msix/New-MsixPackage.ps1 -StageDir out/msix/stage -OutputDir out/msix/package
```

It needs PowerShell 7 and the Windows SDK. The version comes from `CMakeLists.txt`; its fourth number
stays zero, because the Store uses it. Raise the version for every submission.

The Windows build on GitHub also makes the package, as `nurcade-store-x64`. The package is not signed:
Microsoft signs it after the certification, so there is no certificate to buy. An unsigned package cannot
be installed with a double click.

`make_assets.py` draws the icons in `Assets` from the logo in `branding`. Run it after changing the logo.

## Test

With Developer Mode on in Windows, this installs the package, opens the player and the editor for a few
seconds, and removes everything:

```powershell
./packaging/msix/Test-MsixInstallation.ps1 -Package out/msix/package/nuRCADE_1.2.0.0_x64.msix -Launch
```

The complete test needs a PowerShell window opened as administrator. It signs a package with a temporary
certificate, trusts that certificate while the test runs, and starts the Windows App Certification Kit:

```powershell
./packaging/msix/Test-MsixInstallation.ps1 -Signed -StageDir out/msix/stage -Launch -RunWack
```

Add `-Keep` to leave nuRCADE installed and try it.

## Submit

1. In Partner Center, open nuRCADE and start a submission.
2. Under **Packages**, upload the `.msix`.
3. Copy the texts from [`STORE_LISTING.md`](STORE_LISTING.md), with the reason for `runFullTrust`.
4. Answer the age rating questions. The same file suggests the answers.

## Differences from the normal installer

- Windows keeps the saved game and the best scores in the storage of the app, and deletes them when the
  app is uninstalled.
- The installed worlds are read-only. Save a copy from the editor to change them.
- A demo exported from the editor gets a shortcut on the desktop. The one for the Start menu stays inside
  the storage of the app and does not show up.
- `nurcade.exe my.world.json` opens a world from any terminal.

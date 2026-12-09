# Aeterna Noctis - Ultrawide Fix v1.0.1

**Download:** [v1.0.1 on the Releases page](https://github.com/Kejczo/Mods/releases/tag/AeternaNoctis-UltrawideFix-v1.0.1) (the `.zip` under Assets)

![Screenshot at 3440x1440](images/screenshot.png)

Makes Aeterna Noctis fill ultrawide screens (21:9, e.g. 3440x1440 or
2560x1080) without stretching the image and without black bars.

## What it does

- Gameplay: the game no longer forces a 16:9 picture with black bars. The
  camera shows the world at your screen's aspect ratio (Hor+): you see more on
  the left and right, nothing is stretched.
- Light and darkness effects (volumetric lights, occlusion) cover the full
  width.
- Gameplay HUD: moved to the screen edges by default (health, skills, potions
  and currency on the left, zone and quest texts on the right). Can be set to
  "between" or "center" - see CONFIGURATION.
- Menus (pause, map, quests, abilities, gems, options, save slots), dialogs and
  interaction prompts stay in the centered 16:9 area at their original size,
  like in the original game.
- Screen fades and menu backgrounds cover the full width.
- The title screen artwork is 16:9, so the title screen keeps dark sides.
- Cutscene videos keep their 16:9 shape (bars at the sides) instead of being
  stretched.

The mod only does something when the game runs wider than 16:9. On a 16:9 or
16:10 screen it does nothing. It costs about 0.1 ms per frame.

## Installation

1. Open the game folder: in Steam, right-click Aeterna Noctis > Manage >
   Browse local files.
   (Usually C:\Program Files (x86)\Steam\steamapps\common\Aeterna Noctis)
2. Copy version.dll, AeternaNoctisUltrawide.dll and ultrawide.ini into that
   folder, next to "Aeterna Noctis.exe".
3. Start the game and play in fullscreen (Options > Graphics > Fullscreen).
   The game only offers 3840x2160, 3200x1800, 1920x1080 and 1280x720. Pick:

```
Monitor               In-game resolution    You get
3440x1440             3840x2160             3440x1440 (native)
3840x1600             3840x2160             3840x1600 (native)
2560x1080             1920x1080             2560x1080 (native)
```

Resolutions higher than the monitor are reduced to the monitor's resolution; lower ones keep their height and are widened to the monitor's aspect ratio (1920x1080 becomes 2580x1080 on a 3440x1440 monitor, then scaled up without stretching). The options menu keeps showing the resolution you picked, e.g. 3840x2160.

## Configuration (ultrawide.ini)

```
[Ultrawide]
Enabled=1        1 = mod on, 0 = mod off
Hud=edges        edges   = HUD at the screen edges
                 between = halfway between the edges and the center
                 center  = HUD in the centered 16:9 area (original position)
HudAspect=0      Width of the area the HUD spreads over with Hud=edges, as an
                 aspect ratio, e.g. 21:9, 2.0 or 16:10. 0 = the whole screen.
                 Useful on very wide screens to keep the HUD closer to the
                 center. Hud=between moves the HUD half of that distance.
ForceNativeAspect=1
                 1 = widen the game's 16:9 fullscreen resolution to the
                 monitor's aspect ratio. 0 = leave the resolution alone.
```

```
[Debug]
Log=1            1 = write a short ultrawide_log.txt into the game folder
```

Hud and HudAspect can be changed while the game is running: save the file and
the HUD moves within about two seconds. The other settings need a restart.
The ini file is optional; without it the values above are used. Comments in
the file must be on their own lines (starting with ;), not after a value.

## Uninstall

Delete version.dll, AeternaNoctisUltrawide.dll, ultrawide.ini and
ultrawide_log.txt from the game folder. The mod does not modify any game files
or saves, so it can be added or removed at any time.

## Compatibility

- Made for the Steam version 3.15.0 of Aeterna Noctis (Windows); also works
  with 3.11.0. Other versions are untested.
- Tested at 3440x1440 (fullscreen) and in 2560x1080 and 32:9 (3440x968)
  windows.
- Does not need BepInEx or MelonLoader. Do not combine it with another
  version.dll based mod loader (e.g. a Doorstop "version.dll").
- Linux / Steam Deck (Proton), untested: Proton needs a DLL override. Set the
  game's launch options to:
   ```
   WINEDLLOVERRIDES="version=n,b" %command%
   ```

## FAQ

**My antivirus complains about version.dll.**

The mod uses a proxy DLL that the game loads instead of the Windows
version.dll. It forwards everything to the real one and only loads
AeternaNoctisUltrawide.dll into the game. Heuristic scanners sometimes flag
this technique. The full source code is in this folder.

**Something looks wrong.**

Please report it with a screenshot, your monitor resolution, the in-game
resolution and the ultrawide_log.txt file from the game folder.

## Changes

### 1.0.1

- Works again with game version 3.15.0. That update added its own 16:9 limit
  for screens wider than 16:9 (part of its new 16:10 / Steam Deck support),
  which brought the black bars back. The mod now lifts that limit on wide
  screens only; the game's 16:10 support is left untouched.

### 1.0.0

- First release.

## How it works

version.dll is a proxy of the Windows system library. When the game's Unity
engine starts its Mono scripting runtime, the proxy loads
AeternaNoctisUltrawide.dll (a small C# library) into the game. The library:
- undoes the game's 16:9 camera viewport (ViewportAspectRatio,
  GameManager.AspectRatio and ScrFixedAspectRatio) on every camera, including
  the light effect cameras,
- widens the 16:9 fullscreen resolution to the monitor's aspect ratio,
- scales the UI canvases by screen height and keeps menus and prompts in the
  centered 16:9 area,
- places the gameplay HUD according to the Hud setting, clipping the panels
  that slide in from outside the screen so they stay hidden.
The game files on disk are never changed.

The source code can be built with Visual Studio 2022 Build Tools (C++ x64 and
the C# compiler) by running build.bat; the results are build\version.dll and
build\AeternaNoctisUltrawide.dll.

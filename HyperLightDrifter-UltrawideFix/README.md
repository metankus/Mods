# Hyper Light Drifter - Ultrawide Fix v1.0.0

**Download:** [v1.0.0 on the Releases page](https://github.com/Kejczo/Mods/releases/tag/HyperLightDrifter-UltrawideFix-v1.0.0) (the `.zip` under Assets)

Makes Hyper Light Drifter fill ultrawide screens (21:9, e.g. 3440x1440)
without stretching the image.

## What it does

- Gameplay: the camera is widened to your screen's aspect ratio (Hor+). You see
  more of the world on the left and right; pixels stay square. Rain, particles,
  lighting and screen effects cover the full width.
- Rooms narrower than your screen (shops, vaults, some boss arenas and
  challenge rooms) are shown at their full width with black bars on the sides,
  so you never look past the edge of a level.
- Gameplay HUD: by default halfway between the screen edges and its original
  position. Can be moved to the edges or kept in the original position - see
  CONFIGURATION.
- Menus (pause, settings, inventory, map), dialogue, tutorial pop-ups and
  confirmations stay in the centered 16:9 area, like in the original game.
  The menu follows the mouse correctly.
- The intro, title screen and autosave notice stay 16:9 with black bars,
  because their art is made for 16:9.

The mod only does something when the game window is wider than 16:9. On a 16:9
or 16:10 screen the game looks exactly like the original.

## Installation

1. Open the game folder: in Steam, right-click Hyper Light Drifter >
   Manage > Browse local files.
   (Usually C:\Program Files (x86)\Steam\steamapps\common\HyperLightDrifter)
2. Copy version.dll and ultrawide.ini into that folder, next to
   HyperLightDrifter.exe.
3. Start the game and play in fullscreen.

## Configuration (ultrawide.ini)

```
[Ultrawide]
Enabled=1        1 = mod on, 0 = mod off
Hud=between      between = halfway between the edges and the center (default)
                 edges   = HUD at the screen edges
                 center  = HUD in the centered 16:9 area (original position)
HudAspect=0      Width of the area the HUD spreads over with Hud=edges, as an
                 aspect ratio, e.g. 21:9, 2.0 or 16:10. 0 = the whole screen.
                 Useful on very wide screens to keep the HUD closer to the
                 center. Hud=between moves the HUD half of that distance.
```

```
[Debug]
Log=1            1 = write a short ultrawide_log.txt into the game folder
```

Hud and HudAspect can be changed while the game is running: save the file and
the HUD moves within about two seconds. Enabled and Log need a restart.
The ini file is optional; without it the values above are used. Comments in
the file must be on their own lines (starting with ;), not after a value.

## Known issues

- While the pause menu, inventory or map is open, the HUD is drawn at its
  original 16:9 position; it goes back when the menu closes.
- During the short screen-glitch effect, the extra area on the right is shown
  without the glitch's row shifts (its colour wash still applies).
- One of the tutorial pop-ups may sit slightly left of the center.
- Co-op was not tested.

## Uninstall

Delete version.dll, ultrawide.ini and ultrawide_log.txt from the game folder.
The mod does not modify any game files or saves, so it can be added or removed
at any time.

## Compatibility

- Made for the Steam version of Hyper Light Drifter (Windows, Steam build
  10930509). Other versions (GOG, Epic, older builds) are untested.
- Tested at 3440x1440 in fullscreen. Other resolutions and aspect ratios use
  the same code but are untested.
- Do not combine it with another mod that also uses a version.dll file.
- Linux / Steam Deck (Proton), untested: Proton needs a DLL override. Set the
  game's launch options to:
   ```
   WINEDLLOVERRIDES="version=n,b" %command%
   ```
- If a game update changes the executable, the parts of the mod that patch the
  game's code directly switch themselves off safely and the log says
  "NOT hooked". Please report it.

## FAQ

**My antivirus complains about version.dll.**

The mod is a proxy DLL that the game loads instead of the Windows
version.dll. It forwards everything to the real one and changes the game's
rendering in memory. Heuristic scanners sometimes flag this technique. The full source code is in this folder.

**Something looks wrong.**

Please report it with a screenshot, your monitor resolution and the
ultrawide_log.txt file from the game folder.

## How it works

version.dll is a proxy of the Windows system library. When the game starts it
redirects a few GameMaker built-in functions in memory: the camera and view
size, the application and screen surfaces, the GUI layer and some draw
functions. The GUI, made for a 480 pixel wide screen, is moved into the
centered 16:9 area draw by draw; the HUD gets its own offset. The game files
on disk are never changed.

The source code can be built with Visual Studio 2022 (C++ x64 build tools) by
running build.bat; the result is build\version.dll.

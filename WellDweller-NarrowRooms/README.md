# Well Dweller - Narrow Rooms 1.0.0

**Download:** [v1.0.0 on the Releases page](https://github.com/Kejczo/Mods/releases/tag/WellDweller-NarrowRooms-v1.0.0) (the `.zip` under Assets)

An add-on for the "Well Dweller Ultrawide" fix (SUWSF: `version.dll` + `SUWSF.asi`).
It does not replace that fix; it repairs two problems it has in rooms that are
narrower than the ultrawide view:

- **Vertical time trials** (climbing challenges): the camera no longer stays put
  while you climb; it follows you up as in the original game.
- **Campfire / dialogue scenes** (2560 px wide rooms): the scene is centred again
  instead of being pushed to one side, and speech bubbles sit over the speaker.

How it works: the game's camera decides "one-screen room or not" with the game's
own 2560 width again, and when the view is wider than the room the camera is
centred on the room (the original clamp pushed it to the room's right edge).
The picture stays exactly as wide as the ultrawide fix makes it.

## Installation

Copy `WellDwellerNarrowRooms.asi` and `WellDwellerNarrowRooms.ini` into the game
folder, next to `SUWSF.asi` (the ultrawide fix must be installed).

## Configuration (WellDwellerNarrowRooms.ini)

```
[Settings]
Enabled=1    1 = on, 0 = off (plain ultrawide fix behaviour)
Log=1        1 = write WellDwellerNarrowRooms.log next to the ini

[Debug]
Debug=0      1 = test keys (numpad: room jumps, Numpad0 = toggle). Leave at 0.
```

## Uninstall

Delete `WellDwellerNarrowRooms.asi` and `WellDwellerNarrowRooms.ini`
(and `WellDwellerNarrowRooms.log` if present), or set `Enabled=0` in the ini.

## Compatibility

Steam build 25633433 of Well Dweller with the SUWSF ultrawide fix. If the game
or the fix changes, the add-on checks the code it patches and does nothing
when it does not match (see `WellDwellerNarrowRooms.log`). Saves are never
touched.

## Building

Run `build.bat` (Visual Studio 2022 Build Tools, C++ x64); the result is
`build\WellDwellerNarrowRooms.asi`.
